#ifndef ARC_HOST_SHIM_CPU_H
#define ARC_HOST_SHIM_CPU_H
/* Host-test stand-in for the architecture header: no interrupts to mask. */
#include <stdint.h>
static inline uint32_t arc_arch_irq_save(void) { return 0u; }
static inline void arc_arch_irq_restore(uint32_t ps) { (void)ps; }
#endif /* ARC_HOST_SHIM_CPU_H */
