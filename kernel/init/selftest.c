/*
 * Kernel self-tests. Enabled with -DARC_BOOT_SELFTEST=1. They prove the CPU
 * setup (window spill/fill vectors, string/printf libs, interrupts) before the kernel runs.
 */
#include "kinit.h"
#include <arc/arch/cpu.h>
#include <arc/compiler.h>
#include <arc/heap.h>
#include <arc/irq.h>
#include <arc/klog.h>
#include <arc/lib/printf.h>
#include <arc/lib/string.h>
#include <arc/panic.h>
#include <arc/soc/soc.h>
#include <arc/time.h>
#include <stdint.h>
#define SELFTEST_WINDOW_DEPTH 48u
#define ARC_TICK_HZ_DEFAULT   100u
/* Non-tail recursion deep enough to overflow and underflow all register windows. */
ARC_NOINLINE ARC_NO_TAIL_CALL
static uint32_t recurse(uint32_t depth)
{
    volatile uint32_t guard = depth;
    if (depth == 0u) {
        return 0u;
    }
    uint32_t inner = recurse(depth - 1u);
    return inner + guard;
}
/* True once more than `seconds` of CPU time passed since `start` (CCOUNT needs no interrupt). */
static bool deadline_passed(uint32_t start_cycles, uint32_t seconds)
{
    return (uint32_t)(arc_arch_cycle_count() - start_cycles) > seconds * arc_soc_cpu_freq_hz();
}
static void test_windows(void)
{
    uint32_t got = recurse(SELFTEST_WINDOW_DEPTH);
    uint32_t want = SELFTEST_WINDOW_DEPTH * (SELFTEST_WINDOW_DEPTH + 1u) / 2u;
    if (got != want) {
        arc_panic("selftest windows: got %u want %u", (unsigned)got, (unsigned)want);
    }
    ARC_LOGI("selftest", "windows: PASS (depth=%u)", (unsigned)SELFTEST_WINDOW_DEPTH);
}
ARC_NOINLINE ARC_NO_TAIL_CALL
static uint32_t recurse_spill(uint32_t depth)
{
    volatile uint32_t guard = depth;
    if (depth == 0u) {
        arc_arch_spill_windows();
        return 0u;
    }
    uint32_t inner = recurse_spill(depth - 1u);
    return inner + guard;
}
static void test_spill(void)
{
    for (uint32_t d = 1u; d < 40u; d += 3u) {
        if (recurse_spill(d) != d * (d + 1u) / 2u) {
            arc_panic("selftest spill: wrong result at depth %u", (unsigned)d);
        }
    }
    ARC_LOGI("selftest", "spill: PASS");
}
static void test_libs(void)
{
    char buf[48];
    uint8_t a[13];
    uint8_t b[13];
    memset(a, 0xA5, sizeof(a));
    memcpy(b, a, sizeof(b));
    if (memcmp(a, b, sizeof(a)) != 0 || strlen("arc") != 3u) {
        arc_panic("selftest libs: string primitives");
    }
    (void)arc_snprintf(buf, sizeof(buf), "%5d|%-4u|%08x|%llu|%s", -42, 7u, 0xBEEFu,
                       4294967296ull, "ok");
    if (strcmp(buf, "  -42|7   |0000beef|4294967296|ok") != 0) {
        arc_panic("selftest libs: printf '%s'", buf);
    }
    ARC_LOGI("selftest", "libs: PASS");
}
static void test_tick(void)
{
    uint64_t start = arc_tick_count();
    uint32_t t0 = arc_arch_cycle_count();
    /* 20 ticks must arrive. Polling (not WAITI) so a dead timer fails fast instead of sleeping. */
    while (arc_tick_count() - start < 20u) {
        if (deadline_passed(t0, 2u)) {
            arc_panic("selftest tick: timer interrupt not firing");
        }
    }
    ARC_LOGI("selftest", "tick: PASS (%u ticks seen)", (unsigned) (arc_tick_count() - start));
}
/*
 * Timer interrupts land while deep call chains are live, forcing the handler's own register
 * windows to spill the interrupted code. Any save/restore bug corrupts the recursion result.
 */
