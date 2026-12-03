#include <arc/arch/cpu.h>
#include <arc/irq.h>
#include <arc/task.h>
typedef struct {
    arc_irq_handler_t handler;
    void *ctx;
} irq_slot_t;
static irq_slot_t g_slots[ARC_ARCH_IRQ_COUNT];
static volatile uint32_t g_spurious;
void arc_irq_init(void)
{
    uint32_t ps = arc_arch_irq_save();
    arc_arch_intenable_set(0u);
    for (uint32_t i = 0u; i < ARC_ARCH_IRQ_COUNT; i++) {
        g_slots[i].handler = NULL;
        g_slots[i].ctx = NULL;
    }
    g_spurious = 0u;
    arc_arch_irq_restore(ps);
}
arc_status_t arc_irq_register(uint32_t irq, arc_irq_handler_t handler, void *ctx)
{
    arc_status_t rc = ARC_OK;
    if (irq >= ARC_ARCH_IRQ_COUNT || handler == NULL ||
        (ARC_ARCH_IRQ_LEVEL1_MASK & (1u << irq)) == 0u) {
        return ARC_E_INVAL;
    }
    uint32_t ps = arc_arch_irq_save();
    if (g_slots[irq].handler != NULL) {
        rc = ARC_E_BUSY;
    } else {
        g_slots[irq].handler = handler;
        g_slots[irq].ctx = ctx;
    }
    arc_arch_irq_restore(ps);
    return rc;
}
arc_status_t arc_irq_unregister(uint32_t irq)
{
    if (irq >= ARC_ARCH_IRQ_COUNT) {
        return ARC_E_INVAL;
    }
    uint32_t ps = arc_arch_irq_save();
    arc_arch_intenable_set(arc_arch_intenable_get() & ~(1u << irq));
    g_slots[irq].handler = NULL;
    g_slots[irq].ctx = NULL;
    arc_arch_irq_restore(ps);
    return ARC_OK;
}
void arc_irq_enable(uint32_t irq)
{
    if (irq < ARC_ARCH_IRQ_COUNT) {
        uint32_t ps = arc_arch_irq_save();
        arc_arch_intenable_set(arc_arch_intenable_get() | (1u << irq));
        arc_arch_irq_restore(ps);
    }
}
void arc_irq_disable(uint32_t irq)
{
    if (irq < ARC_ARCH_IRQ_COUNT) {
        uint32_t ps = arc_arch_irq_save();
        arc_arch_intenable_set(arc_arch_intenable_get() & ~(1u << irq));
        arc_arch_irq_restore(ps);
    }
}
uint32_t arc_irq_spurious_count(void)
{
    return g_spurious;
}
/* Runs with level-1 interrupts masked, on the interrupted task's stack. */
static uint32_t g_isr_depth;
bool arc_in_isr(void)
{
    return g_isr_depth != 0u;
}
uint32_t arc_irq_dispatch(void)
{
    g_isr_depth++;
    /* Bounded: a line that re-asserts forever cannot starve the CPU of the vector exit. */
    for (uint32_t pass = 0u; pass < 8u; pass++) {
        uint32_t pending = arc_arch_interrupt_get() & arc_arch_intenable_get() &
                           ARC_ARCH_IRQ_LEVEL1_MASK;
        if (pending == 0u) {
            break;
        }
        while (pending != 0u) {
            uint32_t irq = (uint32_t)__builtin_ctz(pending);
            pending &= pending - 1u;
            const irq_slot_t *slot = &g_slots[irq];
            if (slot->handler != NULL) {
                slot->handler(slot->ctx);
            } else {
                g_spurious++;
                arc_arch_intenable_set(arc_arch_intenable_get() & ~(1u << irq));
            }
            arc_arch_interrupt_clear(1u << irq);   /* edge/software lines;
level lines ignore it */
        }
    }
    g_isr_depth--;
    return arc_sched_dispatch();
}
