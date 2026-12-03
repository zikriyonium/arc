#include "kinit.h"
#include <arc/console.h>
#include <arc/klog.h>
#include <arc/soc/soc.h>
#include "board.h"
#ifndef ARC_VERSION_STRING
#define ARC_VERSION_STRING "dev"
#endif
#ifndef ARC_BUILD_ID
#define ARC_BUILD_ID "unknown"
#endif
void arc_kernel_print_banner(void)
{
    arc_kprintf("\n");
    arc_kprintf("  +------------------------------------------+\n");
    arc_kprintf("  |   ZZZZZZ                                 |\n");
    arc_kprintf("  |      ZZ     Z I K R I Y O N I U M        |\n");
    arc_kprintf("  |     ZZ                 A  R  C           |\n");
    arc_kprintf("  |    ZZ                                    |\n");
    arc_kprintf("  |   ZZZZZZ    (c) ZEAIPC                   |\n");
    arc_kprintf("  +------------------------------------------+\n");
    arc_kprintf("  Zikriyonium Arc %s (build %s)\n\n", ARC_VERSION_STRING, ARC_BUILD_ID);
}
void arc_kernel_print_platform(void)
{
    uint8_t mac[6];
    arc_soc_read_mac(mac);
    ARC_LOGI("kernel", "chip     : %s", arc_soc_chip_name());
    ARC_LOGI("kernel", "board    : %s", arc_board_name());
    ARC_LOGI("kernel", "reset    : %s", arc_reset_reason_str(arc_soc_reset_reason()));
    ARC_LOGI("kernel", "base mac : %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2],
             mac[3], mac[4], mac[5]);
    ARC_LOGI("kernel", "watchdogs: disabled by boot stage");
}
