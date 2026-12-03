/*
 * Simulated I2C bus with one BME280 at 0x76. The register file looks exactly like the real chip
 * (id, calibration, status, data), and the raw readings drift on a 60 s triangle wave, so the
 * whole stack (bus -> driver -> compensation -> sensor task -> application) can be exercised on
 * a board with nothing attached, in an emulator, or for demos:
 *     bus sim0 type=sim
 *     sensor weather type=bmx280 bus=sim0 addr=0x76
 */
#include <arc/heap.h>
#include <arc/i2c.h>
#include <arc/lib/string.h>
#include <arc/sensor.h>
#include <arc/task.h>
#include <arc/time.h>
#define SIM_ADDR        0x76u
#define SIM_WAVE_MS     60000u
typedef struct {
    arc_i2c_bus_t bus;
    uint8_t regs[256];
    uint8_t measuring;          /* status polls that still report "measuring"
*/
} sim_t;
static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}
/* Calibration constants of the BMP280 datasheet example, plus typical BME280 humidity ones. */
static void sim_load_calibration(uint8_t *r)
{
    put16(&r[0x88], 27504u);                    /* T1 */
    put16(&r[0x8A], (uint16_t)26435);           /* T2 */
    put16(&r[0x8C], (uint16_t)-1000);           /* T3 */
    put16(&r[0x8E], 36477u);                    /* P1 */
    put16(&r[0x90], (uint16_t)-10685);          /* P2 */
    put16(&r[0x92], 3024u);                     /* P3 */
    put16(&r[0x94], 2855u);                     /* P4 */
    put16(&r[0x96], 140u);                      /* P5 */
    put16(&r[0x98], (uint16_t)-7);              /* P6 */
    put16(&r[0x9A], 15500u);                    /* P7 */
    put16(&r[0x9C], (uint16_t)-14600);          /* P8 */
    put16(&r[0x9E], 6000u);                     /* P9 */
    r[0xA1] = 75u;                              /* H1 */
    put16(&r[0xE1], 362u);                      /* H2 */
    r[0xE3] = 0u;                               /* H3 */
    r[0xE4] = 0x13u;                            /* H4 = 316: 0x13 << 4 | 0xC */
    r[0xE5] = 0x2Cu;                            /* low nibble: H4, high nibble: H5 low bits */
    r[0xE6] = 0x03u;                            /* H5 = 50: 0x03 << 4 | 0x2 */
    r[0xE7] = 30u;                              /* H6 */
}
/* wave in [-1000, +1000] */
static int32_t wave(void)
{
    uint32_t hz = arc_tick_hz();
    uint32_t ms = (hz == 0u) ? 0u : (uint32_t)(((uint64_t)arc_tick_count32() * 1000u / hz) % SIM_WAVE_MS);
    uint32_t tri = (ms < SIM_WAVE_MS / 2u) ? ms : SIM_WAVE_MS - ms;
    return (int32_t)(tri * 2000u / (SIM_WAVE_MS / 2u)) - 1000;
}
static void sim_fill_data(sim_t *s)
{
    int32_t w = wave();
    int32_t adc_t = 519888 + w * 8;                 /* ~22.6 .. 27.6 C */
    int32_t adc_p = 415148 - w * 3 / 2;             /* ~1003 .. 1007 hPa */
    int32_t adc_h = 28000 + w * 4;                  /* ~32 .. 54 %RH */
    s->regs[0xF7] = (uint8_t)(adc_p >> 12);
    s->regs[0xF8] = (uint8_t)(adc_p >> 4);
    s->regs[0xF9] = (uint8_t)((adc_p & 0x0F) << 4);
    s->regs[0xFA] = (uint8_t)(adc_t >> 12);
    s->regs[0xFB] = (uint8_t)(adc_t >> 4);
    s->regs[0xFC] = (uint8_t)((adc_t & 0x0F) << 4);
    s->regs[0xFD] = (uint8_t)(adc_h >> 8);
    s->regs[0xFE] = (uint8_t)adc_h;
}
static arc_status_t sim_xfer(arc_i2c_bus_t *bus, uint8_t addr7, const uint8_t *w, size_t wlen,
                             uint8_t *r, size_t rlen)
{
    sim_t *s = (sim_t *)bus->priv;
    uint8_t reg = 0u;
    if (addr7 != SIM_ADDR) {
        return ARC_E_IO;                            /* nobody answers there */
    }
    if (wlen > 0u) {
        reg = w[0];
        for (size_t i = 1u; i < wlen; i++) {
            uint8_t v = w[i];
            uint8_t at = (uint8_t)(reg + (uint8_t)(i - 1u));
            if (at == 0xF4u && (v & 0x03u) != 0u) {
                s->measuring = 1u;                  /* a forced measurement was started */
            }
            if (at >= 0xF2u && at <= 0xF5u) {
                s->regs[at] = v;                    /* control registers only: ro regs ignore writes */
            }
        }
    }
    for (size_t i = 0u; i < rlen; i++) {
        uint8_t at = (uint8_t)(reg + (uint8_t)i);
        if (at == 0xF3u) {
            r[i] = (s->measuring > 0u) ? 0x08u : 0x00u;
            if (s->measuring > 0u) {
                s->measuring--;
            }
        } else {
            if (at == 0xF7u) {
                sim_fill_data(s);
            }
            r[i] = s->regs[at];
        }
    }
    return ARC_OK;
}
static const arc_i2c_ops_t k_sim_ops = { sim_xfer };
arc_status_t arc_sim_bus_create(const char *name, arc_i2c_bus_t **out)
{
    sim_t *s = arc_calloc(1u, sizeof(*s));
    if (s == NULL) {
        return ARC_E_NOMEM;
    }
    s->bus.name = name;
    s->bus.ops = &k_sim_ops;
    s->bus.priv = s;
    s->regs[0xD0] = 0x60u;                          /* BME280 */
    sim_load_calibration(s->regs);
    *out = &s->bus;
    return ARC_OK;
}