static void test_irq_window_stress(void)
{
    const uint32_t stress_hz = 1000u;
    uint32_t iterations = 0u;
    if (arc_tick_init(stress_hz) != ARC_OK) {
        arc_panic("selftest stress: cannot raise tick rate");
    }
    uint64_t start = arc_tick_count();
    uint32_t t0 = arc_arch_cycle_count();
    while (arc_tick_count() - start < 150u) {
        uint32_t depth = 8u + (iterations % 40u);
        if (recurse(depth) != depth * (depth + 1u) / 2u) {
            arc_panic("selftest stress: corrupted result at depth %u", (unsigned)depth);
        }
        iterations++;
        if (deadline_passed(t0, 3u)) {
            arc_panic("selftest stress: timer interrupt stalled after %u deep calls",
                      (unsigned)iterations);
        }
    }
    uint32_t seen = (uint32_t)(arc_tick_count() - start);
    (void)arc_tick_init(ARC_TICK_HZ_DEFAULT);
    ARC_LOGI("selftest", "irq+windows stress: PASS (%u interrupts, %u deep calls)",
             (unsigned)seen, (unsigned)iterations);
}
/* Pseudo-random alloc/free churn with payload checks and a full heap walk. */
static void test_heap(void)
{
    enum { SLOTS = 48, OPS = 4000 };
    static uint8_t *ptr[SLOTS];
    static uint16_t len[SLOTS];
    uint32_t seed = 0xC0FFEEu;
    arc_heap_stats_t st;
    arc_heap_stats_t base;
    arc_heap_get_stats(&base);              /* idle task and other boot allocations stay live */
    for (uint32_t op = 0u; op < OPS; op++) {
        seed = seed * 1664525u + 1013904223u;
        uint32_t i = (seed >> 16) % SLOTS;
        if (ptr[i] != NULL) {
            for (uint16_t k = 0u; k < len[i]; k++) {
                if (ptr[i][k] != (uint8_t)(i + 1u)) {
                    arc_panic("selftest heap: payload corrupted in slot %u", (unsigned)i);
                }
            }
            arc_free(ptr[i]);
            ptr[i] = NULL;
        } else {
            len[i] = (uint16_t)(1u + ((seed >> 4) % 900u));
            ptr[i] = arc_malloc(len[i]);
            if (ptr[i] != NULL) {
                memset(ptr[i], (int)(i + 1u), len[i]);
            }
        }
        if ((op % 500u) == 0u && arc_heap_check() != 0u) {
            arc_panic("selftest heap: integrity check failed at op %u", (unsigned)op);
        }
    }
    for (uint32_t i = 0u; i < SLOTS; i++) {
        arc_free(ptr[i]);
        ptr[i] = NULL;
    }
    arc_heap_get_stats(&st);
    if (arc_heap_check() != 0u || st.used_bytes != base.used_bytes ||
        st.live_allocs != base.live_allocs) {
        arc_panic("selftest heap: heap did not return to its starting state");
    }
    ARC_LOGI("selftest", "heap: PASS (%u allocs, peak %u of %u bytes)", (unsigned)st.total_allocs,
             (unsigned)st.peak_used_bytes, (unsigned)st.arena_bytes);
}
void arc_kernel_selftest(void)
{
    test_windows();
    test_spill();
    test_libs();
    test_tick();
    test_irq_window_stress();
    test_heap();
    arc_kernel_selftest_sched();
    arc_kernel_selftest_services();
 arc_kernel_selftest_sensors();
#if defined(ARC_BOOT_FAULT_TEST) && ARC_BOOT_FAULT_TEST
    ARC_LOGW("selftest", "triggering deliberate illegal instruction");
    __asm__ volatile("ill");
#endif
}
