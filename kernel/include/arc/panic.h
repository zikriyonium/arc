#ifndef ARC_PANIC_H
#define ARC_PANIC_H
#include <arc/compiler.h>
#include <stdbool.h>
/* 0 = halt (development default), 1 = reset the SoC (release builds). */
#ifndef ARC_PANIC_ACTION
#define ARC_PANIC_ACTION 0
#endif
ARC_NORETURN void arc_panic(const char *fmt, ...) ARC_PRINTF(1, 2);
ARC_NORETURN void arc_assert_fail(const char *expr, const char *file, int line);
/* Called after a fatal report has been printed. Never returns. */
ARC_NORETURN void arc_panic_finish(void);
/* True if a panic is already in progress (nested fault protection). */
bool arc_panic_enter(void);
#define ARC_ASSERT(cond) \
    do { if (ARC_UNLIKELY(!(cond))) arc_assert_fail(#cond, __FILE__, __LINE__); } while (0)
#endif /* ARC_PANIC_H */
