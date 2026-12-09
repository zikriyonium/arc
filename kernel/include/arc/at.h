#ifndef ARC_AT_H
#define ARC_AT_H

#include <arc/types.h>

/* Byte transport to the modem (a UART in production, a scripted fake in tests). */
typedef struct {
    arc_status_t (*write)(void *ctx, const uint8_t *data, size_t n);
    /* Read up to cap bytes, waiting at most timeout_ms. Returns bytes read (0 on timeout) or < 0 on error. */
    int32_t (*read)(void *ctx, uint8_t *dst, size_t cap, uint32_t timeout_ms);
    void (*sleep_ms)(void *ctx, uint32_t ms);
    void *ctx;
} arc_at_io_t;

typedef struct {
    arc_at_io_t io;
} arc_at_t;

/*
 * Send one AT command and collect the reply. Echo of the command is dropped; informational lines
 * go to resp separated by '\n'. Returns ARC_OK on "OK", ARC_E_IO on "ERROR"/"+CME ERROR"/"+CMS ERROR"
 * (the error line is left in resp) and ARC_E_TIMEOUT when no final result arrives in time.
 */
arc_status_t arc_at_cmd(arc_at_t *at, const char *cmd, char *resp, size_t cap, uint32_t timeout_ms);

/* ---- cellular modem (SIMCom / Quectel / u-blox style 3GPP AT set) ---- */
typedef struct {
    arc_at_t at;
    char apn[32];
    char imei[20];
    int32_t rssi_dbm;           /* valid after arc_modem_signal(); INT32_MIN if unknown */
    bool registered;
    bool attached;
} arc_modem_t;

arc_status_t arc_modem_init(arc_modem_t *m, const arc_at_io_t *io, const char *apn);
/* Wake the modem: AT until it answers, ATE0, verbose errors, read the IMEI. */
arc_status_t arc_modem_wake(arc_modem_t *m);
arc_status_t arc_modem_sim_ready(arc_modem_t *m);                 /* AT+CPIN? */
arc_status_t arc_modem_signal(arc_modem_t *m);                    /* AT+CSQ -> m->rssi_dbm */
arc_status_t arc_modem_wait_registered(arc_modem_t *m, uint32_t timeout_s);   /* AT+CREG?/CEREG? */
arc_status_t arc_modem_attach(arc_modem_t *m);                    /* APN + packet service attach */
/* wake + sim + register + attach. Returns the first failing step's status. */
arc_status_t arc_modem_connect(arc_modem_t *m, uint32_t register_timeout_s);

/* Parsers (exposed for tests). */
bool arc_at_parse_csq(const char *resp, int32_t *rssi_dbm);
bool arc_at_parse_reg_status(const char *resp, int32_t *stat);

#endif /* ARC_AT_H */
