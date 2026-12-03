#include "boot.h"
#include "boot_config.h"
#include "image_loader.h"
#include <arc/arch/cpu.h>
#include <arc/klog.h>
#include <arc/panic.h>
#include <arc/soc/soc.h>
#include "arc_pubkey.h"
#include "board.h"
#ifndef ARC_VERSION_STRING
#define ARC_VERSION_STRING "dev"
#endif
#ifndef ARC_BUILD_ID
#define ARC_BUILD_ID "unknown"
#endif
static const uint8_t k_pubkey[32] = ARC_BOOT_PUBKEY_BYTES;
/* Boot stage: verify the kernel image, then hand over. Never returns. */
void arc_boot_main(void)
{
    arc_image_info_t info;
    arc_soc_early_init();
    arc_board_early_init();
    ARC_LOGI("boot", "Zikriyonium Arc boot stage %s (build %s)", ARC_VERSION_STRING, ARC_BUILD_ID);
    ARC_LOGI("boot", "chip %s, trust key id %02x%02x%02x%02x", arc_soc_chip_name(), k_pubkey[0],
             k_pubkey[1], k_pubkey[2], k_pubkey[3]);
    arc_image_status_t st = arc_image_load(ARC_KERNEL_FLASH_OFFSET, k_pubkey,
                                           ARC_MIN_KERNEL_VERSION, &info);
    if (st != ARC_IMG_OK) {
        arc_panic("kernel image rejected: %s", arc_image_status_str(st));
    }
    ARC_LOGI("boot", "kernel v%u verified (%u bytes, sha512 %02x%02x%02x%02x...)",
             (unsigned)info.image_version, (unsigned)info.payload_size, info.payload_sha512[0],
             info.payload_sha512[1], info.payload_sha512[2], info.payload_sha512[3]);
    ARC_LOGI("boot", "jumping to kernel entry 0x%08x", (unsigned)info.entry);
    arc_arch_jump(info.entry);
}
