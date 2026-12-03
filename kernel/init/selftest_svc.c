/*
 * Kernel service self-tests: queues, event flags, software timers, watchdog.
 * Run from the "init" task (priority 10) with -DARC_BOOT_SELFTEST=1.
 */
#include "kinit.h"
#include <arc/arch/cpu.h>
#include <arc/compiler.h>
#include <arc/evt.h>
#include <arc/heap.h>
#include <arc/irq.h>
#include <arc/klog.h>
#include <arc/panic.h>
#include <arc/queue.h>
#include <arc/soc/soc.h>
#include <arc/sync.h>
#include <arc/task.h>
#include <arc/time.h>
#include <arc/timer.h>
#include <arc/wdt.h>
#include <stdint.h>
#define STACK 4096u
#define TICK_HZ_TEST 1000u
static void fail(const char *test, const char *what)
{
    arc_panic("selftest svc [%s]: %s", test, what);
}
/* Poll until cond() or ~5 s of CPU time passed (CCOUNT needs no interrupt). */
#define WAIT_UNTIL(cond, test, what) \
    do { \
        uint32_t t0_ = arc_arch_cycle_count(); \
        while (!(cond)) { \
            if ((uint32_t)(arc_arch_cycle_count() - t0_) > 5u * arc_soc_cpu_freq_hz()) {    \
                fail(test, what); \
            } \
            arc_task_sleep_ticks(1u); \
        } \
    } while (0)
