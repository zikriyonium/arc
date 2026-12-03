#ifndef ARC_SOC_H
#define ARC_SOC_H
#include <arc/compiler.h>
#include <stdint.h>
typedef enum {
    ARC_RESET_UNKNOWN = 0,
    ARC_RESET_POWERON,
    ARC_RESET_SOFTWARE,
    ARC_RESET_DEEPSLEEP,
    ARC_RESET_WATCHDOG,
    ARC_RESET_BROWNOUT,
    ARC_RESET_EXTERNAL,
    ARC_RESET_OTHER
} arc_reset_reason_t;
void arc_soc_early_init(void);
void arc_soc_putc(char c);
const char *arc_soc_chip_name(void);
void arc_soc_read_mac(uint8_t mac[6]);
arc_reset_reason_t arc_soc_reset_reason(void);
const char *arc_reset_reason_str(arc_reset_reason_t reason);
ARC_NORETURN void arc_soc_reset(void);
void arc_soc_disable_boot_watchdogs(void);

/* Hardware watchdog (resets the chip if not fed within timeout_ms). */
void arc_soc_wdt_arm(uint32_t timeout_ms);
void arc_soc_wdt_feed(void);
/*
 * CPU clock. arc_soc_clock_init() measures it once (call before enabling interrupts); the
 * getters return the result. Until then, and if measurement is impossible, 40 MHz is assumed.
 */
void arc_soc_clock_init(void);
uint32_t arc_soc_cpu_freq_hz(void);
uint32_t arc_soc_cpu_freq_raw_hz(void);     /* unrounded measurement (0 if none) */
const char *arc_soc_cpu_freq_source(void);
#endif /* ARC_SOC_H */
