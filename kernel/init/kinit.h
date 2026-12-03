#ifndef ARC_KINIT_H
#define ARC_KINIT_H
#include <arc/compiler.h>
void arc_kernel_print_banner(void);
void arc_kernel_print_platform(void);
void arc_kernel_selftest(void);
void arc_kernel_selftest_sched(void);
void arc_kernel_selftest_services(void);
void arc_kernel_selftest_sensors(void);
/* Entry from the signed-image loader (see boot/). Never returns. */
ARC_NORETURN void arc_kernel_entry(void);
#endif /* ARC_KINIT_H */
