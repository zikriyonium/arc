/* Fatal exception report for Xtensa. Entered from vectors.S on the panic stack. */
#include <arc/arch/frame.h>
#include <arc/console.h>
#include <arc/irq.h>
#include <arc/panic.h>
static const char *exccause_name(uint32_t cause)
{
    switch (cause) {
    case 0:  return "IllegalInstruction";
    case 1:  return "Syscall";
    case 2:  return "InstructionFetchError";
    case 3:  return "LoadStoreError";
    case 4:  return "Level1Interrupt";
    case 5:  return "Alloca";
    case 6:  return "IntegerDivideByZero";
    case 8:  return "Privileged";
    case 9:  return "LoadStoreAlignment";
    case 12: return "InstrPIFDataError";
    case 13: return "LoadStorePIFDataError";
    case 14: return "InstrPIFAddrError";
    case 15: return "LoadStorePIFAddrError";
    case 20: return "InstFetchProhibited";
    case 28: return "LoadProhibited";
    case 29: return "StoreProhibited";
    default:
        if (cause >= 32u && cause <= 39u) {
            return "CoprocessorDisabled";
        }
        return "Unknown";
    }
}
static const char *vector_name(uint32_t id)
{
    switch (id) {
    case ARC_VEC_LEVEL2: return "Level2Interrupt";
    case ARC_VEC_LEVEL3: return "Level3Interrupt";
    case ARC_VEC_LEVEL4: return "Level4Interrupt";
    case ARC_VEC_LEVEL5: return "Level5Interrupt";
    case ARC_VEC_DEBUG:  return "DebugException";
    case ARC_VEC_NMI:    return "NMI";
    case ARC_VEC_KERNEL: return "KernelException";
    case ARC_VEC_USER:   return "UserException";
    case ARC_VEC_DOUBLE: return "DoubleException";
    default:             return "UnknownVector";
    }
}
ARC_NORETURN void arc_exception_c(const arc_exc_frame_t *f);
void arc_exception_c(const arc_exc_frame_t *f)
{
    if (!arc_panic_enter()) {
        arc_kprintf("\n*** ARC PANIC: nested fault, pc=0x%08x ***\n", (unsigned)f->pc);
        arc_panic_finish();
    }
    arc_kprintf("\n*** ARC PANIC: %s (cause %u: %s) ***\n", vector_name(f->vector),
                (unsigned)f->exccause, exccause_name(f->exccause));
    arc_kprintf("PC      : 0x%08x  PS: 0x%08x  SAR: 0x%08x\n", (unsigned)f->pc,
                (unsigned)f->ps, (unsigned)f->sar);
    arc_kprintf("EXCVADDR: 0x%08x  WB: %u  WS: 0x%08x\n", (unsigned)f->excvaddr,
                (unsigned)f->windowbase, (unsigned)f->windowstart);
    for (unsigned i = 0; i < 16u; i += 4u) {
        arc_kprintf("A%-2u 0x%08x  A%-2u 0x%08x  A%-2u 0x%08x  A%-2u 0x%08x\n",
                    i, (unsigned)f->a[i], i + 1u, (unsigned)f->a[i + 1u],
                    i + 2u, (unsigned)f->a[i + 2u], i + 3u, (unsigned)f->a[i + 3u]);
    }
    arc_panic_finish();
}
/*
 * Defaults for images without an interrupt/scheduler subsystem (the boot stage keeps all
 * interrupts masked, so reaching these is a fault). The kernel provides the real ones.
 */
ARC_WEAK uint32_t arc_irq_dispatch(void)
{
    arc_panic("unexpected interrupt in an image without an IRQ subsystem");
}
ARC_WEAK uint32_t arc_syscall_dispatch(void)
{
    arc_panic("unexpected syscall in an image without a scheduler");
}
