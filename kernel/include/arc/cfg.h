#ifndef ARC_CFG_H
#define ARC_CFG_H
#include <arc/types.h>
/*
 * Tiny line-based configuration language (no code needed to add a sensor):
 *
 *   # comment
 *   bus    i2c0  type=i2c-soft sda=21 scl=22 freq=100000 autodetect=1
 *   sensor soil  type=gpio pin=27 active=low pull=up channel=wet period=2000
 *
 * Each line is: directive, name, then key=value pairs. Values may be decimal or 0x-hex.
 */
#define ARC_CFG_MAX_ENTRIES 16u
#define ARC_CFG_MAX_KV      8u
#define ARC_CFG_KEY_LEN     16u
#define ARC_CFG_VAL_LEN     32u
#define ARC_CFG_NAME_LEN    20u
typedef struct {
    char key[ARC_CFG_KEY_LEN];
    char val[ARC_CFG_VAL_LEN];
} arc_cfg_kv_t;
typedef struct {
    char directive[10];                 /* "bus" or "sensor" */
    char name[ARC_CFG_NAME_LEN];
    arc_cfg_kv_t kv[ARC_CFG_MAX_KV];
    uint8_t nkv;
} arc_cfg_entry_t;
typedef struct {
    arc_cfg_entry_t e[ARC_CFG_MAX_ENTRIES];
    uint8_t n;
} arc_cfg_t;
typedef struct {
    uint32_t line;                      /* 1-based line of the first error */
    const char *msg;
} arc_cfg_error_t;
/* ARC_OK, or ARC_E_INVAL with *err describing the first problem. */
arc_status_t arc_cfg_parse(const char *text, arc_cfg_t *out, arc_cfg_error_t *err);
const char *arc_cfg_get(const arc_cfg_entry_t *e, const char *key);        /* NULL if absent */
/* Parses decimal or 0x-hex. Returns false (and leaves *out) if present but malformed. */
bool arc_cfg_get_u32(const arc_cfg_entry_t *e, const char *key, uint32_t *out, uint32_t dflt);
#endif /* ARC_CFG_H */
