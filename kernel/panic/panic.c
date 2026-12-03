#include <arc/arch/cpu.h>
#include <arc/console.h>
#include <arc/panic.h>
#include <arc/soc/soc.h>
#include <stdarg.h>
static volatile uint32_t g_panic_depth;
/* Returns true for the first caller; false if a panic is already running. */
bool arc_panic_enter(void)
{
    return g_panic_depth++ == 0u;
}
void arc_panic_finish(void)
{
    arc_arch_irq_mask_all();
#if ARC_PANIC_ACTION == 1
    arc_kprintf("Resetting...\n");
    arc_soc_reset();
#else
    arc_kprintf("System halted.\n");
    arc_arch_halt();
#endif
}
void arc_panic(const char *fmt, ...)
{
    va_list ap;
    if (!arc_panic_enter()) {
        arc_kprintf("\n*** ARC PANIC: nested panic ***\n");
        arc_panic_finish();
    }
    arc_kprintf("\n*** ARC PANIC: ");
    va_start(ap, fmt);
    (void)arc_kvprintf(fmt, ap);
    va_end(ap);
    arc_kprintf(" ***\n");
    arc_panic_finish();
}
void arc_assert_fail(const char *expr, const char *file, int line)
{
    arc_panic("assertion failed: %s (%s:%d)", expr, file, line);
}
