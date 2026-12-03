#include <arc/soc/flash.h>
/* ESP32 ROM: esp_rom_spiflash_read(src_addr, dest, len) -> 0 on success. */
typedef int32_t (*rom_spiflash_read_fn)(uint32_t src_addr, uint32_t *dest, int32_t len);
#define ARC_ROM_SPIFLASH_READ ((rom_spiflash_read_fn)0x40062ED8u)
#define FLASH_READ_CHUNK 4096u
#define FLASH_MAX_SIZE   (16u * 1024u * 1024u)
arc_status_t arc_soc_flash_read(uint32_t offset, void *dst, size_t len)
{
    uint32_t *out = dst;
    if (((offset | (uint32_t)(uintptr_t)dst | (uint32_t)len) & 3u) != 0u) {
        return ARC_E_INVAL;
    }
    if (offset > FLASH_MAX_SIZE || len > FLASH_MAX_SIZE - offset) {
        return ARC_E_INVAL;
    }
    while (len > 0u) {
        uint32_t n = (len > FLASH_READ_CHUNK) ? FLASH_READ_CHUNK : (uint32_t)len;
        if (ARC_ROM_SPIFLASH_READ(offset, out, (int32_t)n) != 0) {
            return ARC_E_IO;
        }
        offset += n;
        out += n / 4u;
        len -= n;
    }
    return ARC_OK;
}
