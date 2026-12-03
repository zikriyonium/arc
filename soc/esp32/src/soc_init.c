#include <arc/soc/soc.h>
/* First C code after reset: only what is needed to run and report. */
void arc_soc_early_init(void)
{
    arc_soc_disable_boot_watchdogs();
}
