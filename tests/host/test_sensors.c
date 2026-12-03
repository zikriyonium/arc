/*
 * Host tests for the configuration parser, the software I2C master (against an electrical-level
 * slave model with START/STOP/ACK/clock detection), the BMx280 driver (datasheet golden vector)
 * and the digital GPIO sensor. Built with AddressSanitizer and UBSan.
 */
#include <arc/cfg.h>
#include <arc/gpio.h>
#include <arc/heap.h>
#include <arc/i2c.h>
#include <arc/klog.h>
#include <arc/sensor.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../kernel/sensors/bmx280.h"
static int g_failures;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL %s (line %d)\n", msg, __LINE__); g_failures++; } } while (0)
/* ---- stubs the kernel normally provides ---- */
void arc_panic(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    abort();
}
void arc_klog(arc_log_level_t level, const char *tag, const char *fmt, ...) {
(void)level; (void)tag; (void)fmt; }
void arc_task_sleep_ms(uint32_t ms) { (void)ms; }
void arc_delay_us(uint32_t us) { (void)us; }
uint32_t arc_tick_count32(void) { return 0u; }
/* ---- electrical-level I2C slave and fake GPIO ---- */
enum { S_IDLE, S_ADDR, S_ADDR_ACK, S_RX, S_RX_ACK, S_TX, S_TX_ACK_WAIT };
typedef struct {
    uint8_t addr7;
    uint8_t regs[256];
    uint8_t (*rd)(uint8_t reg);
    void (*wr)(uint8_t reg, uint8_t val);
    uint32_t stuck_clocks;
    bool stuck_active;
    int st;
    uint8_t shift, ptr, tx;
    int bits;
    bool rw, have_ptr, master_ack, sda_low, prev_scl, prev_sda;
} slave_t;
static slave_t g_s;
static bool g_m_sda_low, g_m_scl_low;
static bool g_stretch;                       /* when set, the slave holds SCL low for a few master polls */
static uint32_t g_stretch_reads;
#define PIN_SDA 21u
#define PIN_SCL 22u
static bool g_pin_level[40];
static uint32_t g_flaky_reads;
static uint32_t g_gpio_mode[40];
static bool line_sda(void) { return !(g_m_sda_low || g_s.sda_low); }
static bool line_scl(void) { return !g_m_scl_low; }
static uint8_t s_read(void)
{
    uint8_t v = g_s.rd != NULL ? g_s.rd(g_s.ptr) : g_s.regs[g_s.ptr];
    g_s.ptr++;
    return v;
}
static void drive_next_bit(void)
{
    g_s.sda_low = ((g_s.tx >> (7 - g_s.bits)) & 1u) == 0u;
    g_s.bits++;
}
static void slave_update(void)
{
    bool scl = line_scl();
    bool sda = line_sda();
    if (scl && g_s.prev_scl && sda != g_s.prev_sda) {
        if (!sda) {                          /* START */
            if (g_s.st == S_IDLE) {
                g_s.have_ptr = false;
            }
            g_s.st = S_ADDR;
            g_s.shift = 0u;
            g_s.bits = 0;
        } else {                             /* STOP */
            g_s.st = S_IDLE;
            g_s.have_ptr = false;
            g_s.sda_low = false;
        }
    } else if (scl && !g_s.prev_scl) {       /* rising edge: sample */
        if (g_s.stuck_active && g_s.stuck_clocks > 0u) {
            g_s.stuck_clocks--;
        }
        if ((g_s.st == S_ADDR || g_s.st == S_RX) && g_s.bits < 8) {
            g_s.shift = (uint8_t)((g_s.shift << 1) | (sda ? 1u : 0u));
            g_s.bits++;
        } else if (g_s.st == S_TX_ACK_WAIT) {
            g_s.master_ack = !sda;
        }
    } else if (!scl && g_s.prev_scl) {       /* falling edge: drive */
        if (g_s.stuck_active && g_s.stuck_clocks == 0u) {
            g_s.stuck_active = false;
            g_s.sda_low = false;
        }
        switch (g_s.st) {
        case S_ADDR:
            if (g_s.bits == 8) {
                if ((g_s.shift >> 1) == g_s.addr7) {
                    g_s.rw = (g_s.shift & 1u) != 0u;
                    g_s.st = S_ADDR_ACK;
                    g_s.sda_low = true;
                } else {
                    g_s.st = S_IDLE;
                }
            }
            break;
        case S_ADDR_ACK:
            g_s.sda_low = false;
            g_s.bits = 0;
            if (g_s.rw) {
                g_s.st = S_TX;
                g_s.tx = s_read();
                drive_next_bit();
            } else {
                g_s.st = S_RX;
                g_s.shift = 0u;
            }
            break;
        case S_RX:
            if (g_s.bits == 8) {
                if (!g_s.have_ptr) {
                    g_s.ptr = g_s.shift;
                    g_s.have_ptr = true;
                } else {
                    if (g_s.wr != NULL) {
                        g_s.wr(g_s.ptr, g_s.shift);
                    }
                    g_s.regs[g_s.ptr] = g_s.shift;
                    g_s.ptr++;
                }
                g_s.st = S_RX_ACK;
                g_s.sda_low = true;
            }
            break;
        case S_RX_ACK:
            g_s.sda_low = false;
            g_s.st = S_RX;
            g_s.bits = 0;
            g_s.shift = 0u;
            break;
        case S_TX:
            if (g_s.bits < 8) {
                drive_next_bit();
            } else {
                g_s.sda_low = false;
                g_s.st = S_TX_ACK_WAIT;
            }
            break;
        case S_TX_ACK_WAIT:
            if (g_s.master_ack) {
                g_s.tx = s_read();
                g_s.bits = 0;
                g_s.st = S_TX;
                drive_next_bit();
            } else {
                g_s.st = S_IDLE;
            }
            break;
        default:
            break;
        }
    }
    g_s.prev_scl = line_scl();
    g_s.prev_sda = line_sda();
}
arc_status_t arc_gpio_config(uint32_t pin, arc_gpio_mode_t mode, arc_gpio_pull_t pull)
{
    (void)pull;
    if (pin >= 40u) {
        return ARC_E_INVAL;
    }
    g_gpio_mode[pin] = (uint32_t)mode;
    return ARC_OK;
}
void arc_gpio_write(uint32_t pin, bool level)
{
    if (pin == PIN_SDA) {
        g_m_sda_low = !level;
        slave_update();
    } else if (pin == PIN_SCL) {
        g_m_scl_low = !level;
        slave_update();
    } else if (pin < 40u) {
        g_pin_level[pin] = level;
    }
}
bool arc_gpio_read(uint32_t pin)
{
    if (pin == PIN_SDA) {
        return line_sda();
    }
    if (pin == PIN_SCL) {
        if (g_stretch && g_stretch_reads > 0u) {
            g_stretch_reads--;               /* the slave holds SCL low: the master reads it low for a few polls */
            return false;
        }
        return line_scl();
    }
    if (g_flaky_reads > 0u) {
        g_flaky_reads--;
        return (g_flaky_reads & 1u) != 0u;   /* alternating garbage */
    }
    return pin < 40u ? g_pin_level[pin] : false;
}
arc_i2c_bus_t *g_bus_for_find;
arc_i2c_bus_t *arc_bus_find(const char *name) { (void)name; return g_bus_for_find; }
static void slave_reset(uint8_t addr)
{
    memset(&g_s, 0, sizeof(g_s));
    g_s.addr7 = addr;
    g_m_sda_low = false;
    g_m_scl_low = false;
    g_stretch = false;
    g_s.prev_scl = true;
    g_s.prev_sda = true;
}
/* ---- config parser ---- */
static void test_config(void)
{
    static arc_cfg_t cfg;
    arc_cfg_error_t err;
    uint32_t v = 0u;
    const char *good =
        "# comment line\n"
        "bus i2c0 type=i2c-soft sda=21 scl=22 freq=100000 autodetect=1   # trailing comment\n"
        "\n"
        "sensor soil type=gpio pin=27 active=low channel=wet\r\n"
        "sensor bme  type=bmx280 bus=i2c0 addr=0x76";
    CHECK(arc_cfg_parse(good, &cfg, &err) == ARC_OK, "valid config parses");
    CHECK(cfg.n == 3u, "three entries");
    CHECK(strcmp(cfg.e[0].directive, "bus") == 0 && strcmp(cfg.e[0].name, "i2c0") == 0, "bus entry");
    CHECK(strcmp(arc_cfg_get(&cfg.e[1], "channel"), "wet") == 0, "string value");
    CHECK(arc_cfg_get_u32(&cfg.e[2], "addr", &v, 0u) && v == 0x76u, "hex value");
    CHECK(arc_cfg_get_u32(&cfg.e[0], "sda", &v, 0u) && v == 21u, "decimal value");
    CHECK(arc_cfg_get_u32(&cfg.e[0], "nokey", &v, 77u) && v == 77u, "default for absent key");
    CHECK(arc_cfg_get(&cfg.e[0], "nokey") == NULL, "absent key is NULL");
    static const struct { const char *text; uint32_t line; } bad[] = {
        { "sensor", 1u },                               /* missing name */
        { "gadget x type=y", 1u },                      /* unknown directive */
        { "bus a type=sim\nbus a type=sim", 2u },       /* duplicate name */
        { "sensor s pin", 1u },                         /* not key=value */
        { "sensor s k=1 k=2", 1u },                     /* duplicate key */
        { "sensor s =5", 1u },                          /* empty key */
        { "sensor s k=", 1u },                          /* empty value */
        { "# ok\nsensor s k1=1 k2=2 k3=3 k4=4 k5=5 k6=6 k7=7 k8=8 k9=9", 2u },
/* too many pairs */
        { "sensor averyveryveryverylongsensorname type=x", 1u },
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); i++) {
        err.line = 0u;
        CHECK(arc_cfg_parse(bad[i].text, &cfg, &err) == ARC_E_INVAL && err.line == bad[i].line,
              "invalid config is rejected with the right line");
    }
    CHECK(arc_cfg_parse("", &cfg, &err) == ARC_OK && cfg.n == 0u, "empty config is fine");
    char many[2048] = "";
    for (int i = 0; i < 20; i++) {
        char l[40];
        snprintf(l, sizeof(l), "sensor s%d type=gpio pin=1\n", i);
        strcat(many, l);
    }
    CHECK(arc_cfg_parse(many, &cfg, &err) == ARC_E_INVAL, "more than the maximum number of entries is refused");
    arc_cfg_entry_t e;
    memset(&e, 0, sizeof(e));
    strcpy(e.kv[0].key, "a"); strcpy(e.kv[0].val, "12x");
    strcpy(e.kv[1].key, "b"); strcpy(e.kv[1].val, "0x");
    strcpy(e.kv[2].key, "c"); strcpy(e.kv[2].val, "99999999999");
    e.nkv = 3u;
    v = 5u;
    CHECK(!arc_cfg_get_u32(&e, "a", &v, 0u) && !arc_cfg_get_u32(&e, "b", &v, 0u) &&
          !arc_cfg_get_u32(&e, "c", &v, 0u) && v == 5u, "malformed numbers are rejected");
}
/* ---- software I2C against the slave model ---- */
static uint8_t g_hook_writes[8];
static uint32_t g_hook_n;
static void hook_wr(uint8_t reg, uint8_t val) { if (g_hook_n < 8u) {
g_hook_writes[g_hook_n++] = (uint8_t)(reg ^ val); } }
static void test_i2c(void)
{
    arc_i2c_soft_t b;
    uint8_t found[8];
    uint8_t out[4];
    slave_reset(0x50u);
    for (int i = 0; i < 256; i++) {
        g_s.regs[i] = (uint8_t)(i * 3 + 1);
    }
    CHECK(arc_i2c_soft_init(&b, "i2c0", PIN_SDA, PIN_SCL, 100000u) == ARC_OK, "soft i2c init");
    CHECK(arc_i2c_soft_init(&b, "bad", 5u, 5u, 100000u) == ARC_E_INVAL, "same pin for sda/scl refused");
    CHECK(arc_i2c_soft_init(&b, "i2c0", PIN_SDA, PIN_SCL, 100000u) == ARC_OK, "re-init");
    CHECK(arc_i2c_scan(&b.bus, found, 8u) == 1u && found[0] == 0x50u, "scan finds exactly the slave at 0x50");
    CHECK(arc_i2c_read_regs(&b.bus, 0x50u, 0x10u, out, 4u) == ARC_OK, "register read");
    CHECK(out[0] == (uint8_t)(0x10 * 3 + 1) && out[3] == (uint8_t)(0x13 * 3 + 1), "read-back with auto-increment");
    g_s.wr = hook_wr;
    g_hook_n = 0u;
    CHECK(arc_i2c_write_reg(&b.bus, 0x50u, 0x20u, 0xA5u) == ARC_OK && g_s.regs[0x20] == 0xA5u, "register write");
    uint8_t two[3] = { 0x30u, 0x11u, 0x22u };
    CHECK(arc_i2c_transfer(&b.bus, 0x50u, two, 3u, NULL, 0u) == ARC_OK && g_s.regs[0x30] == 0x11u &&
          g_s.regs[0x31] == 0x22u, "multi-byte write goes to consecutive registers");
    CHECK(g_hook_n == 3u, "slave saw each data byte once");
    CHECK(arc_i2c_read_regs(&b.bus, 0x51u, 0x00u, out, 1u) == ARC_E_IO, "wrong address is NACKed");
    CHECK(arc_i2c_transfer(&b.bus, 0x80u, NULL, 0u, NULL, 0u) == ARC_E_INVAL, "address above 7 bits refused");
    CHECK(arc_i2c_transfer(&b.bus, 0x50u, NULL, 3u, NULL, 0u) == ARC_E_INVAL, "NULL write buffer refused");
    /* clock stretching: the slave holds SCL low for a few polls, the master must wait */
    g_stretch = true;
    g_stretch_reads = 5u;
    CHECK(arc_i2c_read_regs(&b.bus, 0x50u, 0x40u, out, 1u) == ARC_OK && out[0] == (uint8_t)(0x40 * 3 + 1),
          "transfer succeeds across a stretched clock");
    g_stretch = false;
    /* stuck bus: slave holds SDA low until it has seen 3 clock pulses; the master must recover */
    slave_reset(0x50u);
    g_s.regs[0x05] = 0x77u;
    g_s.stuck_active = true;
    g_s.stuck_clocks = 3u;
    g_s.sda_low = true;
    CHECK(arc_i2c_read_regs(&b.bus, 0x50u, 0x05u, out, 1u) == ARC_OK && out[0] == 0x77u,
          "master recovers a bus held low by a confused slave");
}
/* ---- BMx280 ---- */
static const uint8_t k_cal_88[24] = {
    0x70, 0x6B, 0x43, 0x67, 0x18, 0xFC,        /* T1 27504, T2 26435, T3 -1000
*/
    0x7D, 0x8E, 0x43, 0xD6, 0xD0, 0x0B,        /* P1 36477, P2 -10685, P3 3024
*/
    0x27, 0x0B, 0x8C, 0x00, 0xF9, 0xFF,        /* P4 2855, P5 140, P6 -7 */
    0x8C, 0x3C, 0xF8, 0xC6, 0x70, 0x17,        /* P7 15500, P8 -14600, P9 6000
*/
};
static const uint8_t k_cal_e1[7] = { 0x6A, 0x01, 0x00, 0x13, 0x2C, 0x03, 0x1E
};   /* H2 362 H3 0 H4 316 H5 50 H6 30 */
static void load_chip(uint8_t id)
{
    memcpy(&g_s.regs[0x88], k_cal_88, sizeof(k_cal_88));
    g_s.regs[0xA1] = 75u;
    memcpy(&g_s.regs[0xE1], k_cal_e1, sizeof(k_cal_e1));
    g_s.regs[0xD0] = id;
}
static uint32_t g_polls_left;
static uint8_t bme_rd(uint8_t reg)
{
    if (reg == 0xF3u) {
        return (g_polls_left > 0u && g_polls_left-- > 0u) ? 0x08u : 0x00u;
    }
    return g_s.regs[reg];
}
static void bme_wr(uint8_t reg, uint8_t val)
{
    if (reg == 0xF4u && (val & 3u) != 0u) {
        g_polls_left = 2u;                  /* a measurement takes a couple of status polls */
    }
}
static void set_raw(int32_t adc_p, int32_t adc_t, int32_t adc_h)
{
    g_s.regs[0xF7] = (uint8_t)(adc_p >> 12); g_s.regs[0xF8] = (uint8_t)(adc_p >> 4); g_s.regs[0xF9] = (uint8_t)((adc_p & 15) << 4);
    g_s.regs[0xFA] = (uint8_t)(adc_t >> 12); g_s.regs[0xFB] = (uint8_t)(adc_t >> 4); g_s.regs[0xFC] = (uint8_t)((adc_t & 15) << 4);
    g_s.regs[0xFD] = (uint8_t)(adc_h >> 8);  g_s.regs[0xFE] = (uint8_t)adc_h;
}
/* Datasheet floating-point reference for humidity (used only to cross-check the integer code). */
static double ref_hum(const bmx280_calib_t *c, int32_t adc_h, int32_t t_fine) {
    double v = (double)t_fine - 76800.0;
    v = ((double)adc_h - ((double)c->H4 * 64.0 + (double)c->H5 / 16384.0 * v)) *
        ((double)c->H2 / 65536.0 * (1.0 + (double)c->H6 / 67108864.0 * v * (1.0 + (double)c->H3 / 67108864.0 * v)));
    v = v * (1.0 - (double)c->H1 * v / 524288.0);
    return v < 0.0 ? 0.0 : (v > 100.0 ? 100.0 : v);
}
static void test_bmx280(void)
{
    bmx280_calib_t cal;
    int32_t t_fine;
    bmx280_parse_calib(&cal, k_cal_88, 75u, k_cal_e1);
    CHECK(cal.T1 == 27504 && cal.T2 == 26435 && cal.T3 == -1000 && cal.P1 == 36477 && cal.P2 == -10685 &&
          cal.P3 == 3024 && cal.P4 == 2855 && cal.P5 == 140 && cal.P6 == -7 && cal.P7 == 15500 &&
          cal.P8 == -14600 && cal.P9 == 6000, "T/P calibration unpacked");
    CHECK(cal.H1 == 75 && cal.H2 == 362 && cal.H3 == 0 && cal.H4 == 316 && cal.H5 == 50 && cal.H6 == 30,
          "humidity calibration unpacked (incl. 12-bit H4/H5)");
    /* Bosch BMP280 datasheet example: adc_T 519888 -> 25.08 degC, adc_P 415148 -> 100653.27 Pa */
    int32_t t = bmx280_comp_temp(&cal, 519888, &t_fine);
    CHECK(t == 2508 && t_fine == 128422, "datasheet temperature example");
    double pa = bmx280_comp_press(&cal, 415148, t_fine) / 256.0;
    CHECK(fabs(pa - 100653.27) < 0.05, "datasheet pressure example");
    /* integer humidity vs the datasheet's floating-point reference over a wide range */
    double worst = 0.0;
    for (int32_t adc_h = 22000; adc_h <= 36000; adc_h += 250) {
        for (int32_t adc_t = 480000; adc_t <= 560000; adc_t += 20000) {
            int32_t tf;
            (void)bmx280_comp_temp(&cal, adc_t, &tf);
            double d = fabs(bmx280_comp_hum(&cal, adc_h, tf) / 1024.0 - ref_hum(&cal, adc_h, tf));
            if (d > worst) {
                worst = d;
            }
        }
    }
    CHECK(worst < 0.5, "integer humidity matches the floating-point reference within 0.5 %RH");
    /* end to end through the electrical I2C model */
    arc_i2c_soft_t b;
    static uint8_t heap_mem[64 * 1024] __attribute__((aligned(16)));
    CHECK(arc_heap_init(heap_mem, sizeof(heap_mem)) == ARC_OK, "heap");
    slave_reset(0x76u);
    load_chip(0x60u);
    g_s.rd = bme_rd;
    g_s.wr = bme_wr;
    set_raw(415148, 519888, 28000);
    CHECK(arc_i2c_soft_init(&b, "i2c0", PIN_SDA, PIN_SCL, 100000u) == ARC_OK, "bus");
    g_bus_for_find = &b.bus;
    arc_cfg_entry_t e;
    memset(&e, 0, sizeof(e));
    strcpy(e.directive, "sensor"); strcpy(e.name, "bme");
    strcpy(e.kv[0].key, "bus"); strcpy(e.kv[0].val, "i2c0");
    strcpy(e.kv[1].key, "addr"); strcpy(e.kv[1].val, "0x76");
    e.nkv = 2u;
    arc_sensor_t s;
    memset(&s, 0, sizeof(s));
    CHECK(arc_drv_bmx280.create(&s, &e) == ARC_OK, "BME280 recognised and created");
    CHECK(s.nch == 3u && strcmp(s.ch[0].name, "temperature") == 0 && strcmp(s.ch[2].name, "humidity") == 0,
          "BME280 exposes temperature, pressure, humidity");
    CHECK(arc_drv_bmx280.sample(&s) == ARC_OK, "sample");
    CHECK(s.ch[0].milli == 25080, "temperature channel = 25.08 C");
    CHECK(abs(s.ch[1].milli - 1006533) <= 2, "pressure channel = 1006.53 hPa");
    CHECK(s.ch[2].milli > 40000 && s.ch[2].milli < 46000, "humidity channel plausible");
    /* temperature below zero and a skipped measurement */
    set_raw(415148, 450000, 28000);
    CHECK(arc_drv_bmx280.sample(&s) == ARC_OK && s.ch[0].milli < 20000, "colder reading handled");
    set_raw(0x80000, 0x80000, 0x8000);
    CHECK(arc_drv_bmx280.sample(&s) == ARC_E_IO, "skipped measurement reported as an error");
    /* BMP280: no humidity channel */
    arc_free(s.priv);
    slave_reset(0x76u);
    load_chip(0x58u);
    g_s.rd = bme_rd;
    g_s.wr = bme_wr;
    set_raw(415148, 519888, 0x8000);
    memset(&s, 0, sizeof(s));
    CHECK(arc_drv_bmx280.create(&s, &e) == ARC_OK && s.nch == 2u, "BMP280 has no humidity channel");
    CHECK(arc_drv_bmx280.sample(&s) == ARC_OK && s.ch[0].milli == 25080, "BMP280 temperature");
    arc_free(s.priv);
    /* not a BMx280 / nothing there */
    slave_reset(0x76u);
    g_s.regs[0xD0] = 0x42u;
    memset(&s, 0, sizeof(s));
    CHECK(arc_drv_bmx280.create(&s, &e) == ARC_E_IO, "unknown chip id refused");
    slave_reset(0x30u);
    CHECK(arc_drv_bmx280.create(&s, &e) == ARC_E_IO, "no device at the address");
    strcpy(e.kv[1].val, "0x1");
    CHECK(arc_drv_bmx280.create(&s, &e) == ARC_E_INVAL, "reserved address refused");
}
/* ---- digital GPIO sensor ---- */
static void test_gpio_sensor(void)
{
    arc_cfg_entry_t e;
    arc_sensor_t s;
    memset(&e, 0, sizeof(e));
    strcpy(e.directive, "sensor"); strcpy(e.name, "rain");
    strcpy(e.kv[0].key, "pin"); strcpy(e.kv[0].val, "27");
    strcpy(e.kv[1].key, "active"); strcpy(e.kv[1].val, "low");
    strcpy(e.kv[2].key, "channel"); strcpy(e.kv[2].val, "raining");
    e.nkv = 3u;
    memset(&s, 0, sizeof(s));
    CHECK(arc_drv_gpio.create(&s, &e) == ARC_OK && s.nch == 1u && strcmp(s.ch[0].name, "raining") == 0, "gpio sensor created");
    CHECK(g_gpio_mode[27] == (uint32_t)ARC_GPIO_INPUT, "pin configured as input");
    g_pin_level[27] = false;                 /* active low + pin low = raining
*/
    CHECK(arc_drv_gpio.sample(&s) == ARC_OK && s.ch[0].milli == 1000, "active-low: low pin means active");
    g_pin_level[27] = true;
    CHECK(arc_drv_gpio.sample(&s) == ARC_OK && s.ch[0].milli == 0, "active-low: high pin means inactive");
    g_flaky_reads = 3u;
    CHECK(arc_drv_gpio.sample(&s) == ARC_E_IO, "unstable input is rejected, not guessed");
    g_flaky_reads = 0u;
    strcpy(e.kv[1].val, "high");
    arc_free(s.priv);
    memset(&s, 0, sizeof(s));
    CHECK(arc_drv_gpio.create(&s, &e) == ARC_OK, "active-high variant");
    g_pin_level[27] = true;
    CHECK(arc_drv_gpio.sample(&s) == ARC_OK && s.ch[0].milli == 1000, "active-high: high pin means active");
    arc_free(s.priv);
    strcpy(e.kv[1].val, "sideways");
    memset(&s, 0, sizeof(s));
    CHECK(arc_drv_gpio.create(&s, &e) == ARC_E_INVAL, "bad 'active' value refused");
    strcpy(e.kv[1].val, "low");
    strcpy(e.kv[0].val, "99");
    CHECK(arc_drv_gpio.create(&s, &e) == ARC_E_INVAL, "pin out of range refused");
    e.nkv = 0u;
    CHECK(arc_drv_gpio.create(&s, &e) == ARC_E_INVAL, "missing pin refused");
}
int main(void)
{
    test_config();
    test_i2c();
    test_bmx280();
    test_gpio_sensor();
    if (g_failures == 0) {
        printf("sensor host tests: ALL PASS\n");
        return 0;
    }
    printf("sensor host tests: %d FAILURE(S)\n", g_failures);
    return 1;
}
