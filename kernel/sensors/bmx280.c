/*
 * BMP280 (temperature, pressure) and BME280 (+ humidity) over I2C, forced-mode measurements.
 * The compensation code follows the Bosch datasheet's 32/64-bit integer reference.
 */
#include "bmx280.h"
#include <arc/heap.h>
#include <arc/klog.h>
#include <arc/lib/string.h>
#include <arc/sensor.h>
#include <arc/task.h>
#define REG_ID         0xD0u
#define REG_CALIB_A    0x88u
#define REG_CALIB_H1   0xA1u
#define REG_CALIB_E1   0xE1u
#define REG_CTRL_HUM   0xF2u
#define REG_STATUS     0xF3u
#define REG_CTRL_MEAS  0xF4u
#define REG_CONFIG     0xF5u
#define REG_DATA       0xF7u
#define ID_BMP280_A    0x56u
#define ID_BMP280_B    0x57u
#define ID_BMP280      0x58u
#define ID_BME280      0x60u
#define CTRL_FORCED_T1_P1  0x25u         /* osrs_t x1, osrs_p x1, forced mode
*/
#define STATUS_MEASURING   0x08u
typedef struct {
    bmx280_calib_t cal;
    uint8_t addr;
    bool has_hum;
} bmx280_t;
/* ---- compensation (datasheet reference implementation) ---- */
static int16_t s16(const uint8_t *p) { return (int16_t)(uint16_t) ((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }
static uint16_t u16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }
void bmx280_parse_calib(bmx280_calib_t *c, const uint8_t b[24], uint8_t h1_a1, const uint8_t e[7])
{
    c->T1 = u16(&b[0]);  c->T2 = s16(&b[2]);  c->T3 = s16(&b[4]);
    c->P1 = u16(&b[6]);  c->P2 = s16(&b[8]);  c->P3 = s16(&b[10]);
    c->P4 = s16(&b[12]); c->P5 = s16(&b[14]); c->P6 = s16(&b[16]);
    c->P7 = s16(&b[18]); c->P8 = s16(&b[20]); c->P9 = s16(&b[22]);
    c->H1 = h1_a1;
    c->H2 = s16(&e[0]);
    c->H3 = e[2];
    c->H4 = (int16_t)(((int32_t)(int8_t)e[3] * 16) | (int32_t)(e[4] & 0x0Fu));
    c->H5 = (int16_t)(((int32_t)(int8_t)e[5] * 16) | (int32_t)(e[4] >> 4));
    c->H6 = (int8_t)e[6];
}
int32_t bmx280_comp_temp(const bmx280_calib_t *c, int32_t adc_t, int32_t *t_fine)
{
    int32_t var1 = (((adc_t >> 3) - ((int32_t)c->T1 << 1)) * (int32_t)c->T2) >> 11;
    int32_t d = (adc_t >> 4) - (int32_t)c->T1;
    int32_t var2 = (((d * d) >> 12) * (int32_t)c->T3) >> 14;
    *t_fine = var1 + var2;
    return (*t_fine * 5 + 128) >> 8;
}
uint32_t bmx280_comp_press(const bmx280_calib_t *c, int32_t adc_p, int32_t t_fine)
{
    int64_t var1 = (int64_t)t_fine - 128000;
    int64_t var2 = var1 * var1 * (int64_t)c->P6;
    var2 = var2 + (var1 * (int64_t)c->P5) * 131072;
    var2 = var2 + (int64_t)c->P4 * 34359738368LL;
    var1 = ((var1 * var1 * (int64_t)c->P3) >> 8) + (var1 * (int64_t)c->P2) * 4096;
    var1 = ((140737488355328LL + var1) * (int64_t)c->P1) >> 33;
    if (var1 == 0) {
        return 0u;
    }
    int64_t p = 1048576 - adc_p;
    p = (((p * 2147483648LL) - var2) * 3125) / var1;
    var1 = ((int64_t)c->P9 * (p >> 13) * (p >> 13)) >> 25;
    var2 = ((int64_t)c->P8 * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (int64_t)c->P7 * 16;
    return (uint32_t)p;
}
uint32_t bmx280_comp_hum(const bmx280_calib_t *c, int32_t adc_h, int32_t t_fine)
{
    int32_t v = t_fine - 76800;
    v = (((((adc_h * 16384) - ((int32_t)c->H4 * 1048576) - ((int32_t)c->H5 * v)) + 16384) >> 15) *
         (((((((v * (int32_t)c->H6) >> 10) * (((v * (int32_t)c->H3) >> 11) + 32768)) >> 10) + 2097152) *
           (int32_t)c->H2 + 8192) >> 14));
    v = v - (((((v >> 15) * (v >> 15)) >> 7) * (int32_t)c->H1) >> 4);
    v = (v < 0) ? 0 : v;
    v = (v > 419430400) ? 419430400 : v;
    return (uint32_t)(v >> 12);
}
/* ---- driver ---- */
static bool id_known(uint8_t id)
{
    return id == ID_BMP280 || id == ID_BMP280_A || id == ID_BMP280_B || id == ID_BME280;
}
static arc_status_t bmx280_create(arc_sensor_t *s, const arc_cfg_entry_t *cfg) {
    uint32_t addr = 0x76u;
    const char *bus_name = arc_cfg_get(cfg, "bus");
    if (bus_name == NULL || !arc_cfg_get_u32(cfg, "addr", &addr, 0x76u) || addr < 0x08u || addr > 0x77u) {
        return ARC_E_INVAL;
    }
    s->bus = arc_bus_find(bus_name);
    if (s->bus == NULL) {
        return ARC_E_INVAL;
    }
    uint8_t id = 0u;
    if (arc_i2c_read_regs(s->bus, (uint8_t)addr, REG_ID, &id, 1u) != ARC_OK || !id_known(id)) {
        return ARC_E_IO;                            /* nothing, or something that is not a BMx280 */
    }
    uint8_t blk[24];
    uint8_t h1 = 0u;
    uint8_t e[7] = { 0u };
    bool hum = (id == ID_BME280);
    if (arc_i2c_read_regs(s->bus, (uint8_t)addr, REG_CALIB_A, blk, sizeof(blk)) != ARC_OK) {
        return ARC_E_IO;
    }
    if (hum && (arc_i2c_read_regs(s->bus, (uint8_t)addr, REG_CALIB_H1, &h1, 1u) != ARC_OK ||
                arc_i2c_read_regs(s->bus, (uint8_t)addr, REG_CALIB_E1, e, sizeof(e)) != ARC_OK)) {
        return ARC_E_IO;
    }
    bmx280_t *d = arc_calloc(1u, sizeof(*d));
    if (d == NULL) {
        return ARC_E_NOMEM;
    }
    bmx280_parse_calib(&d->cal, blk, h1, e);
    d->addr = (uint8_t)addr;
    d->has_hum = hum;
    s->priv = d;
    (void)arc_i2c_write_reg(s->bus, d->addr, REG_CONFIG, 0u);        /* no filter, no standby */
    (void)arc_sensor_add_channel(s, "temperature", "C");
    (void)arc_sensor_add_channel(s, "pressure", "hPa");
    if (hum) {
        (void)arc_sensor_add_channel(s, "humidity", "%RH");
    }
    return ARC_OK;
}
static arc_status_t bmx280_sample(arc_sensor_t *s)
{
    bmx280_t *d = (bmx280_t *)s->priv;
    uint8_t raw[8];
    size_t n = d->has_hum ? 8u : 6u;
    if (d->has_hum && arc_i2c_write_reg(s->bus, d->addr, REG_CTRL_HUM, 0x01u) != ARC_OK) {
        return ARC_E_IO;
    }
    if (arc_i2c_write_reg(s->bus, d->addr, REG_CTRL_MEAS, CTRL_FORCED_T1_P1) != ARC_OK) {
        return ARC_E_IO;
    }
    uint8_t status = STATUS_MEASURING;
    for (uint32_t tries = 0u; tries < 30u && (status & STATUS_MEASURING) != 0u;
tries++) {
        arc_task_sleep_ms(2u);
        if (arc_i2c_read_regs(s->bus, d->addr, REG_STATUS, &status, 1u) != ARC_OK) {
            return ARC_E_IO;
        }
    }
    if ((status & STATUS_MEASURING) != 0u ||
        arc_i2c_read_regs(s->bus, d->addr, REG_DATA, raw, n) != ARC_OK) {
        return ARC_E_TIMEOUT;
    }
    int32_t adc_p = (int32_t)(((uint32_t)raw[0] << 12) | ((uint32_t)raw[1] << 4) | (raw[2] >> 4));
    int32_t adc_t = (int32_t)(((uint32_t)raw[3] << 12) | ((uint32_t)raw[4] << 4) | (raw[5] >> 4));
    if (adc_t == 0x80000 || adc_p == 0x80000) {
        return ARC_E_IO;                            /* measurement was skipped
*/
    }
    int32_t t_fine;
    int32_t temp = bmx280_comp_temp(&d->cal, adc_t, &t_fine);
    uint32_t press = bmx280_comp_press(&d->cal, adc_p, t_fine);
    if (press == 0u) {
        return ARC_E_IO;
    }
    s->ch[0].milli = temp * 10;                                         /* 0.01 C -> milli-C */
    s->ch[1].milli = (int32_t)(((uint64_t)press * 10u + 128u) >> 8);    /* Q24.8 Pa -> milli-hPa */
    if (d->has_hum) {
        int32_t adc_h = (int32_t)(((uint32_t)raw[6] << 8) | raw[7]);
        uint32_t h = bmx280_comp_hum(&d->cal, adc_h, t_fine);
        s->ch[2].milli = (int32_t)(((uint64_t)h * 1000u + 512u) >> 10); /* Q22.10 -> milli-%RH */
    }
    return ARC_OK;
}
const arc_driver_t arc_drv_bmx280 = { "bmx280", bmx280_create, bmx280_sample };
