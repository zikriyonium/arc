#ifndef ARC_BOOT_CONFIG_H
#define ARC_BOOT_CONFIG_H
/* Flash offset of the kernel image (partition table arrives in a later stage).
*/
#define ARC_KERNEL_FLASH_OFFSET   0x10000u
/* Oldest kernel image version the boot stage accepts (rollback floor). */
#ifndef ARC_MIN_KERNEL_VERSION
#define ARC_MIN_KERNEL_VERSION    1u
#endif
/*
 * RAM the kernel image may occupy. The boot stage's own IRAM/DRAM lies below
 * these windows, so loading can never overwrite running boot code.
 */
#define ARC_KERNEL_IRAM_BASE      0x40090000u
#define ARC_KERNEL_IRAM_SIZE      0x00010000u
#define ARC_KERNEL_DRAM_BASE      0x3FFC0000u
#define ARC_KERNEL_DRAM_SIZE      0x00020000u
#endif /* ARC_BOOT_CONFIG_H */
