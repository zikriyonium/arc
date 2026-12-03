#ifndef ARC_HOST_SHIM_PANIC_H
#define ARC_HOST_SHIM_PANIC_H
/* Host-test stand-in: arc_panic is implemented by the test so it can be observed. */
#include <arc/compiler.h>
ARC_NORETURN void arc_panic(const char *fmt, ...) ARC_PRINTF(1, 2);
#endif /* ARC_HOST_SHIM_PANIC_H */
