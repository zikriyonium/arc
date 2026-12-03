#include <arc/soc/regs.h>
#include <arc/soc/soc.h>
#include <stdint.h>
static void timg_wdt_disable(uintptr_t base)
{
    arc_reg_write(base + ARC_TIMG_WDTWPROTECT_OFF, ARC_WDT_WKEY);
    arc_reg_write(base + ARC_TIMG_WDTCONFIG0_OFF, 0u);
    arc_reg_write(base + ARC_TIMG_WDTWPROTECT_OFF, 0u);
}
/*
 * The ROM arms the main-system and RTC watchdogs. The boot stage disables them
 * so bring-up code can run; the kernel watchdog service re-arms them under its
 * own control.
 */
void arc_soc_disable_boot_watchdogs(void)
{
    timg_wdt_disable(ARC_TIMG0_BASE);
    timg_wdt_disable(ARC_TIMG1_BASE);
    arc_reg_write(ARC_RTCCNTL_WDTWPROTECT, ARC_WDT_WKEY);
    arc_reg_write(ARC_RTCCNTL_WDTCONFIG0, 0u);
    arc_reg_write(ARC_RTCCNTL_WDTWPROTECT, 0u);
}

/*
 * Main-system watchdog 0 (TIMG0). Stage 0 resets the whole system when the hold time runs
 * out; feeding restarts the count. The counter runs at APB/prescale, with prescale chosen so
 * one tick is 1 ms at the 40 MHz crystal clock (2 ticks/ms at the 80 MHz PLL-derived APB).
 */
#define MWDT_CFG0   (ARC_TIMG0_BASE + ARC_TIMG_WDTCONFIG0_OFF)
#define MWDT_CFG1   (ARC_TIMG0_BASE + 0x4Cu)
#define MWDT_CFG2   (ARC_TIMG0_BASE + 0x50u)
#define MWDT_FEED   (ARC_TIMG0_BASE + 0x60u)
#define MWDT_WPROT  (ARC_TIMG0_BASE + ARC_TIMG_WDTWPROTECT_OFF)
#define MWDT_EN             (1u << 31)
#define MWDT_STG0_RESET_SYS (3u << 29)
#define MWDT_SYS_RST_LEN(n) ((uint32_t)(n) << 15)
#define MWDT_CPU_RST_LEN(n) ((uint32_t)(n) << 18)
#define MWDT_PRESCALE       40000u
void arc_soc_wdt_arm(uint32_t timeout_ms)
{
    uint32_t cpu_hz = arc_soc_cpu_freq_hz();
    uint32_t apb_hz = (cpu_hz <= 40000000u) ? cpu_hz : 80000000u;
    uint32_t ticks_per_ms = apb_hz / MWDT_PRESCALE / 1000u;
    if (ticks_per_ms == 0u) {
        ticks_per_ms = 1u;
    }
    arc_reg_write(MWDT_WPROT, ARC_WDT_WKEY);
    arc_reg_write(MWDT_CFG0, 0u);                                   /* stop
while reprogramming */
    arc_reg_write(MWDT_CFG1, MWDT_PRESCALE << 16);
    arc_reg_write(MWDT_CFG2, timeout_ms * ticks_per_ms);            /* stage 0 hold time */
    arc_reg_write(MWDT_CFG0, MWDT_EN | MWDT_STG0_RESET_SYS | MWDT_SYS_RST_LEN(1) | MWDT_CPU_RST_LEN(1));
    arc_reg_write(MWDT_FEED, 1u);
    arc_reg_write(MWDT_WPROT, 0u);
}
void arc_soc_wdt_feed(void)
{
    arc_reg_write(MWDT_WPROT, ARC_WDT_WKEY);
    arc_reg_write(MWDT_FEED, 1u);
    arc_reg_write(MWDT_WPROT, 0u);
}
