#ifndef ARC_SOC_ESP32_REGS_H
#define ARC_SOC_ESP32_REGS_H
#include <stdint.h>
static inline uint32_t arc_reg_read(uintptr_t addr)
{
    return *(volatile uint32_t *)addr;
}
static inline void arc_reg_write(uintptr_t addr, uint32_t value)
{
    *(volatile uint32_t *)addr = value;
}
/* UART0 */
#define ARC_UART0_BASE            0x3FF40000u
#define ARC_UART_FIFO_REG         (ARC_UART0_BASE + 0x00u)
#define ARC_UART_STATUS_REG       (ARC_UART0_BASE + 0x1Cu)
#define ARC_UART_TXFIFO_CNT_SHIFT 16u
#define ARC_UART_TXFIFO_CNT_MASK  0xFFu
#define ARC_UART_TX_FIFO_DEPTH    128u
/* Timer groups (main system watchdogs) */
#define ARC_TIMG0_BASE            0x3FF5F000u
#define ARC_TIMG1_BASE            0x3FF60000u
#define ARC_TIMG_WDTCONFIG0_OFF   0x48u
#define ARC_TIMG_WDTWPROTECT_OFF  0x64u
#define ARC_WDT_WKEY              0x50D83AA1u
/* RTC controller */
#define ARC_RTCCNTL_BASE          0x3FF48000u
#define ARC_RTCCNTL_OPTIONS0_REG  (ARC_RTCCNTL_BASE + 0x00u)
#define ARC_RTCCNTL_SW_SYS_RST    (1u << 31)
#define ARC_RTCCNTL_RESET_STATE   (ARC_RTCCNTL_BASE + 0x34u)
#define ARC_RTCCNTL_RESET_MASK    0x3Fu
#define ARC_RTCCNTL_WDTCONFIG0    (ARC_RTCCNTL_BASE + 0x8Cu)
#define ARC_RTCCNTL_WDTWPROTECT   (ARC_RTCCNTL_BASE + 0xA4u)
/* eFuse block 0 read registers */
#define ARC_EFUSE_BASE            0x3FF5A000u
#define ARC_EFUSE_BLK0_RDATA1     (ARC_EFUSE_BASE + 0x04u)
#define ARC_EFUSE_BLK0_RDATA2     (ARC_EFUSE_BASE + 0x08u)
/* Console UART rate the ROM leaves configured (used to time the CPU clock). */
#define ARC_CONSOLE_BAUD          115200u
#endif /* ARC_SOC_ESP32_REGS_H */
