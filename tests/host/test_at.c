/* Host test of the AT engine and modem bring-up against a scripted fake modem. */
#include <arc/at.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s (line %d)\n", m, __LINE__); g_failures++; } } while (0)

typedef struct {
    char rx[512];             /* bytes the modem will "send" */
    size_t rx_pos, rx_len;
    bool echo;
    bool silent;              /* never answers */
    bool no_sim;
    int creg_polls_before_ok;
    bool deny_reg;
    bool flaky_start;         /* ignore the first 3 AT commands (cold modem) */
    int ignored;
    char last[96];
    uint32_t slept;
} fake_t;

static void say(fake_t *f, const char *s)
{
    size_t n = strlen(s);
    memcpy(f->rx + f->rx_len, s, n);
    f->rx_len += n;
}

static arc_status_t f_write(void *c, const uint8_t *d, size_t n)
{
    fake_t *f = c;
    char cmd[96];
    size_t k = 0;

    for (size_t i = 0; i < n && k < sizeof(cmd) - 1; i++) {
        if (d[i] != '\r') { cmd[k++] = (char)d[i]; }
    }
    cmd[k] = '\0';
    strcpy(f->last, cmd);
    if (f->silent) { return ARC_OK; }
    if (f->flaky_start && f->ignored < 3 && strcmp(cmd, "AT") == 0) { f->ignored++; return ARC_OK; }
    if (f->echo) { say(f, cmd); say(f, "\r\n"); }
    say(f, "\r\n");
    if (strcmp(cmd, "AT") == 0 || strcmp(cmd, "ATE0") == 0 || strcmp(cmd, "AT+CMEE=1") == 0) {
        if (strcmp(cmd, "ATE0") == 0) { f->echo = false; }
        say(f, "OK\r\n");
    } else if (strcmp(cmd, "AT+GSN") == 0) {
        say(f, "867530900123456\r\n\r\nOK\r\n");
    } else if (strcmp(cmd, "AT+CPIN?") == 0) {
        say(f, f->no_sim ? "+CME ERROR: 10\r\n" : "+CPIN: READY\r\n\r\nOK\r\n");
    } else if (strcmp(cmd, "AT+CSQ") == 0) {
        say(f, "+CSQ: 18,99\r\n\r\nOK\r\n");
    } else if (strcmp(cmd, "AT+CREG?") == 0) {
        if (f->deny_reg) { say(f, "+CREG: 0,3\r\n\r\nOK\r\n"); }
        else if (f->creg_polls_before_ok-- > 0) { say(f, "+CREG: 0,2\r\n\r\nOK\r\n"); }
        else { say(f, "+CREG: 0,1\r\n\r\nOK\r\n"); }
    } else if (strcmp(cmd, "AT+CEREG?") == 0) {
        say(f, "+CEREG: 0,2\r\n\r\nOK\r\n");
    } else if (strncmp(cmd, "AT+CGDCONT=", 11) == 0 || strcmp(cmd, "AT+CGATT=1") == 0) {
        say(f, "OK\r\n");
    } else {
        say(f, "ERROR\r\n");
    }
    return ARC_OK;
}

static int32_t f_read(void *c, uint8_t *dst, size_t cap, uint32_t timeout_ms)
{
    fake_t *f = c;
    (void)timeout_ms;
    size_t n = f->rx_len - f->rx_pos;
    if (n > cap) { n = cap; }
    memcpy(dst, f->rx + f->rx_pos, n);
    f->rx_pos += n;
    if (f->rx_pos == f->rx_len) { f->rx_pos = f->rx_len = 0; }
    return (int32_t)n;
}

static void f_sleep(void *c, uint32_t ms) { ((fake_t *)c)->slept += ms; }

static void setup(fake_t *f, arc_modem_t *m, const char *apn)
{
    memset(f, 0, sizeof(*f));
    f->echo = true;
    arc_at_io_t io = { f_write, f_read, f_sleep, f };
    CHECK(arc_modem_init(m, &io, apn) == ARC_OK, "modem init");
}

int main(void)
{
    fake_t f;
    arc_modem_t m;
    char r[96];
    int32_t v = 0;

    CHECK(arc_at_parse_csq("+CSQ: 18,99", &v) && v == -77, "CSQ 18 -> -77 dBm");
    CHECK(!arc_at_parse_csq("+CSQ: 99,99", &v), "CSQ 99 means unknown");
    CHECK(arc_at_parse_reg_status("+CREG: 0,1", &v) && v == 1, "CREG status");
    CHECK(arc_at_parse_reg_status("+CEREG: 2,5", &v) && v == 5, "CEREG roaming");
    CHECK(arc_at_parse_reg_status("+CREG: 1", &v) && v == 1, "URC form");
    CHECK(!arc_at_parse_reg_status("garbage", &v), "garbage rejected");

    setup(&f, &m, "airtelgprs.com");
    CHECK(arc_at_cmd(&m.at, "AT+CSQ", r, sizeof(r), 1000) == ARC_OK && strstr(r, "+CSQ: 18,99") != NULL && strstr(r, "AT+CSQ") == NULL, "info line kept, echo dropped");
    CHECK(arc_at_cmd(&m.at, "AT+BOGUS", r, sizeof(r), 1000) == ARC_E_IO && strcmp(r, "ERROR") == 0, "ERROR result");
    f.silent = true;
    CHECK(arc_at_cmd(&m.at, "AT", r, sizeof(r), 200) == ARC_E_TIMEOUT, "silent modem times out");

    setup(&f, &m, "airtelgprs.com");
    f.creg_polls_before_ok = 2;
    CHECK(arc_modem_connect(&m, 10) == ARC_OK, "full bring-up succeeds");
    CHECK(m.registered && m.attached && m.rssi_dbm == -77 && strcmp(m.imei, "867530900123456") == 0, "state filled in");
    CHECK(f.slept >= 2000, "waited between registration polls");

    setup(&f, &m, "x");
    f.flaky_start = true;
    CHECK(arc_modem_wake(&m) == ARC_OK && f.ignored == 3, "cold modem: retries until it answers");

    setup(&f, &m, "x");
    f.no_sim = true;
    CHECK(arc_modem_connect(&m, 5) == ARC_E_IO, "missing SIM stops the sequence");

    setup(&f, &m, "x");
    f.deny_reg = true;
    CHECK(arc_modem_connect(&m, 5) == ARC_E_IO && !m.attached, "registration denied is reported");

    setup(&f, &m, "x");
    f.creg_polls_before_ok = 1000;
    CHECK(arc_modem_connect(&m, 3) == ARC_E_TIMEOUT, "no network within the time limit");

    setup(&f, &m, "x");
    f.silent = true;
    CHECK(arc_modem_connect(&m, 3) == ARC_E_TIMEOUT, "dead modem: wake times out");

    arc_at_io_t bad = { NULL, NULL, NULL, NULL };
    CHECK(arc_modem_init(&m, &bad, "x") == ARC_E_INVAL, "incomplete transport refused");
    CHECK(arc_modem_init(&m, &(arc_at_io_t){ f_write, f_read, f_sleep, &f }, "an-apn-name-that-is-way-too-long-for-the-buffer") == ARC_E_INVAL, "oversized APN refused");

    printf(g_failures == 0 ? "at host tests: ALL PASS\n" : "at host tests: %d FAILURE(S)\n", g_failures);
    return g_failures != 0;
}
