/*
 * Software (bit-banged) I2C master on two open-drain GPIO pins, with clock stretching, a
 * timeout on every wait, and bus recovery when a slave holds SDA low. External pull-ups
 * (typically 4.7k to 3.3 V) are required; the weak internal ones are enabled as a fallback.
 */
#include <arc/gpio.h>
#include <arc/i2c.h>
#include <arc/time.h>
#define STRETCH_TIMEOUT_US 2000u
static void sda(const arc_i2c_soft_t *b, bool level)
{
    arc_gpio_write(b->sda, level);
}
static void scl_low(const arc_i2c_soft_t *b)
{
    arc_gpio_write(b->scl, false);
}
static void wait(const arc_i2c_soft_t *b)
{
    arc_delay_us(b->half_period_us);
}
/* Release SCL and wait until the line really is high (a slave may stretch the clock). */
static bool scl_release(const arc_i2c_soft_t *b)
{
    arc_gpio_write(b->scl, true);
    for (uint32_t waited = 0u; waited < STRETCH_TIMEOUT_US; waited++) {
        if (arc_gpio_read(b->scl)) {
            return true;
        }
        arc_delay_us(1u);
    }
    return false;
}
static void release_bus(const arc_i2c_soft_t *b)
{
    arc_gpio_write(b->sda, true);
    arc_gpio_write(b->scl, true);
}
/* A slave that lost count of the bits may hold SDA low: clock it out, then issue a STOP. */
static void recover(const arc_i2c_soft_t *b)
{
    for (uint32_t i = 0u; i < 9u && !arc_gpio_read(b->sda); i++) {
        scl_low(b);
        wait(b);
        (void)scl_release(b);
        wait(b);
    }
    scl_low(b);
    sda(b, false);
    wait(b);
    (void)scl_release(b);
    wait(b);
    sda(b, true);
    wait(b);
}
static arc_status_t start(const arc_i2c_soft_t *b)
{
    sda(b, true);
    if (!scl_release(b)) {
        return ARC_E_TIMEOUT;
    }
    wait(b);
    if (!arc_gpio_read(b->sda)) {
        recover(b);
        if (!arc_gpio_read(b->sda)) {
            return ARC_E_IO;                    /* bus is stuck */
        }
    }
    sda(b, false);                              /* START: SDA falls while SCL is high */
    wait(b);
    scl_low(b);
    wait(b);
    return ARC_OK;
}
static void stop(const arc_i2c_soft_t *b)
{
    scl_low(b);
    sda(b, false);
    wait(b);
    (void)scl_release(b);
    wait(b);
    sda(b, true);                               /* STOP: SDA rises while SCL is high */
    wait(b);
}
/* Returns ARC_OK if the slave ACKed. */
static arc_status_t write_byte(const arc_i2c_soft_t *b, uint8_t v)
{
    for (uint32_t i = 0u; i < 8u; i++) {
        sda(b, (v & 0x80u) != 0u);
        v = (uint8_t)(v << 1);
        wait(b);
        if (!scl_release(b)) {
            return ARC_E_TIMEOUT;
        }
        wait(b);
        scl_low(b);
    }
    sda(b, true);                               /* release SDA for the ACK bit
*/
    wait(b);
    if (!scl_release(b)) {
        return ARC_E_TIMEOUT;
    }
    wait(b);
    bool nack = arc_gpio_read(b->sda);
    scl_low(b);
    return nack ? ARC_E_IO : ARC_OK;
}
static arc_status_t read_byte(const arc_i2c_soft_t *b, uint8_t *out, bool ack) {
    uint8_t v = 0u;
    sda(b, true);
    for (uint32_t i = 0u; i < 8u; i++) {
        wait(b);
        if (!scl_release(b)) {
            return ARC_E_TIMEOUT;
        }
        wait(b);
        v = (uint8_t)((v << 1) | (arc_gpio_read(b->sda) ? 1u : 0u));
        scl_low(b);
    }
    sda(b, !ack);                               /* ACK = pull SDA low, NACK = release (last byte) */
    wait(b);
    if (!scl_release(b)) {
        return ARC_E_TIMEOUT;
    }
    wait(b);
    scl_low(b);
    sda(b, true);
    *out = v;
    return ARC_OK;
}
static arc_status_t soft_xfer(arc_i2c_bus_t *bus, uint8_t addr7, const uint8_t *w, size_t wlen,
                              uint8_t *r, size_t rlen)
{
    const arc_i2c_soft_t *b = (const arc_i2c_soft_t *)bus->priv;
    arc_status_t rc = ARC_OK;
    /* wlen == 0 && rlen == 0 is an address-only probe: START, address+W, check ACK, STOP. */
    if (wlen > 0u || rlen == 0u) {
        rc = start(b);
        if (rc != ARC_OK) {
            return rc;
        }
        rc = write_byte(b, (uint8_t)(addr7 << 1));          /* address + W */
        for (size_t i = 0u; rc == ARC_OK && i < wlen; i++) {
            rc = write_byte(b, w[i]);
        }
        if (rc != ARC_OK || rlen == 0u) {
            stop(b);
            return rc;
        }
    }
    /* repeated START (or plain START when there was nothing to write) */
    sda(b, true);
    (void)scl_release(b);
    wait(b);
    sda(b, false);
    wait(b);
    scl_low(b);
    wait(b);
    rc = write_byte(b, (uint8_t)((addr7 << 1) | 1u));       /* address + R */
    for (size_t i = 0u; rc == ARC_OK && i < rlen; i++) {
        rc = read_byte(b, &r[i], i + 1u < rlen);
    }
    stop(b);
    return rc;
}
static const arc_i2c_ops_t k_soft_ops = { soft_xfer };
arc_status_t arc_i2c_soft_init(arc_i2c_soft_t *b, const char *name, uint32_t sda_pin,
                               uint32_t scl_pin, uint32_t freq_hz)
{
    if (b == NULL || freq_hz == 0u || freq_hz > 400000u || sda_pin == scl_pin) {
        return ARC_E_INVAL;
    }
    b->bus.name = name;
    b->bus.ops = &k_soft_ops;
    b->bus.priv = b;
    b->sda = sda_pin;
    b->scl = scl_pin;
    b->half_period_us = (500000u / freq_hz) > 0u ? (500000u / freq_hz) : 1u;
    arc_status_t rc = arc_gpio_config(sda_pin, ARC_GPIO_OPEN_DRAIN, ARC_GPIO_PULL_UP);
    if (rc == ARC_OK) {
        rc = arc_gpio_config(scl_pin, ARC_GPIO_OPEN_DRAIN, ARC_GPIO_PULL_UP);
    }
    if (rc != ARC_OK) {
        return rc;                              /* input-only or reserved pins cannot be bus pins */
    }
    release_bus(b);
    return ARC_OK;
}
