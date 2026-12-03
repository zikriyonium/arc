#ifndef ARC_IRQ_H
#define ARC_IRQ_H
#include <arc/types.h>
typedef void (*arc_irq_handler_t)(void *ctx);
/* Reset the handler table. Call once before enabling interrupts. */
void arc_irq_init(void);
/* Attach a handler to a CPU interrupt line (0..31). Fails if the line is taken. */
arc_status_t arc_irq_register(uint32_t irq, arc_irq_handler_t handler, void *ctx);
arc_status_t arc_irq_unregister(uint32_t irq);
void arc_irq_enable(uint32_t irq);
void arc_irq_disable(uint32_t irq);
/* Interrupts that fired with no handler attached (the line is disabled when this happens). */
uint32_t arc_irq_spurious_count(void);
/*
 * Entries from the architecture vector code (level-1 interrupt and syscall). They return 1
 * when the running task changed, 0 otherwise. Not for general use.
 */
uint32_t arc_irq_dispatch(void);
uint32_t arc_syscall_dispatch(void);
#endif /* ARC_IRQ_H */
