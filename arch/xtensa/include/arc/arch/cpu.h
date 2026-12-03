#ifndef ARC_ARCH_CPU_H
#define ARC_ARCH_CPU_H
#include <arc/arch/xtensa_defs.h>
#include <arc/compiler.h>
#include <stdint.h>
static inline uint32_t arc_arch_cycle_count(void)
{
    uint32_t v;
    __asm__ volatile("rsr.ccount %0" : "=a"(v));
    return v;
}
static inline void arc_arch_irq_mask_all(void)
{
    __asm__ volatile("wsr.intenable %0\n\trsync" : : "a"(0u) : "memory");
}
static inline void arc_arch_wait_for_interrupt(void)
{
    __asm__ volatile("waiti 0" : : : "memory");
}
/*
 * Interrupt control. save() masks every maskable interrupt (level <= 3) and returns the
 * previous PS; pass it to restore(). enable_all() lowers the mask to level 0.
 */
static inline uint32_t arc_arch_irq_save(void)
{
    uint32_t ps;
    __asm__ volatile("rsil %0, 3" : "=a"(ps) : : "memory");
    return ps;
}
static inline void arc_arch_irq_restore(uint32_t ps)
{
    __asm__ volatile("wsr.ps %0\n\trsync" : : "a"(ps) : "memory");
}
static inline void arc_arch_irq_enable_all(void)
{
    uint32_t ps;
    __asm__ volatile("rsil %0, 0" : "=a"(ps) : : "memory");
}
static inline uint32_t arc_arch_intenable_get(void)
{
    uint32_t v;
    __asm__ volatile("rsr.intenable %0" : "=a"(v));
    return v;
}
static inline void arc_arch_intenable_set(uint32_t mask)
{
    __asm__ volatile("wsr.intenable %0\n\trsync" : : "a"(mask) : "memory");
}
static inline uint32_t arc_arch_interrupt_get(void)
{
    uint32_t v;
    __asm__ volatile("rsr.interrupt %0" : "=a"(v));
    return v;
}
static inline void arc_arch_interrupt_clear(uint32_t mask)
{
    __asm__ volatile("wsr.intclear %0\n\tesync" : : "a"(mask) : "memory");
}
/* Raise a software interrupt line (7 = level-1 software interrupt). */
static inline void arc_arch_interrupt_set(uint32_t mask)
{
    __asm__ volatile("wsr.intset %0\n\tesync" : : "a"(mask) : "memory");
}

static inline void arc_arch_ccompare0_set(uint32_t value)
{
    __asm__ volatile("wsr.ccompare0 %0\n\tesync" : : "a"(value) : "memory");
}
/* Make freshly written code (e.g. loaded into IRAM) visible to instruction fetch. */
static inline void arc_arch_sync_code(void)
{
    __asm__ volatile("memw\n\tisync" : : : "memory");
}
/* Write all live register windows of the caller to its stack (normal mode only). */
void arc_arch_spill_windows(void);
/* Mask interrupts and transfer control to a verified image entry point. */
ARC_NORETURN void arc_arch_jump(uint32_t entry);
/* Stop this CPU forever with all interrupts masked. */
ARC_NORETURN void arc_arch_halt(void);
#endif /* ARC_ARCH_CPU_H */
