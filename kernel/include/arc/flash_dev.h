#ifndef ARC_FLASH_DEV_H
#define ARC_FLASH_DEV_H

#include <arc/types.h>

/*
 * NOR flash region abstraction. write() can only clear bits (1 -> 0) and needs 4-byte aligned
 * offset and length; erase() restores a whole sector to 0xFF. Offsets are relative to the region.
 */
typedef struct {
    uint32_t sector_size;
    uint32_t sector_count;
    arc_status_t (*read)(void *ctx, uint32_t off, void *dst, size_t n);
    arc_status_t (*write)(void *ctx, uint32_t off, const void *src, size_t n);
    arc_status_t (*erase)(void *ctx, uint32_t sector);
    void *ctx;
} arc_flash_dev_t;

#endif /* ARC_FLASH_DEV_H */
