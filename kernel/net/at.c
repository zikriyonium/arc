#include <arc/at.h>
#include <arc/lib/printf.h>
#include <arc/lib/string.h>

#define LINE_MAX_LEN 120u
#define READ_CHUNK_MS 20u

static bool starts_with(const char *s, const char *p)
{
    return strncmp(s, p, strlen(p)) == 0;
}

arc_status_t arc_at_cmd(arc_at_t *at, const char *cmd, char *resp, size_t cap, uint32_t timeout_ms)
{
    char line[LINE_MAX_LEN];
    size_t ll = 0u;
    size_t used = 0u;
    uint8_t buf[32];
    uint32_t waited = 0u;
    char tx[LINE_MAX_LEN + 2u];

    if (at == NULL || cmd == NULL || strlen(cmd) > LINE_MAX_LEN) {
        return ARC_E_INVAL;
    }
    if (resp != NULL && cap > 0u) {
        resp[0] = '\0';
    }
    while (at->io.read(at->io.ctx, buf, sizeof(buf), 0u) > 0) {
        /* drop stale bytes (unsolicited result codes from earlier) */
    }
    size_t n = (size_t)arc_snprintf(tx, sizeof(tx), "%s\r", cmd);
    arc_status_t rc = at->io.write(at->io.ctx, (const uint8_t *)tx, n);
    if (rc != ARC_OK) {
        return rc;
    }

    while (waited < timeout_ms) {
        int32_t got = at->io.read(at->io.ctx, buf, sizeof(buf), READ_CHUNK_MS);
        if (got < 0) {
            return ARC_E_IO;
        }
        if (got == 0) {
            waited += READ_CHUNK_MS;
            continue;
        }
        for (int32_t i = 0; i < got; i++) {
            char c = (char)buf[i];
            if (c != '\n') {
                if (c != '\r' && ll + 1u < sizeof(line)) {
                    line[ll++] = c;
                }
                continue;
            }
            line[ll] = '\0';
            ll = 0u;
            if (line[0] == '\0' || strcmp(line, cmd) == 0) {
                continue;                                    /* blank line or echo */
            }
            if (strcmp(line, "OK") == 0) {
                return ARC_OK;
            }
            bool is_err = strcmp(line, "ERROR") == 0 || starts_with(line, "+CME ERROR") ||
                          starts_with(line, "+CMS ERROR");
            if (resp != NULL && cap > 0u && used + strlen(line) + 2u < cap) {
                used += (size_t)arc_snprintf(resp + used, cap - used, "%s%s", (used > 0u) ? "\n" : "", line);
            }
            if (is_err) {
                return ARC_E_IO;
            }
        }
    }
    return ARC_E_TIMEOUT;
}

/* "+CSQ: 18,99" -> -113 + 2*18 dBm; 99 = unknown. */
bool arc_at_parse_csq(const char *resp, int32_t *rssi_dbm)
{
    const char *p = strstr_(resp, "+CSQ:");
    int32_t v = 0;
    bool any = false;

    if (p == NULL) {
        return false;
    }
    for (p += 5; *p == ' '; p++) {
    }
    for (; *p >= '0' && *p <= '9'; p++) {
        v = v * 10 + (*p - '0');
        any = true;
    }
    if (!any || v == 99 || v > 31) {
        return false;
    }
    *rssi_dbm = -113 + 2 * v;
    return true;
}

/* "+CREG: 0,1" or "+CEREG: 2,5" (or just "+CREG: 1" for URCs): returns the stat field. */
bool arc_at_parse_reg_status(const char *resp, int32_t *stat)
{
    const char *p = strstr_(resp, "REG:");
    int32_t first = -1;
    int32_t second = -1;

    if (p == NULL) {
        return false;
    }
    for (p += 4; *p == ' '; p++) {
    }
    for (int field = 0; field < 2 && *p != '\0' && *p != '\n'; field++) {
        int32_t v = 0;
        bool any = false;
        for (; *p >= '0' && *p <= '9'; p++) {
            v = v * 10 + (*p - '0');
            any = true;
        }
        if (!any) {
            return false;
        }
        if (field == 0) {
            first = v;
        } else {
            second = v;
        }
        if (*p == ',') {
            p++;
        } else {
            break;
        }
    }
    *stat = (second >= 0) ? second : first;
    return *stat >= 0;
}
