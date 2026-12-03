#ifndef ARC_BOOT_H
#define ARC_BOOT_H
#include <arc/compiler.h>
/* Called from _arc_entry with the stack and .bss ready. Never returns. */
ARC_NORETURN void arc_boot_main(void);
#endif /* ARC_BOOT_H */
