#ifndef ARC_KV_H
#define ARC_KV_H

#include <arc/flash_dev.h>

/*
 * Persistent key/value store on NOR flash: log-structured, CRC-protected, wear-levelled across
 * all sectors, and safe against power loss at any instant (an interrupted update leaves either
 * the old or the new value, never a corrupt one). Use it for configuration, calibration, counters.
 *
 * Needs at least 2 sectors. One record (key + value) must fit in a sector with its headers.
 */
#define ARC_KV_MAX_KEY   32u
#define ARC_KV_MAX_VALUE 256u

typedef struct {
    const arc_flash_dev_t *dev;
    uint32_t active;        /* sector currently holding the live data */
    uint32_t seq;           /* sequence number of the active sector */
    uint32_t wr;            /* next free offset inside the active sector */
    bool mounted;
} arc_kv_t;

/* Mount the store; formats the region when it holds no valid store. */
arc_status_t arc_kv_mount(arc_kv_t *kv, const arc_flash_dev_t *dev);
arc_status_t arc_kv_set(arc_kv_t *kv, const char *key, const void *value, size_t len);
/* ARC_E_INVAL if the key does not exist; *out_len gets the stored length (may exceed cap: truncated copy). */
arc_status_t arc_kv_get(arc_kv_t *kv, const char *key, void *buf, size_t cap, size_t *out_len);
arc_status_t arc_kv_del(arc_kv_t *kv, const char *key);   /* deleting a missing key is not an error */

#endif /* ARC_KV_H */
