#include <arc/arch/cpu.h>
#include <arc/soc/regs.h>
#include <arc/soc/soc.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/*
 * The CPU clock is measured, not guessed. The console UART runs at a known baud rate
 * (ARC_CONSOLE_BAUD, the rate the ROM configured and your terminal already uses), so
 * the time a burst of characters takes to leave the transmitter is an exact wall-clock
 * reference. We write 101 carriage returns (invisible on a terminal) into the empty TX
 * FIFO and count CPU cycles until the FIFO has drained: that is 100 character times
 * (10 bits each). Measured frequency is snapped to the ESP32 CPU speeds 40/80/160/240 MHz.
 *
 * If the UART is not timing-accurate (e.g. an emulator) the result is rejected and the
 * 40 MHz crystal speed is assumed. Build with -DARC_CPU_FREQ_MHZ_OVERRIDE= <MHz> to force a value.
 */
#define CAL_CHARS        100u
#define CAL_BITS_PER_CH  10u
#define CAL_TOLERANCE_PCT 8u
#define FIFO_EMPTY_SPINS (1u << 24)
static uint32_t g_cpu_hz = 40000000u;
static uint32_t g_raw_hz;
static const char *g_source = "assumed";
#ifdef ARC_CPU_FREQ_MHZ_OVERRIDE
void arc_soc_clock_init(void)
{
    g_cpu_hz = (uint32_t)ARC_CPU_FREQ_MHZ_OVERRIDE * 1000000u;
    g_source = "build override";
}
#else
static uint32_t tx_fifo_count(void)
{
    return (arc_reg_read(ARC_UART_STATUS_REG) >> ARC_UART_TXFIFO_CNT_SHIFT) & ARC_UART_TXFIFO_CNT_MASK;
}
static bool wait_tx_empty(void)
{
    for (uint32_t i = 0u; i < FIFO_EMPTY_SPINS; i++) {
        if (tx_fifo_count() == 0u) {
            return true;
        }
    }
    return false;
}
void arc_soc_clock_init(void)
{
    static const uint32_t standard_mhz[] = { 40u, 80u, 160u, 240u };
    if (!wait_tx_empty()) {
        g_source = "assumed (UART busy)";
        return;
    }
    uint32_t t0 = arc_arch_cycle_count();
    for (uint32_t i = 0u; i < CAL_CHARS + 1u; i++) {
        arc_reg_write(ARC_UART_FIFO_REG, (uint32_t)'\r');
    }
    uint32_t t1 = t0;
    bool drained = false;
    for (uint32_t i = 0u; i < FIFO_EMPTY_SPINS; i++) {
        if (tx_fifo_count() == 0u) {
            t1 = arc_arch_cycle_count();
            drained = true;
            break;
        }
    }
    if (!drained) {
        g_source = "assumed (UART stalled)";
        return;
    }
    /* cycles over (100 chars * 10 bits) at ARC_CONSOLE_BAUD -> Hz */
    uint64_t hz = (uint64_t)(t1 - t0) * ARC_CONSOLE_BAUD / (CAL_CHARS * CAL_BITS_PER_CH);
    g_raw_hz = (uint32_t)hz;
    for (size_t i = 0u; i < sizeof(standard_mhz) / sizeof(standard_mhz[0]);
i++) {
        uint64_t std_hz = (uint64_t)standard_mhz[i] * 1000000u;
        uint64_t diff = (hz > std_hz) ? hz - std_hz : std_hz - hz;
        if (diff * 100u <= std_hz * CAL_TOLERANCE_PCT) {
            g_cpu_hz = (uint32_t)std_hz;
            g_source = "measured via UART";
            return;
        }
    }
    g_source = "assumed (UART timing not plausible)";
}
#endif
uint32_t arc_soc_cpu_freq_hz(void)
{
    return g_cpu_hz;
}
uint32_t arc_soc_cpu_freq_raw_hz(void)
{
    return g_raw_hz;
}
const char *arc_soc_cpu_freq_source(void)
{
    return g_source;
}
