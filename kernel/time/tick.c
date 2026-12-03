#include <arc/arch/cpu.h>
#include <arc/irq.h>
#include <arc/soc/soc.h>
#include <arc/task.h>
#include <arc/time.h>
#define TICK_HZ_MIN 10u
#define TICK_HZ_MAX 10000u
/*
 * Time base: elapsed CPU cycles are accumulated at every tick, so uptime stays exact
 * across tick-rate changes and late servicing. g_ticks counts tick events only.
 */
static volatile uint64_t g_ticks;
static volatile uint64_t g_cycles;      /* cycles up to the last tick boundary
*/
static volatile uint32_t g_ticks32;     /* low word, safe to read from any context */
static volatile uint32_t g_missed;
static uint32_t g_hz;
static uint32_t g_period;               /* CPU cycles per tick */
static uint32_t g_next;                 /* CCOMPARE0 value of the next tick */
static uint32_t g_cpu_hz;
static bool g_registered;
/*
 * Program CCOMPARE0 for g_next. The CPU raises the interrupt only when CCOUNT *equals* the
 * compare value, so a value that is already behind CCOUNT would not fire for a full 2^32-cycle
 * wrap (~100 s). After every write, check the value is still ahead; if it is not (host stall,
 * late service), account that tick as missed and step to the next boundary.
 */
static void tick_arm(void)
{
    for (;;) {
        arc_arch_ccompare0_set(g_next);
        if ((int32_t)(g_next - arc_arch_cycle_count()) > 0) {
            return;
        }
        g_ticks += 1u;
        g_ticks32 += 1u;
        g_missed += 1u;
        g_cycles += g_period;
        g_next += g_period;
    }
}
/* Level-1 timer interrupt. */
static void tick_isr(void *ctx)
{
    (void)ctx;
    uint32_t now = arc_arch_cycle_count();
    uint32_t late = now - g_next;
    uint32_t missed = 0u;
    if ((int32_t)late > 0) {
        missed = late / g_period;
    }
    g_ticks += 1u + missed;
    g_ticks32 += 1u + missed;
    g_missed += missed;
    g_cycles += (uint64_t)(1u + missed) * g_period;
    g_next += (1u + missed) * g_period;
    tick_arm();
    arc_sched_tick();
}
arc_status_t arc_tick_init(uint32_t hz)
{
    if (hz < TICK_HZ_MIN || hz > TICK_HZ_MAX) {
        return ARC_E_INVAL;
    }
    uint32_t cpu_hz = arc_soc_cpu_freq_hz();
    if (cpu_hz / hz < 1000u) {
        return ARC_E_INVAL;     /* period too short to ever service */
    }
    if (!g_registered) {
        arc_status_t rc = arc_irq_register(ARC_ARCH_IRQ_TIMER0, tick_isr, NULL);
        if (rc != ARC_OK) {
            return rc;
        }
        g_registered = true;
    }
    uint32_t ps = arc_arch_irq_save();
    uint32_t now = arc_arch_cycle_count();
    if (g_hz != 0u) {
        g_cycles += (uint32_t)(now - (g_next - g_period));   /* bank the partial tick */
    }
    g_cpu_hz = cpu_hz;
    g_hz = hz;
    g_period = cpu_hz / hz;
    g_next = now + g_period;
    tick_arm();
    arc_irq_enable(ARC_ARCH_IRQ_TIMER0);
    arc_arch_irq_restore(ps);
    return ARC_OK;
}
uint32_t arc_tick_count32(void)
{
    return g_ticks32;
}
uint32_t arc_tick_hz(void)
{
    return g_hz;
}
uint64_t arc_tick_count(void)
{
    uint32_t ps = arc_arch_irq_save();      /* 64-bit read must not tear */
    uint64_t t = g_ticks;
    arc_arch_irq_restore(ps);
    return t;
}
uint64_t arc_uptime_ms(void)
{
    uint32_t ps = arc_arch_irq_save();
    uint64_t cycles = g_cycles;
    uint32_t cpu_hz = g_cpu_hz;
    if (g_hz != 0u) {
        cycles += (uint32_t)(arc_arch_cycle_count() - (g_next - g_period));
    }
    arc_arch_irq_restore(ps);
    return (cpu_hz == 0u) ? 0u : cycles / (cpu_hz / 1000u);
}
uint32_t arc_tick_missed(void)
{
    return g_missed;
}
void arc_delay_us(uint32_t us)
{
    uint32_t cycles_per_us = arc_soc_cpu_freq_hz() / 1000000u;
    uint32_t start = arc_arch_cycle_count();
    while (us > 0u) {
        uint32_t step = (us > 1000u) ? 1000u : us;     /* keep step*cycles inside 32 bits */
        uint32_t target = step * cycles_per_us;
        while ((uint32_t)(arc_arch_cycle_count() - start) < target) {
        }
        start += target;
        us -= step;
    }
}