/* ---- Q1: two producers, one consumer, capacity 4: ordering, blocking on both sides ---- */
#define Q_ITEMS 1500u
typedef struct {
    uint32_t producer;
    uint32_t seq;
} q_item_t;
static arc_queue_t q1;
static q_item_t q1_store[4];
static arc_sem_t q1_done;
static void q_producer(void *arg)
{
    uint32_t id = (uint32_t)(uintptr_t)arg;
    for (uint32_t i = 0u; i < Q_ITEMS; i++) {
        q_item_t it = { id, i };
        if (arc_queue_send(&q1, &it, ARC_WAIT_FOREVER) != ARC_OK) {
            fail("queue", "send failed");
        }
    }
    (void)arc_sem_give(&q1_done);
}
static void test_queue(void)
{
    uint32_t next[2] = { 0u, 0u };
    (void)arc_queue_init(&q1, q1_store, sizeof(q_item_t), 4u);
    (void)arc_sem_init(&q1_done, 0u, 2u);
    (void)arc_task_create(NULL, "prodA", q_producer, (void *)0, 12u, STACK);
    (void)arc_task_create(NULL, "prodB", q_producer, (void *)1, 11u, STACK);
    for (uint32_t n = 0u; n < 2u * Q_ITEMS; n++) {
        q_item_t it;
        if (arc_queue_recv(&q1, &it, 5000u) != ARC_OK) {
            fail("queue", "receive timed out");
        }
        if (it.producer > 1u || it.seq != next[it.producer]) {
            fail("queue", "item lost, duplicated or reordered");
        }
        next[it.producer]++;
    }
    for (uint32_t i = 0u; i < 2u; i++) {
        (void)arc_sem_take(&q1_done, 5000u);
    }
    q_item_t none;
    uint32_t t0 = arc_tick_count32();
    if (arc_queue_recv(&q1, &none, 12u) != ARC_E_TIMEOUT || arc_tick_count32() - t0 < 12u) {
        fail("queue", "receive timeout wrong");
    }
    for (uint32_t i = 0u; i < 4u; i++) {
        q_item_t it = { 9u, i };
        (void)arc_queue_send(&q1, &it, ARC_NO_WAIT);
    }
    q_item_t extra = { 9u, 99u };
    if (arc_queue_send(&q1, &extra, ARC_NO_WAIT) != ARC_E_TIMEOUT || arc_queue_count(&q1) != 4u) {
        fail("queue", "full queue must refuse a no-wait send");
    }
    while (arc_queue_recv(&q1, &none, ARC_NO_WAIT) == ARC_OK) {
    }
    ARC_LOGI("selftest", "svc queue: PASS (%u items, 2 producers, capacity 4)", (unsigned)(2u * Q_ITEMS));
}
/* ---- Q2: interrupt-context send / semaphore give / event set (software interrupt) ---- */
static arc_queue_t q2;
static uint32_t q2_store[8];
static arc_evt_t isr_evt;
static arc_sem_t isr_sem;
static volatile uint32_t isr_value, isr_runs, isr_bad_block_refused;
static void sw_isr(void *ctx)
{
    (void)ctx;
    uint32_t v = isr_value;
    isr_runs++;
    if (!arc_in_isr()) {
        isr_bad_block_refused = 0xFFFFu;
    }
    if (arc_queue_send(&q2, &v, 5u) == ARC_E_INVAL) {      /* blocking send
from an ISR is refused */
        isr_bad_block_refused++;
    }
    (void)arc_queue_send(&q2, &v, ARC_NO_WAIT);
    (void)arc_sem_give(&isr_sem);
    arc_evt_set(&isr_evt, 0x80u);
}
static void test_isr_context(void)
{
    (void)arc_queue_init(&q2, q2_store, sizeof(uint32_t), 8u);
    (void)arc_sem_init(&isr_sem, 0u, 100u);
    (void)arc_evt_init(&isr_evt);
    isr_runs = 0u;
    isr_bad_block_refused = 0u;
    if (arc_irq_register(ARC_ARCH_IRQ_SOFTWARE, sw_isr, NULL) != ARC_OK) {
        fail("isr", "cannot register software interrupt");
    }
    arc_irq_enable(ARC_ARCH_IRQ_SOFTWARE);
    for (uint32_t i = 1u; i <= 40u; i++) {
        isr_value = 1000u + i;
        arc_arch_interrupt_set(1u << ARC_ARCH_IRQ_SOFTWARE);
        uint32_t got;
        if (arc_evt_wait(&isr_evt, 0x80u, ARC_EVT_CLEAR, 2000u, &got) != ARC_OK || got != 0x80u) {
            fail("isr", "event set from the ISR did not wake the waiter");
        }
        uint32_t v = 0u;
        if (arc_queue_recv(&q2, &v, 2000u) != ARC_OK || v != 1000u + i) {
            fail("isr", "item sent from the ISR is wrong");
        }
        if (arc_sem_take(&isr_sem, 2000u) != ARC_OK) {
            fail("isr", "semaphore given from the ISR missing");
        }
    }
    arc_irq_disable(ARC_ARCH_IRQ_SOFTWARE);
    (void)arc_irq_unregister(ARC_ARCH_IRQ_SOFTWARE);
    if (isr_runs != 40u || isr_bad_block_refused != 40u) {
        fail("isr", "ISR ran wrong number of times or allowed a blocking call");
    }
    ARC_LOGI("selftest", "svc isr-context: PASS (queue/semaphore/event from %u interrupts)", (unsigned)isr_runs);
}
/* ---- Q3: event flags ---- */
static arc_evt_t ev;
static arc_sem_t ev_done;
static volatile uint32_t ev_any_got, ev_all_got;
static void ev_any_task(void *arg)
{
    (void)arg;
    uint32_t got = 0u;
    if (arc_evt_wait(&ev, 0x3u, ARC_EVT_CLEAR, ARC_WAIT_FOREVER, &got) == ARC_OK) {
        ev_any_got = got;
    }
    (void)arc_sem_give(&ev_done);
}
static void ev_all_task(void *arg)
{
    (void)arg;
    uint32_t got = 0u;
    if (arc_evt_wait(&ev, 0x30u, ARC_EVT_ALL, ARC_WAIT_FOREVER, &got) == ARC_OK) {
        ev_all_got = got;
    }
    (void)arc_sem_give(&ev_done);
}
static void test_events(void)
{
    uint32_t got = 0u;
    (void)arc_evt_init(&ev);
    (void)arc_sem_init(&ev_done, 0u, 2u);
    ev_any_got = 0u;
    ev_all_got = 0u;
    (void)arc_task_create(NULL, "evAny", ev_any_task, NULL, 12u, STACK);
    (void)arc_task_create(NULL, "evAll", ev_all_task, NULL, 12u, STACK);
    arc_evt_set(&ev, 0x10u);                              /* ALL waiter needs 0x30: not enough yet */
    arc_task_sleep_ticks(5u);
    if (ev_all_got != 0u) {
        fail("events", "ALL waiter woke with only part of its bits");
    }
    arc_evt_set(&ev, 0x22u);                              /* 0x02 wakes the ANY waiter, 0x20 completes ALL */
    (void)arc_sem_take(&ev_done, 1000u);
    (void)arc_sem_take(&ev_done, 1000u);
    if (ev_any_got != 0x2u || ev_all_got != 0x30u) {
        fail("events", "waiters received the wrong bits");
    }
    if ((arc_evt_get(&ev) & 0x2u) != 0u || (arc_evt_get(&ev) & 0x30u) != 0x30u) {
        fail("events", "clear-on-exit applied to the wrong bits");
    }
    if (arc_evt_wait(&ev, 0x400u, 0u, ARC_NO_WAIT, &got) != ARC_E_TIMEOUT) {
        fail("events", "poll of an unset bit must time out");
    }
    ARC_LOGI("selftest", "svc events: PASS (ANY/ALL/clear-on-exit)");
}
/* ---- Q4: software timers ---- */
static arc_timer_t tm_one, tm_per, tm_order[5];
static volatile uint32_t tm_one_runs, tm_per_runs, tm_bad_ctx, tm_order_n;
static volatile uint32_t tm_per_start, tm_per_early;
static volatile uint32_t tm_seq[5];
static void cb_one(void *arg)
{
    (void)arg;
    tm_one_runs++;
    if (arc_in_isr()) {
        tm_bad_ctx++;
    }
}
static void cb_per(void *arg)
{
    (void)arg;
    uint32_t now = arc_tick_count32();
    tm_per_runs++;
    /* The k-th callback can never run before start + k * period (late is allowed: the host may stall). */
    if (now - tm_per_start < tm_per_runs * 5u) {
        tm_per_early++;
    }
}
static void cb_order(void *arg)
{
    uint32_t idx = (uint32_t)(uintptr_t)arg;
    if (tm_order_n < 5u) {
        tm_seq[tm_order_n++] = idx;
    }
}
static void test_timers(void)
{
    static const uint32_t delays[5] = { 30u, 10u, 20u, 50u, 40u };
    (void)arc_timer_init(&tm_one, cb_one, NULL, 10u, false);
    (void)arc_timer_init(&tm_per, cb_per, NULL, 5u, true);
    tm_per_runs = 0u;
    tm_per_early = 0u;
    tm_per_start = arc_tick_count32();
    (void)arc_timer_start(&tm_one);
    (void)arc_timer_start(&tm_per);
    WAIT_UNTIL(tm_per_runs >= 12u, "timers", "periodic timer stopped firing");
    arc_timer_stop(&tm_per);
    uint32_t frozen = tm_per_runs;
    arc_task_sleep_ticks(20u);
    if (tm_one_runs != 1u || tm_per_runs != frozen || tm_per_early != 0u || tm_bad_ctx != 0u ||
        arc_timer_is_active(&tm_per) || arc_timer_is_active(&tm_one)) {
        fail("timers", "one-shot/periodic/stop behaviour wrong");
    }
    (void)arc_timer_start(&tm_one);                       /* restart a finished one-shot */
    arc_timer_stop(&tm_one);                              /* ...and cancel it before it fires */
    arc_task_sleep_ticks(15u);
    if (tm_one_runs != 1u) {
        fail("timers", "a stopped timer still fired");
    }
    tm_order_n = 0u;
    for (uint32_t i = 0u; i < 5u; i++) {
        (void)arc_timer_init(&tm_order[i], cb_order, (void *)(uintptr_t)i, delays[i], false);
        (void)arc_timer_start(&tm_order[i]);
    }
    WAIT_UNTIL(tm_order_n == 5u, "timers", "ordered timers did not all fire");
    static const uint32_t expect[5] = { 1u, 2u, 0u, 4u, 3u };   /* by increasing delay */
    for (uint32_t i = 0u; i < 5u; i++) {
        if (tm_seq[i] != expect[i]) {
            fail("timers", "timers fired out of order");
        }
    }
    ARC_LOGI("selftest", "svc timers: PASS (one-shot, periodic x%u, stop, ordering)", (unsigned)frozen);
}
/* ---- Q5: watchdog ---- */
static volatile uint32_t wd_slow_hits, wd_good_hits;
static volatile bool wd_feeder_run;
static int wd_good_handle;
static arc_sem_t wd_done;
static void wd_cb(const char *name)
{
    if (name[0] == 's') {
        wd_slow_hits++;
    } else {
        wd_good_hits++;
    }
}
static void wd_feeder(void *arg)
{
    (void)arg;
    while (wd_feeder_run) {
        arc_wdt_feed(wd_good_handle);
        arc_task_sleep_ms(40u);
    }
    (void)arc_sem_give(&wd_done);
}
static void test_watchdog(void)
{
    uint32_t missed0 = arc_tick_missed();
    (void)arc_sem_init(&wd_done, 0u, 1u);
    arc_wdt_set_action(ARC_WDT_ACTION_CALLBACK, wd_cb);
    int slow = arc_wdt_register("slow", 150u);
    wd_good_handle = arc_wdt_register("good", 150u);
    if (slow < 0 || wd_good_handle < 0) {
        fail("watchdog", "register failed");
    }
    wd_feeder_run = true;
    wd_slow_hits = 0u;
    wd_good_hits = 0u;
    (void)arc_task_create(NULL, "feeder", wd_feeder, NULL, 12u, STACK);
    WAIT_UNTIL(wd_slow_hits >= 1u, "watchdog", "a starved task was not detected");
    arc_task_sleep_ms(400u);
    if (wd_slow_hits != 1u || (wd_good_hits != 0u && arc_tick_missed() == missed0)) {
        fail("watchdog", "wrong report count (healthy task flagged or duplicate report)");
    }
    arc_wdt_feed(slow);                                    /* feeding re-arms reporting */
    arc_wdt_unregister(slow);
    wd_feeder_run = false;
    (void)arc_sem_take(&wd_done, 1000u);
    arc_wdt_unregister(wd_good_handle);
    arc_wdt_set_action(ARC_WDT_ACTION_RESET, NULL);
    ARC_LOGI("selftest", "svc watchdog: PASS (starved task reported once, healthy task not)");
}
void arc_kernel_selftest_services(void)
{
    arc_heap_stats_t before;
    arc_heap_stats_t after;
    arc_heap_get_stats(&before);
    (void)arc_tick_init(TICK_HZ_TEST);
    test_queue();
    test_isr_context();
    test_events();
    test_timers();
    test_watchdog();
    arc_task_sleep_ticks(60u);                            /* let the idle task reap exited tasks */
    arc_heap_get_stats(&after);
    if (after.used_bytes != before.used_bytes || after.live_allocs != before.live_allocs ||
        arc_heap_check() != 0u) {
        fail("reaper", "exited tasks were not fully reclaimed");
    }
    (void)arc_tick_init(100u);
    ARC_LOGI("selftest", "svc reaper: PASS (all memory reclaimed)");
}
