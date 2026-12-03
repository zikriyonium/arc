#include <arc/soc/regs.h>
#include <arc/soc/soc.h>
/* Upper bound on busy-wait so a stuck UART can never hang a fatal path. */
#define UART_TX_SPIN_LIMIT      (1u << 20)
#define UART_TX_FIFO_HIGH_WATER (ARC_UART_TX_FIFO_DEPTH - 8u)
void arc_soc_putc(char c)
{
    uint32_t spin = UART_TX_SPIN_LIMIT;
    for (;;) {
        uint32_t status = arc_reg_read(ARC_UART_STATUS_REG);
        uint32_t used = (status >> ARC_UART_TXFIFO_CNT_SHIFT) & ARC_UART_TXFIFO_CNT_MASK;
        if (used < UART_TX_FIFO_HIGH_WATER) {
            break;
        }
        if (spin-- == 0u) {
            return;
        }
    }
    arc_reg_write(ARC_UART_FIFO_REG, (uint32_t)(uint8_t)c);
}
