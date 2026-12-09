/*
 * Log-structured key/value store. Layout of a sector:
 *   header (16 B): magic, sequence, crc of (magic, seq), commit word (0 = sector is complete)
 *   records:       12 B header {0xA5, key_len, flags, 0xFF, val_len(2), 0xFFFF, crc32} + key + value,
 *                  padded to 4 bytes. flags bit 0 = tombstone (key deleted).
 * Updates append; when the active sector is full the live records are copied to the next sector,
 * which only becomes valid once its commit word is programmed - an interrupted copy is ignored
 * at the next mount and the old sector keeps serving.
 */
#include <arc/kv.h>
#include <arc/lib/string.h>

#define SEC_MAGIC     0x564B5241u            /* "ARKV" */
#define SEC_HDR_SIZE  16u
#define REC_MAGIC     0xA5u
#define REC_HDR_SIZE  12u
#define FLAG_TOMB     0x01u
#define ERASED32      0xFFFFFFFFu

typedef struct {
    uint32_t off;               /* offset of the record header inside the sector */
    uint32_t size;              /* total padded size */
    uint8_t key_len;
    uint8_t flags;
    uint16_t val_len;
} rec_t;

static uint32_t crc32_update(uint32_t crc, const uint8_t *p, size_t n)
{
    crc = ~crc;
    while (n-- > 0u) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

static uint32_t align4(uint32_t v) { return (v + 3u) & ~3u; }
static uint32_t sec_base(const arc_kv_t *kv, uint32_t s) { return s * kv->dev->sector_size; }

static arc_status_t rd(const arc_kv_t *kv, uint32_t sec, uint32_t off, void *dst, size_t n)
{
    return kv->dev->read(kv->dev->ctx, sec_base(kv, sec) + off, dst, n);
}

static arc_status_t wr_(const arc_kv_t *kv, uint32_t sec, uint32_t off, const void *src, size_t n)
{
    return kv->dev->write(kv->dev->ctx, sec_base(kv, sec) + off, src, n);
}

static uint32_t hdr_crc(uint32_t seq)
{
    uint32_t m = SEC_MAGIC;
    uint32_t c = crc32_update(0u, (const uint8_t *)&m, 4u);
    return crc32_update(c, (const uint8_t *)&seq, 4u);
}

/* Valid and complete sector? Returns its sequence number in *seq. */
static bool sector_valid(const arc_kv_t *kv, uint32_t sec, uint32_t *seq)
{
    uint32_t h[4];

    if (rd(kv, sec, 0u, h, sizeof(h)) != ARC_OK || h[0] != SEC_MAGIC || h[2] != hdr_crc(h[1]) || h[3] != 0u) {
        return false;
    }
    *seq = h[1];
    return true;
}

/* Parse the record at off. Returns 1 = valid record, 0 = free space (erased), -1 = corrupt/torn. */
static int rec_parse(const arc_kv_t *kv, uint32_t sec, uint32_t off, rec_t *r, uint8_t *key, uint8_t *val)
{
    uint8_t h[REC_HDR_SIZE];
    uint32_t limit = kv->dev->sector_size;

    if (off + REC_HDR_SIZE > limit) {
        return 0;
    }
    if (rd(kv, sec, off, h, sizeof(h)) != ARC_OK) {
        return -1;
    }
    bool blank = true;
    for (uint32_t i = 0u; i < REC_HDR_SIZE; i++) {
        if (h[i] != 0xFFu) {
            blank = false;
        }
    }
    if (blank) {
        return 0;
    }
    uint32_t key_len = h[1];
    uint32_t val_len = (uint32_t)h[4] | ((uint32_t)h[5] << 8);
    if (h[0] != REC_MAGIC || key_len == 0u || key_len > ARC_KV_MAX_KEY || val_len > ARC_KV_MAX_VALUE ||
        off + align4(REC_HDR_SIZE + key_len + val_len) > limit) {
        return -1;
    }
    uint8_t body[ARC_KV_MAX_KEY + ARC_KV_MAX_VALUE];
    if (rd(kv, sec, off + REC_HDR_SIZE, body, key_len + val_len) != ARC_OK) {
        return -1;
    }
    uint32_t stored = (uint32_t)h[8] | ((uint32_t)h[9] << 8) | ((uint32_t)h[10] << 16) | ((uint32_t)h[11] << 24);
    uint32_t c = crc32_update(0u, h, 8u);
    c = crc32_update(c, body, key_len + val_len);
    if (c != stored) {
        return -1;
    }
    r->off = off;
    r->size = align4(REC_HDR_SIZE + key_len + val_len);
    r->key_len = (uint8_t)key_len;
    r->flags = h[2];
    r->val_len = (uint16_t)val_len;
    if (key != NULL) {
        memcpy(key, body, key_len);
    }
    if (val != NULL) {
        memcpy(val, body + key_len, val_len);
    }
    return 1;
}

/*
 * Like rec_parse, but steps over torn/corrupt bytes (an interrupted write) word by word until the
 * next intact record or the free space. *off is moved to the record that was found.
 */
static int rec_next(const arc_kv_t *kv, uint32_t sec, uint32_t *off, rec_t *r, uint8_t *key, uint8_t *val)
{
    for (;;) {
        int p = rec_parse(kv, sec, *off, r, key, val);
        if (p != -1) {
            return p;
        }
        *off += 4u;
        if (*off + REC_HDR_SIZE > kv->dev->sector_size) {
            return 0;
        }
    }
}

/* First position after which the sector is entirely erased (skips torn leftovers). */
static uint32_t find_end(const arc_kv_t *kv, uint32_t sec)
{
    uint32_t end = kv->dev->sector_size;

    while (end > SEC_HDR_SIZE) {
        uint32_t w;
        if (rd(kv, sec, end - 4u, &w, 4u) != ARC_OK || w != ERASED32) {
            break;
        }
        end -= 4u;
    }
    return end;
}

static arc_status_t sector_format(arc_kv_t *kv, uint32_t sec, uint32_t seq, bool commit)
{
    uint32_t h[4] = { SEC_MAGIC, seq, hdr_crc(seq), ERASED32 };
    arc_status_t rc = kv->dev->erase(kv->dev->ctx, sec);

    if (rc == ARC_OK) {
        rc = wr_(kv, sec, 0u, h, sizeof(h));
    }
    if (rc == ARC_OK && commit) {
        uint32_t zero = 0u;
        rc = wr_(kv, sec, 12u, &zero, 4u);
    }
    return rc;
}

arc_status_t arc_kv_mount(arc_kv_t *kv, const arc_flash_dev_t *dev)
{
    uint32_t best = 0u;
    uint32_t best_seq = 0u;
    bool found = false;

    if (kv == NULL || dev == NULL || dev->sector_count < 2u || dev->sector_size < 256u ||
        (dev->sector_size & 3u) != 0u) {
        return ARC_E_INVAL;
    }
    kv->dev = dev;
    kv->mounted = false;
    for (uint32_t s = 0u; s < dev->sector_count; s++) {
        uint32_t seq;
        if (sector_valid(kv, s, &seq) && (!found || (int32_t)(seq - best_seq) > 0)) {
            best = s;
            best_seq = seq;
            found = true;
        }
    }
    if (!found) {
        arc_status_t rc = sector_format(kv, 0u, 1u, true);
        if (rc != ARC_OK) {
            return rc;
        }
        best = 0u;
        best_seq = 1u;
    }
    kv->active = best;
    kv->seq = best_seq;
    kv->wr = find_end(kv, best);
    if (kv->wr < SEC_HDR_SIZE) {
        kv->wr = SEC_HDR_SIZE;
    }
    kv->mounted = true;
    return ARC_OK;
}

/* Latest record for key in the active sector: 1 found (live), 0 absent/deleted. */
static int lookup(const arc_kv_t *kv, const char *key, uint8_t *val, uint16_t *val_len)
{
    size_t klen = strlen(key);
    int result = 0;
    uint32_t off = SEC_HDR_SIZE;
    uint8_t k[ARC_KV_MAX_KEY];
    uint8_t v[ARC_KV_MAX_VALUE];
    rec_t r;

    for (;;) {
        int p = rec_next(kv, kv->active, &off, &r, k, v);
        if (p <= 0) {
            break;
        }
        if (r.key_len == klen && memcmp(k, key, klen) == 0) {
            if ((r.flags & FLAG_TOMB) != 0u) {
                result = 0;
            } else {
                result = 1;
                if (val != NULL) {
                    memcpy(val, v, r.val_len);
                }
                *val_len = r.val_len;
            }
        }
        off += r.size;
    }
    return result;
}

static arc_status_t append(arc_kv_t *kv, const char *key, const void *val, size_t len, bool tomb)
{
    size_t klen = strlen(key);
    uint8_t buf[REC_HDR_SIZE + ARC_KV_MAX_KEY + ARC_KV_MAX_VALUE + 4u];
    uint32_t total = align4((uint32_t)(REC_HDR_SIZE + klen + len));

    memset(buf, 0xFF, total);
    buf[0] = REC_MAGIC;
    buf[1] = (uint8_t)klen;
    buf[2] = tomb ? FLAG_TOMB : 0u;
    buf[4] = (uint8_t)(len & 0xFFu);
    buf[5] = (uint8_t)(len >> 8);
    memcpy(buf + REC_HDR_SIZE, key, klen);
    if (len > 0u) {
        memcpy(buf + REC_HDR_SIZE + klen, val, len);
    }
    uint32_t c = crc32_update(0u, buf, 8u);
    c = crc32_update(c, buf + REC_HDR_SIZE, (uint32_t)(klen + len));
    buf[8] = (uint8_t)c;
    buf[9] = (uint8_t)(c >> 8);
    buf[10] = (uint8_t)(c >> 16);
    buf[11] = (uint8_t)(c >> 24);

    if (kv->wr + total > kv->dev->sector_size) {
        return ARC_E_NOMEM;
    }
    arc_status_t rc = wr_(kv, kv->active, kv->wr, buf, total);
    if (rc == ARC_OK) {
        kv->wr += total;
    }
    return rc;
}

/* Copy the live records into the next sector, commit it, and make it active. */
static arc_status_t compact(arc_kv_t *kv)
{
    uint32_t target = (kv->active + 1u) % kv->dev->sector_count;
    arc_status_t rc = sector_format(kv, target, kv->seq + 1u, false);
    uint32_t off = SEC_HDR_SIZE;
    uint32_t out = SEC_HDR_SIZE;
    uint8_t k[ARC_KV_MAX_KEY];
    uint8_t v[ARC_KV_MAX_VALUE];
    rec_t r;

    while (rc == ARC_OK) {
        int p = rec_next(kv, kv->active, &off, &r, k, v);
        if (p <= 0) {
            break;
        }
        uint32_t next = off + r.size;
        bool live = (r.flags & FLAG_TOMB) == 0u;
        for (uint32_t scan = next; live;) {          /* superseded or deleted by a later record? */
            rec_t r2;
            uint8_t k2[ARC_KV_MAX_KEY];
            int p2 = rec_next(kv, kv->active, &scan, &r2, k2, NULL);
            if (p2 <= 0) {
                break;
            }
            if (r2.key_len == r.key_len && memcmp(k, k2, r.key_len) == 0) {
                live = false;
            }
            scan += r2.size;
        }
        if (live) {
            uint8_t buf[REC_HDR_SIZE + ARC_KV_MAX_KEY + ARC_KV_MAX_VALUE + 4u];
            rc = rd(kv, kv->active, off, buf, r.size);
            if (rc == ARC_OK) {
                rc = wr_(kv, target, out, buf, r.size);
                out += r.size;
            }
        }
        off = next;
    }
    if (rc == ARC_OK) {
        uint32_t zero = 0u;
        rc = wr_(kv, target, 12u, &zero, 4u);        /* commit: the new sector now supersedes the old one */
    }
    if (rc != ARC_OK) {
        return rc;
    }
    uint32_t old = kv->active;
    kv->active = target;
    kv->seq += 1u;
    kv->wr = out;
    (void)kv->dev->erase(kv->dev->ctx, old);         /* best effort: the old sector is now garbage */
    return ARC_OK;
}

static arc_status_t put(arc_kv_t *kv, const char *key, const void *val, size_t len, bool tomb)
{
    arc_status_t rc = append(kv, key, val, len, tomb);

    if (rc == ARC_E_NOMEM) {
        rc = compact(kv);
        if (rc == ARC_OK) {
            rc = append(kv, key, val, len, tomb);
        }
    }
    return rc;
}

arc_status_t arc_kv_set(arc_kv_t *kv, const char *key, const void *value, size_t len)
{
    if (kv == NULL || !kv->mounted || key == NULL || key[0] == '\0' || strlen(key) > ARC_KV_MAX_KEY ||
        len > ARC_KV_MAX_VALUE || (len > 0u && value == NULL)) {
        return ARC_E_INVAL;
    }
    return put(kv, key, value, len, false);
}

arc_status_t arc_kv_get(arc_kv_t *kv, const char *key, void *buf, size_t cap, size_t *out_len)
{
    uint8_t v[ARC_KV_MAX_VALUE];
    uint16_t n = 0u;

    if (kv == NULL || !kv->mounted || key == NULL || key[0] == '\0' || strlen(key) > ARC_KV_MAX_KEY) {
        return ARC_E_INVAL;
    }
    int found = lookup(kv, key, v, &n);
    if (found <= 0) {
        return ARC_E_INVAL;
    }
    if (buf != NULL && cap > 0u) {
        memcpy(buf, v, (n < cap) ? n : cap);
    }
    if (out_len != NULL) {
        *out_len = n;
    }
    return ARC_OK;
}

arc_status_t arc_kv_del(arc_kv_t *kv, const char *key)
{
    uint16_t n;

    if (kv == NULL || !kv->mounted || key == NULL || key[0] == '\0' || strlen(key) > ARC_KV_MAX_KEY) {
        return ARC_E_INVAL;
    }
    if (lookup(kv, key, NULL, &n) <= 0) {
        return ARC_OK;
    }
    return put(kv, key, NULL, 0u, true);
}
