#include <arc/arch/cpu.h>
void arc_arch_halt(void)
{
    for (;;) {
        arc_arch_irq_mask_all();
        arc_arch_wait_for_interrupt();
    }
}
void arc_arch_jump(uint32_t entry)
{
    arc_arch_irq_mask_all();
    arc_arch_sync_code();
    __asm__ volatile("jx %0" : : "a"(entry));
    __builtin_unreachable();
}
