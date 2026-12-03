#include <arc/cfg.h>
#include <arc/lib/string.h>
static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}
static bool copy_token(char *dst, size_t cap, const char *src, size_t len) {
    if (len == 0u || len >= cap) {
        return false;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
    return true;
}
static bool known_directive(const char *d)
{
    return strcmp(d, "bus") == 0 || strcmp(d, "sensor") == 0;
}
static bool has_equals(const char *s, size_t n)
{
    for (size_t i = 0u; i < n; i++) {
        if (s[i] == '=') {
            return true;
        }
    }
    return false;
}
/* Parse one line (comments already removed). Returns false and sets *msg on error. */
static bool parse_line(const char *s, size_t len, arc_cfg_entry_t *e, bool *empty, const char **msg)
{
    size_t i = 0u;
    uint32_t tok = 0u;
    memset(e, 0, sizeof(*e));
    while (i < len) {
        while (i < len && is_space(s[i])) {
            i++;
        }
        if (i >= len) {
            break;
        }
        size_t start = i;
        while (i < len && !is_space(s[i])) {
            i++;
        }
        size_t n = i - start;
        if (tok == 0u) {
            if (!copy_token(e->directive, sizeof(e->directive), s + start, n) ||
                !known_directive(e->directive)) {
                *msg = "unknown directive (expected 'bus' or 'sensor')";
                return false;
            }
        } else if (tok == 1u) {
            if (has_equals(s + start, n) || !copy_token(e->name, sizeof(e->name), s + start, n)) {
                *msg = "missing or invalid name";
                return false;
            }
        } else {
            const char *tokp = s + start;
            size_t eq = n;
            for (size_t k = 0u; k < n; k++) {
                if (tokp[k] == '=') {
                    eq = k;
                    break;
                }
            }
            if (eq == n || eq == 0u || eq + 1u == n) {
                *msg = "expected key=value";
                return false;
            }
            if (e->nkv >= ARC_CFG_MAX_KV) {
                *msg = "too many key=value pairs";
                return false;
            }
            arc_cfg_kv_t *kv = &e->kv[e->nkv];
            if (!copy_token(kv->key, sizeof(kv->key), tokp, eq) ||
                !copy_token(kv->val, sizeof(kv->val), tokp + eq + 1u, n - eq - 1u)) {
                *msg = "key or value too long";
                return false;
            }
            for (uint8_t d = 0u; d < e->nkv; d++) {
                if (strcmp(e->kv[d].key, kv->key) == 0) {
                    *msg = "duplicate key";
                    return false;
                }
            }
            e->nkv++;
        }
        tok++;
    }
    *empty = (tok == 0u);
    if (tok == 1u) {
        *msg = "missing name";
        return false;
    }
    return true;
}
arc_status_t arc_cfg_parse(const char *text, arc_cfg_t *out, arc_cfg_error_t *err)
{
    uint32_t line_no = 0u;
    const char *p = text;
    if (text == NULL || out == NULL) {
        return ARC_E_INVAL;
    }
    out->n = 0u;
    while (*p != '\0') {
        const char *eol = p;
        size_t len = 0u;
        bool comment = false;
        while (*eol != '\0' && *eol != '\n') {
            if (*eol == '#') {
                comment = true;
            }
            if (!comment) {
                len++;
            }
            eol++;
        }
        line_no++;
        arc_cfg_entry_t entry;
        const char *msg = NULL;
        bool empty = false;
        if (!parse_line(p, len, &entry, &empty, &msg)) {
            if (err != NULL) {
                err->line = line_no;
                err->msg = msg;
            }
            return ARC_E_INVAL;
        }
        if (!empty) {
            if (out->n >= ARC_CFG_MAX_ENTRIES) {
                if (err != NULL) {
                    err->line = line_no;
                    err->msg = "too many entries";
                }
                return ARC_E_INVAL;
            }
            for (uint8_t i = 0u; i < out->n; i++) {
                if (strcmp(out->e[i].directive, entry.directive) == 0 &&
                    strcmp(out->e[i].name, entry.name) == 0) {
                    if (err != NULL) {
                        err->line = line_no;
                        err->msg = "duplicate name";
                    }
                    return ARC_E_INVAL;
                }
            }
            out->e[out->n++] = entry;
        }
        p = (*eol == '\n') ? eol + 1 : eol;
    }
    return ARC_OK;
}
const char *arc_cfg_get(const arc_cfg_entry_t *e, const char *key)
{
    for (uint8_t i = 0u; i < e->nkv; i++) {
        if (strcmp(e->kv[i].key, key) == 0) {
            return e->kv[i].val;
        }
    }
    return NULL;
}
bool arc_cfg_get_u32(const arc_cfg_entry_t *e, const char *key, uint32_t *out, uint32_t dflt)
{
    const char *v = arc_cfg_get(e, key);
    uint64_t acc = 0u;
    uint32_t base = 10u;
    if (v == NULL) {
        *out = dflt;
        return true;
    }
    if (v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) {
        base = 16u;
        v += 2;
    }
    if (*v == '\0') {
        return false;
    }
    for (; *v != '\0'; v++) {
        uint32_t d;
        if (*v >= '0' && *v <= '9') {
            d = (uint32_t)(*v - '0');
        } else if (base == 16u && *v >= 'a' && *v <= 'f') {
            d = (uint32_t)(*v - 'a') + 10u;
        } else if (base == 16u && *v >= 'A' && *v <= 'F') {
            d = (uint32_t)(*v - 'A') + 10u;
        } else {
            return false;
        }
        acc = acc * base + d;
        if (acc > 0xFFFFFFFFu) {
            return false;
        }
    }
    *out = (uint32_t)acc;
    return true;
}
