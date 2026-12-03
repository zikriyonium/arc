#ifndef ARC_BOOT_IMAGE_H
#define ARC_BOOT_IMAGE_H
/*
 * Zikriyonium Arc signed image ("ARCK").
 *
 *   [ header 192 B ][ payload: segment 0 data | segment 1 data | ... ]
 *
 * The Ed25519 signature covers header bytes [0, 128). Those bytes include the
 * SHA-512 of the payload, so one signature authenticates the whole image.
 * All integers are little-endian. Segment sizes are multiples of 4.
 */
#include <arc/compiler.h>
#include <stddef.h>
#include <stdint.h>
#define ARC_IMAGE_MAGIC           0x4B435241u /* "ARCK" */
#define ARC_IMAGE_FORMAT_VERSION  1u
#define ARC_IMAGE_MAX_SEGMENTS    4u
#define ARC_IMAGE_SIGNED_BYTES    128u
#define ARC_IMAGE_HEADER_SIZE     192u
typedef struct {
    uint32_t load_addr;
    uint32_t size;
} arc_image_segment_t;
typedef struct {
    uint32_t magic;
    uint16_t format_version;
    uint16_t header_size;
    uint32_t flags;
    uint32_t image_version;
    uint32_t entry;
    uint32_t payload_size;
    uint32_t segment_count;
    arc_image_segment_t segments[ARC_IMAGE_MAX_SEGMENTS];
    uint8_t payload_sha512[64];
    uint8_t reserved[4];
    uint8_t signature[64];
} arc_image_header_t;
ARC_STATIC_ASSERT(offsetof(arc_image_header_t, signature) == ARC_IMAGE_SIGNED_BYTES,
                  "signature must follow the signed region");
ARC_STATIC_ASSERT(sizeof(arc_image_header_t) == ARC_IMAGE_HEADER_SIZE, "image header size");
#endif /* ARC_BOOT_IMAGE_H */
