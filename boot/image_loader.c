/*
 * Signed kernel image loader.
 *
 * Order of operations (security relevant):
 *   1. read the fixed-size header, reject foreign data by magic
 *   2. verify the Ed25519 signature over the header BEFORE trusting any field
 *   3. validate version and every segment against the permitted RAM windows
 *   4. stream the payload: each chunk is hashed and written to its destination
 *      from the same buffer (no re-read, so no check/use gap)
 *   5. compare the SHA-512 with the signed value; on mismatch wipe the RAM
 */
#include "image_loader.h"
#include "boot_config.h"
#include "image.h"
#include <arc/soc/flash.h>
#include <arc/lib/string.h>
#include "monocypher-ed25519.h"
#include "monocypher.h"
#define CHUNK_WORDS 1024u
#define CHUNK_BYTES (CHUNK_WORDS * 4u)
static uint32_t g_chunk[CHUNK_WORDS];
static arc_image_header_t g_hdr;
typedef struct {
    uint32_t base;
    uint32_t size;
    bool exec;
} region_t;
static const region_t k_regions[] = {
    { ARC_KERNEL_IRAM_BASE, ARC_KERNEL_IRAM_SIZE, true },
    { ARC_KERNEL_DRAM_BASE, ARC_KERNEL_DRAM_SIZE, false },
};
static bool in_region(const region_t *r, uint32_t addr, uint32_t size)
{
    return addr >= r->base && size <= r->size && (addr - r->base) <= (r->size - size);
}
/* Returns the region fully containing [addr, addr+size), or NULL. */
static const region_t *find_region(uint32_t addr, uint32_t size)
{
    for (size_t i = 0u; i < sizeof(k_regions) / sizeof(k_regions[0]); i++) {
        if (in_region(&k_regions[i], addr, size)) {
            return &k_regions[i];
        }
    }
    return NULL;
}
static bool segments_overlap(const arc_image_header_t *h, uint32_t count) {
    for (uint32_t i = 0u; i < count; i++) {
        for (uint32_t j = i + 1u; j < count; j++) {
            uint32_t a0 = h->segments[i].load_addr;
            uint32_t a1 = a0 + h->segments[i].size;
            uint32_t b0 = h->segments[j].load_addr;
            uint32_t b1 = b0 + h->segments[j].size;
            if (a0 < b1 && b0 < a1) {
                return true;
            }
        }
    }
    return false;
}
static bool layout_valid(const arc_image_header_t *h)
{
    uint32_t total = 0u;
    if (h->segment_count == 0u || h->segment_count > ARC_IMAGE_MAX_SEGMENTS) {
        return false;
    }
    for (uint32_t i = 0u; i < h->segment_count; i++) {
        const arc_image_segment_t *s = &h->segments[i];
        if (s->size == 0u || ((s->load_addr | s->size) & 3u) != 0u) {
            return false;
        }
        if (find_region(s->load_addr, s->size) == NULL) {
            return false;
        }
        if (total > UINT32_MAX - s->size) {
            return false;
        }
        total += s->size;
    }
    if (total != h->payload_size || segments_overlap(h, h->segment_count)) {
        return false;
    }
    /* Entry point must sit inside an executable segment of this image. */
    for (uint32_t i = 0u; i < h->segment_count; i++) {
        const arc_image_segment_t *s = &h->segments[i];
        const region_t *r = find_region(s->load_addr, s->size);
        if (r != NULL && r->exec && h->entry >= s->load_addr && h->entry - s->load_addr < s->size) {
            return true;
        }
    }
    return false;
}
static void wipe_segments(const arc_image_header_t *h)
{
    for (uint32_t i = 0u; i < h->segment_count && i < ARC_IMAGE_MAX_SEGMENTS;
i++) {
        volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)h->segments[i].load_addr;
        for (uint32_t w = 0u; w < h->segments[i].size / 4u; w++) {
            p[w] = 0u;
        }
    }
}
arc_image_status_t arc_image_load(uint32_t flash_offset, const uint8_t pubkey[32],
                                  uint32_t min_version, arc_image_info_t *info) {
    crypto_sha512_ctx sha;
    uint8_t digest[64];
    if (arc_soc_flash_read(flash_offset, &g_hdr, ARC_IMAGE_HEADER_SIZE) != ARC_OK) {
        return ARC_IMG_E_READ;
    }
    if (g_hdr.magic != ARC_IMAGE_MAGIC || g_hdr.format_version != ARC_IMAGE_FORMAT_VERSION ||
        g_hdr.header_size != ARC_IMAGE_HEADER_SIZE) {
        return ARC_IMG_E_NO_IMAGE;
    }
    if (crypto_ed25519_check(g_hdr.signature, pubkey, (const uint8_t *)&g_hdr,
                             ARC_IMAGE_SIGNED_BYTES) != 0) {
        return ARC_IMG_E_SIGNATURE;
    }
    if (g_hdr.image_version < min_version) {
        return ARC_IMG_E_VERSION;
    }
    if (!layout_valid(&g_hdr)) {
        return ARC_IMG_E_LAYOUT;
    }
    crypto_sha512_init(&sha);
    uint32_t src = flash_offset + ARC_IMAGE_HEADER_SIZE;
    for (uint32_t i = 0u; i < g_hdr.segment_count; i++) {
        volatile uint32_t *dst = (volatile uint32_t *) (uintptr_t)g_hdr.segments[i].load_addr;
        uint32_t left = g_hdr.segments[i].size;
        while (left > 0u) {
            uint32_t n = (left > CHUNK_BYTES) ? CHUNK_BYTES : left;
            if (arc_soc_flash_read(src, g_chunk, n) != ARC_OK) {
                wipe_segments(&g_hdr);
                return ARC_IMG_E_READ;
            }
            crypto_sha512_update(&sha, (const uint8_t *)g_chunk, n);
            for (uint32_t w = 0u; w < n / 4u; w++) {
                dst[w] = g_chunk[w];
            }
            dst += n / 4u;
            src += n;
            left -= n;
        }
    }
    crypto_sha512_final(&sha, digest);
    if (crypto_verify64(digest, g_hdr.payload_sha512) != 0) {
        wipe_segments(&g_hdr);
        crypto_wipe(digest, sizeof(digest));
        return ARC_IMG_E_HASH;
    }
    info->entry = g_hdr.entry;
    info->image_version = g_hdr.image_version;
    info->payload_size = g_hdr.payload_size;
    memcpy(info->payload_sha512, digest, sizeof(digest));
    crypto_wipe(&sha, sizeof(sha));
    return ARC_IMG_OK;
}
const char *arc_image_status_str(arc_image_status_t status)
{
    switch (status) {
    case ARC_IMG_OK:          return "ok";
    case ARC_IMG_E_READ:      return "flash read failed";
    case ARC_IMG_E_NO_IMAGE:  return "no kernel image found";
    case ARC_IMG_E_SIGNATURE: return "signature invalid";
    case ARC_IMG_E_VERSION:   return "image version below minimum (rollback blocked)";
    case ARC_IMG_E_LAYOUT:    return "image layout not permitted";
    case ARC_IMG_E_HASH:      return "payload hash mismatch";
    default:                  return "unknown error";
    }
}
