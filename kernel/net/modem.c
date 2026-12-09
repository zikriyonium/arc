#include <arc/at.h>
#include <arc/lib/printf.h>
#include <arc/lib/string.h>

#define RESP_MAX 96u

arc_status_t arc_modem_init(arc_modem_t *m, const arc_at_io_t *io, const char *apn)
{
    if (m == NULL || io == NULL || io->write == NULL || io->read == NULL || io->sleep_ms == NULL ||
        apn == NULL || strlen(apn) >= sizeof(m->apn)) {
        return ARC_E_INVAL;
    }
    memset(m, 0, sizeof(*m));
    m->at.io = *io;
    memcpy(m->apn, apn, strlen(apn) + 1u);
    m->rssi_dbm = INT32_MIN;
    return ARC_OK;
}

arc_status_t arc_modem_wake(arc_modem_t *m)
{
    char r[RESP_MAX];
    arc_status_t rc = ARC_E_TIMEOUT;

    for (uint32_t i = 0u; i < 10u && rc != ARC_OK; i++) {          /* a cold modem needs a moment */
        rc = arc_at_cmd(&m->at, "AT", r, sizeof(r), 500u);
        if (rc != ARC_OK) {
            m->at.io.sleep_ms(m->at.io.ctx, 300u);
        }
    }
    if (rc != ARC_OK) {
        return rc;
    }
    (void)arc_at_cmd(&m->at, "ATE0", r, sizeof(r), 1000u);          /* no echo */
    (void)arc_at_cmd(&m->at, "AT+CMEE=1", r, sizeof(r), 1000u);     /* numeric error codes */
    if (arc_at_cmd(&m->at, "AT+GSN", r, sizeof(r), 2000u) == ARC_OK) {
        size_t n = 0u;
        while (r[n] >= '0' && r[n] <= '9' && n + 1u < sizeof(m->imei)) {
            m->imei[n] = r[n];
            n++;
        }
        m->imei[n] = '\0';
    }
    return ARC_OK;
}

arc_status_t arc_modem_sim_ready(arc_modem_t *m)
{
    char r[RESP_MAX];
    arc_status_t rc = arc_at_cmd(&m->at, "AT+CPIN?", r, sizeof(r), 5000u);

    if (rc != ARC_OK) {
        return rc;                                  /* "+CME ERROR: 10" = no SIM */
    }
    return (strstr_(r, "+CPIN: READY") != NULL) ? ARC_OK : ARC_E_BUSY;     /* PIN/PUK required */
}

arc_status_t arc_modem_signal(arc_modem_t *m)
{
    char r[RESP_MAX];
    arc_status_t rc = arc_at_cmd(&m->at, "AT+CSQ", r, sizeof(r), 2000u);

    if (rc != ARC_OK) {
        return rc;
    }
    return arc_at_parse_csq(r, &m->rssi_dbm) ? ARC_OK : ARC_E_IO;
}

static bool reg_ok(int32_t stat)
{
    return stat == 1 || stat == 5;                  /* home network or roaming */
}

arc_status_t arc_modem_wait_registered(arc_modem_t *m, uint32_t timeout_s)
{
    char r[RESP_MAX];

    for (uint32_t t = 0u; t <= timeout_s; t++) {
        static const char *const k_queries[] = { "AT+CREG?", "AT+CEREG?" };     /* 2G/3G, then LTE */

        for (size_t q = 0u; q < sizeof(k_queries) / sizeof(k_queries[0]); q++) {
            int32_t stat = -1;
            if (arc_at_cmd(&m->at, k_queries[q], r, sizeof(r), 2000u) != ARC_OK || !arc_at_parse_reg_status(r, &stat)) {
                continue;
            }
            if (reg_ok(stat)) {
                m->registered = true;
                return ARC_OK;
            }
            if (stat == 3) {
                return ARC_E_IO;                    /* registration denied */
            }
        }
        m->at.io.sleep_ms(m->at.io.ctx, 1000u);
    }
    return ARC_E_TIMEOUT;
}

arc_status_t arc_modem_attach(arc_modem_t *m)
{
    char cmd[80];
    char r[RESP_MAX];

    (void)arc_snprintf(cmd, sizeof(cmd), "AT+CGDCONT=1,\"IP\",\"%s\"", m->apn);
    arc_status_t rc = arc_at_cmd(&m->at, cmd, r, sizeof(r), 2000u);
    if (rc == ARC_OK) {
        rc = arc_at_cmd(&m->at, "AT+CGATT=1", r, sizeof(r), 30000u);
    }
    m->attached = (rc == ARC_OK);
    return rc;
}

arc_status_t arc_modem_connect(arc_modem_t *m, uint32_t register_timeout_s)
{
    arc_status_t rc = arc_modem_wake(m);

    if (rc == ARC_OK) {
        rc = arc_modem_sim_ready(m);
    }
    if (rc == ARC_OK) {
        rc = arc_modem_wait_registered(m, register_timeout_s);
    }
    if (rc == ARC_OK) {
        (void)arc_modem_signal(m);
        rc = arc_modem_attach(m);
    }
    return rc;
}
