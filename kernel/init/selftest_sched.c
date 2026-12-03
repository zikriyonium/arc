/*
 * Scheduler self-tests (run from the "init" task, priority 10, with -DARC_BOOT_SELFTEST=1).
 * Each test checks a property that a broken context switch, priority queue, timeout path
 * or priority-inheritance implementation would violate.
 */
#include "kinit.h"
#include <arc/arch/cpu.h>
#include <arc/compiler.h>
#include <arc/heap.h>
#include <arc/klog.h>
#include <arc/panic.h>
#include <arc/lib/string.h>
#include <arc/soc/soc.h>
#include <arc/sync.h>
#include <arc/task.h>
#include <arc/time.h>
#include <stdint.h>
#define STACK 4096u
#define TICK_HZ_TEST 1000u
static void fail(const char *test, const char *what)
{
    arc_panic("selftest sched [%s]: %s", test, what);
}
static void spin_cycles(uint32_t cycles)
{
    uint32_t t0 = arc_arch_cycle_count();
    while ((uint32_t)(arc_arch_cycle_count() - t0) < cycles) {
    }
}
static void wait_done(arc_sem_t *done, uint32_t n, const char *test)
{
    for (uint32_t i = 0u; i < n; i++) {
        if (arc_sem_take(done, 5000u) != ARC_OK) {
            fail(test, "timed out waiting for a task");
        }
    }
}
/* ---- A: strict alternation between two tasks (context switches under semaphore handoff) ---- */
#define PP_ROUNDS 300u
static arc_sem_t pp_ping, pp_pong, pp_done;
static volatile uint32_t pp_turn, pp_a, pp_b, pp_errors;
static void pp_a_task(void *arg)
{
    (void)arg;
    for (uint32_t i = 0u; i < PP_ROUNDS; i++) {
        (void)arc_sem_take(&pp_ping, ARC_WAIT_FOREVER);
        if (pp_turn != 0u) {
            pp_errors++;
        }
        pp_turn = 1u;
        pp_a++;
        (void)arc_sem_give(&pp_pong);
    }
    (void)arc_sem_give(&pp_done);
}
static void pp_b_task(void *arg)
{
    (void)arg;
    for (uint32_t i = 0u; i < PP_ROUNDS; i++) {
        (void)arc_sem_take(&pp_pong, ARC_WAIT_FOREVER);
        if (pp_turn != 1u) {
            pp_errors++;
        }
        pp_turn = 0u;
        pp_b++;
        (void)arc_sem_give(&pp_ping);
    }
    (void)arc_sem_give(&pp_done);
}
static void test_ping_pong(void)
{
    uint32_t sw0 = arc_sched_switch_count();
    (void)arc_sem_init(&pp_ping, 1u, 1u);
    (void)arc_sem_init(&pp_pong, 0u, 1u);
    (void)arc_sem_init(&pp_done, 0u, 2u);
    pp_turn = 0u;
    if (arc_task_create(NULL, "ppA", pp_a_task, NULL, 12u, STACK) != ARC_OK ||
        arc_task_create(NULL, "ppB", pp_b_task, NULL, 12u, STACK) != ARC_OK) {
        fail("ping-pong", "task create");
    }
    wait_done(&pp_done, 2u, "ping-pong");
    if (pp_a != PP_ROUNDS || pp_b != PP_ROUNDS || pp_errors != 0u) {
        fail("ping-pong", "alternation broken");
    }
    ARC_LOGI("selftest", "sched ping-pong: PASS (%u handoffs, %u context switches)",
             (unsigned)(2u * PP_ROUNDS), (unsigned)(arc_sched_switch_count() - sw0));
}
/* ---- B: a high-priority sleeper preempts a CPU hog within a tick or two ----
*/
static volatile bool pre_stop;
static volatile uint32_t pre_spin, pre_latency;
static arc_sem_t pre_done;
static void pre_low_task(void *arg)
{
    (void)arg;
    while (!pre_stop) {
        pre_spin++;
    }
    (void)arc_sem_give(&pre_done);
}
static void pre_high_task(void *arg)
{
    (void)arg;
    /* Do not start timing before the hog is really running (a stalled host may delay it). */
    for (uint32_t tries = 0u; pre_spin == 0u && tries < 20000u; tries++) {
        arc_task_sleep_ticks(1u);
    }
    uint32_t t0 = arc_tick_count32();
    arc_task_sleep_ticks(20u);
    pre_latency = arc_tick_count32() - t0 - 20u;
    (void)arc_sem_give(&pre_done);
}
static void test_preemption(void)
{
    uint32_t missed0 = arc_tick_missed();
    (void)arc_sem_init(&pre_done, 0u, 2u);
    pre_stop = false;
    pre_spin = 0u;
    (void)arc_task_create(NULL, "hog", pre_low_task, NULL, 3u, STACK);
    (void)arc_task_create(NULL, "sleeper", pre_high_task, NULL, 20u, STACK);
    wait_done(&pre_done, 1u, "preemption");           /* the sleeper finishes first */
    pre_stop = true;
    wait_done(&pre_done, 1u, "preemption");
    /* A stalled host (QEMU on a busy machine) shows up as missed ticks; allow
for exactly those. */
    if (pre_latency > 2u + (arc_tick_missed() - missed0) || pre_spin == 0u) {
        fail("preemption", "sleeper was not woken on time or the hog never ran");
    }
    ARC_LOGI("selftest", "sched preemption: PASS (wake latency %u ticks, hog spun %u)",
             (unsigned)pre_latency, (unsigned)pre_spin);
}
/* ---- C: priority inheritance prevents priority inversion ---- */
static arc_mutex_t pi_mutex;
static arc_sem_t pi_locked, pi_done;
static volatile uint32_t pi_seq, pi_l_unlocking, pi_h_got, pi_m_done;
static volatile uint8_t pi_l_boosted, pi_l_after;
static arc_task_t *pi_l;
static void pi_low(void *arg)
{
    (void)arg;
    (void)arc_mutex_lock(&pi_mutex, ARC_WAIT_FOREVER);
    (void)arc_sem_give(&pi_locked);
    spin_cycles(1500000u);                              /* critical section */
    pi_l_boosted = arc_task_priority(arc_task_current());
    pi_l_unlocking = ++pi_seq;
    (void)arc_mutex_unlock(&pi_mutex);
    pi_l_after = arc_task_priority(arc_task_current());
    (void)arc_sem_give(&pi_done);
}
static void pi_high(void *arg)
{
    (void)arg;
    (void)arc_mutex_lock(&pi_mutex, ARC_WAIT_FOREVER);   /* blocks: boosts the low-priority owner */
    pi_h_got = ++pi_seq;
    (void)arc_mutex_unlock(&pi_mutex);
    (void)arc_sem_give(&pi_done);
}
static void pi_medium(void *arg)
{
    (void)arg;
    spin_cycles(6000000u);                              /* would starve the owner without inheritance */
    pi_m_done = ++pi_seq;
    (void)arc_sem_give(&pi_done);
}
static void test_priority_inheritance(void)
{
    pi_seq = 0u;
    (void)arc_mutex_init(&pi_mutex);
    (void)arc_sem_init(&pi_locked, 0u, 1u);
    (void)arc_sem_init(&pi_done, 0u, 3u);
    (void)arc_task_create(&pi_l, "pi-low", pi_low, NULL, 3u, STACK);
    if (arc_sem_take(&pi_locked, 5000u) != ARC_OK) {      /* low now owns the mutex */
        fail("priority-inheritance", "owner never locked");
    }
    (void)arc_task_create(NULL, "pi-med", pi_medium, NULL, 4u, STACK);
    (void)arc_task_create(NULL, "pi-high", pi_high, NULL, 6u, STACK);
    wait_done(&pi_done, 3u, "priority-inheritance");
    if (!(pi_l_unlocking < pi_h_got && pi_h_got < pi_m_done)) {
        fail("priority-inheritance", "medium task ran ahead of the boosted owner (inversion)");
    }
    if (pi_l_boosted != 6u || pi_l_after != 3u) {
        fail("priority-inheritance", "owner priority not boosted/restored");
    }
    ARC_LOGI("selftest", "sched priority-inheritance: PASS (owner 3 -> %u -> %u)",
             (unsigned)pi_l_boosted, (unsigned)pi_l_after);
}
/* ---- D: timeouts, and priority restored when a mutex waiter gives up ---- */
static arc_mutex_t to_mutex;
static arc_sem_t to_started, to_release;
static arc_task_t *to_holder;
static void to_holder_task(void *arg)
{
    (void)arg;
    (void)arc_mutex_lock(&to_mutex, ARC_WAIT_FOREVER);
    (void)arc_sem_give(&to_started);
    (void)arc_sem_take(&to_release, ARC_WAIT_FOREVER);
    (void)arc_mutex_unlock(&to_mutex);
}
static void test_timeouts(void)
{
    arc_sem_t empty;
    uint32_t missed0 = arc_tick_missed();
    (void)arc_sem_init(&empty, 0u, 1u);
    uint32_t t0 = arc_tick_count32();
    arc_status_t rc = arc_sem_take(&empty, 25u);
    uint32_t dt = arc_tick_count32() - t0;
    if (rc != ARC_E_TIMEOUT || dt < 25u || dt > 28u + (arc_tick_missed() - missed0)) {
        fail("timeouts", "semaphore timeout wrong");
    }
    if (arc_sem_take(&empty, ARC_NO_WAIT) != ARC_E_TIMEOUT) {
        fail("timeouts", "poll should fail immediately");
    }
    (void)arc_mutex_init(&to_mutex);
    (void)arc_sem_init(&to_started, 0u, 1u);
    (void)arc_sem_init(&to_release, 0u, 1u);
    (void)arc_task_create(&to_holder, "holder", to_holder_task, NULL, 5u, STACK);
    (void)arc_sem_take(&to_started, 5000u);
    t0 = arc_tick_count32();
    rc = arc_mutex_lock(&to_mutex, 30u);                  /* init (prio 10) boosts the holder (prio 5) */
    dt = arc_tick_count32() - t0;
    if (rc != ARC_E_TIMEOUT || dt < 30u || dt > 33u + (arc_tick_missed() - missed0)) {
        fail("timeouts", "mutex timeout wrong");
    }
    if (arc_task_priority(to_holder) != 5u) {
        fail("timeouts", "holder kept an inherited priority after the waiter gave up");
    }
    if (arc_mutex_unlock(&to_mutex) != ARC_E_INVAL) {
        fail("timeouts", "unlock by a non-owner must be refused");
    }
    (void)arc_sem_give(&to_release);
    arc_task_sleep_ticks(5u);
    ARC_LOGI("selftest", "sched timeouts: PASS (sem %u ticks, mutex %u ticks)", 25u, 30u);
}
/* ---- E: sleep accuracy ---- */
static arc_sem_t sl_done;
static volatile uint32_t sl_worst;
static void sleeper_task(void *arg)
{
    (void)arg;
    for (uint32_t i = 0u; i < 5u; i++) {
        uint32_t t0 = arc_tick_count32();
        arc_task_sleep_ticks(20u);
        uint32_t dt = arc_tick_count32() - t0;
        if (dt < 20u) {
            sl_worst = 999u;
        } else if (dt - 20u > sl_worst && sl_worst != 999u) {
            sl_worst = dt - 20u;
        }
    }
    (void)arc_sem_give(&sl_done);
}
static void test_sleep(void)
{
    uint32_t missed0 = arc_tick_missed();
    (void)arc_sem_init(&sl_done, 0u, 1u);
    sl_worst = 0u;
    (void)arc_task_create(NULL, "sleep", sleeper_task, NULL, 12u, STACK);
    wait_done(&sl_done, 1u, "sleep");
    if (sl_worst > 2u + (arc_tick_missed() - missed0)) {
        fail("sleep", "sleep returned too early or far too late");
    }
    ARC_LOGI("selftest", "sched sleep: PASS (worst overshoot %u ticks)", (unsigned)sl_worst);
}
/* ---- F: stress - many equal-priority tasks, deep calls, heap use, yields, sleeps ---- */
#define ST_TASKS 6u
#define ST_ITERS 2000u                  /* fixed work per task: independent of host speed */
static arc_sem_t st_done;
static volatile uint32_t st_iters[ST_TASKS];
static volatile uint32_t st_errors;
ARC_NOINLINE ARC_NO_TAIL_CALL
static uint32_t st_recurse(uint32_t depth)
{
    volatile uint32_t guard = depth;
    if (depth == 0u) {
        return 0u;
    }
    uint32_t inner = st_recurse(depth - 1u);
    return inner + guard;
}
static void st_task(void *arg)
{
    uint32_t id = (uint32_t)(uintptr_t)arg;
    uint32_t seed = 0x1234u + id * 7919u;
    while (st_iters[id] < ST_ITERS) {
        seed = seed * 1664525u + 1013904223u;
        uint32_t depth = 4u + ((seed >> 8) % 36u);
        if (st_recurse(depth) != depth * (depth + 1u) / 2u) {
            st_errors++;
        }
        uint32_t n = 1u + ((seed >> 16) % 200u);
        uint8_t *p = arc_malloc(n);
        if (p != NULL) {
            memset(p, (int)(id + 1u), n);
            if ((seed & 7u) == 0u) {
                arc_task_yield();
            } else if ((seed & 31u) == 1u) {
                arc_task_sleep_ticks(1u);
            }
            for (uint32_t k = 0u; k < n; k++) {
                if (p[k] != (uint8_t)(id + 1u)) {
                    st_errors++;
                    break;
                }
            }
            arc_free(p);
        }
        st_iters[id]++;
    }
    (void)arc_sem_give(&st_done);
}
static void test_stress(void)
{
    uint32_t sw0 = arc_sched_switch_count();
    (void)arc_sem_init(&st_done, 0u, ST_TASKS);
    st_errors = 0u;
    for (uint32_t i = 0u; i < ST_TASKS; i++) {
        st_iters[i] = 0u;
        if (arc_task_create(NULL, "stress", st_task, (void *)(uintptr_t)i, 6u, STACK) != ARC_OK) {
            fail("stress", "task create");
        }
    }
    wait_done(&st_done, ST_TASKS, "stress");
    uint32_t total = 0u;
    for (uint32_t i = 0u; i < ST_TASKS; i++) {
        if (st_iters[i] != ST_ITERS) {
            fail("stress", "a task did not finish its work");
        }
        total += st_iters[i];
    }
    if (st_errors != 0u) {
        fail("stress", "corrupted data across context switches");
    }
    if (arc_sched_switch_count() - sw0 < 50u) {
        fail("stress", "tasks were never really interleaved");
    }
    if (arc_heap_check() != 0u) {
        fail("stress", "heap damaged");
    }
    ARC_LOGI("selftest", "sched stress: PASS (%u tasks, %u iterations, %u context switches)",
             (unsigned)ST_TASKS, (unsigned)total, (unsigned) (arc_sched_switch_count() - sw0));
}
/* ---- run all; finally check that exited tasks were reclaimed ---- */
void arc_kernel_selftest_sched(void)
{
    arc_heap_stats_t before;
    arc_heap_stats_t after;
    arc_heap_get_stats(&before);
    (void)arc_tick_init(TICK_HZ_TEST);
    test_ping_pong();
    test_preemption();
    test_priority_inheritance();
    test_timeouts();
    test_sleep();
    test_stress();
    arc_task_sleep_ticks(60u);                            /* let the idle task reap exited tasks */
    arc_heap_get_stats(&after);
    if (after.used_bytes != before.used_bytes || after.live_allocs != before.live_allocs ||
        arc_heap_check() != 0u) {
        fail("reaper", "exited tasks were not fully reclaimed");
    }
    (void)arc_tick_init(100u);
    ARC_LOGI("selftest", "sched reaper: PASS (all task memory reclaimed)");
}
