#ifndef ARC_I2C_H
#define ARC_I2C_H
#include <arc/types.h>
/*
 * I2C master abstraction. A bus is anything that can run "write then (repeated start) read"
 * transactions; the software master below drives two GPIO pins, the simulated bus fakes a
 * sensor, and a hardware controller can be added later without touching any sensor driver.
 */
typedef struct arc_i2c_bus arc_i2c_bus_t;
typedef struct {
    /* Write wlen bytes, then read rlen bytes (either may be 0). ARC_E_IO when no device ACKs. */
    arc_status_t (*xfer)(arc_i2c_bus_t *bus, uint8_t addr7, const uint8_t *w, size_t wlen,
                         uint8_t *r, size_t rlen);
} arc_i2c_ops_t;
struct arc_i2c_bus {
    const char *name;
    const arc_i2c_ops_t *ops;
    void *priv;
};
arc_status_t arc_i2c_transfer(arc_i2c_bus_t *bus, uint8_t addr7, const uint8_t *w, size_t wlen,
                              uint8_t *r, size_t rlen);
arc_status_t arc_i2c_write_reg(arc_i2c_bus_t *bus, uint8_t addr7, uint8_t reg, uint8_t value);
arc_status_t arc_i2c_read_regs(arc_i2c_bus_t *bus, uint8_t addr7, uint8_t reg, uint8_t *out, size_t n);
/* Probe addresses 0x08..0x77; returns how many answered and fills found[] (up to max). */
uint32_t arc_i2c_scan(arc_i2c_bus_t *bus, uint8_t *found, uint32_t max);
/* Bit-banged master on any two pins. freq_hz up to 400000 (best effort). */
typedef struct {
    arc_i2c_bus_t bus;
    uint32_t sda;
    uint32_t scl;
    uint32_t half_period_us;
} arc_i2c_soft_t;
arc_status_t arc_i2c_soft_init(arc_i2c_soft_t *b, const char *name, uint32_t sda_pin,
                               uint32_t scl_pin, uint32_t freq_hz);
#endif /* ARC_I2C_H */
