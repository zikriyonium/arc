/* Bus-independent I2C helpers: register access and device scan. */
#include <arc/i2c.h>
arc_status_t arc_i2c_transfer(arc_i2c_bus_t *bus, uint8_t addr7, const uint8_t *w, size_t wlen,
                              uint8_t *r, size_t rlen)
{
    if (bus == NULL || bus->ops == NULL || addr7 > 0x7Fu || (wlen > 0u && w == NULL) ||
        (rlen > 0u && r == NULL)) {
        return ARC_E_INVAL;
    }
    return bus->ops->xfer(bus, addr7, w, wlen, r, rlen);
}
arc_status_t arc_i2c_write_reg(arc_i2c_bus_t *bus, uint8_t addr7, uint8_t reg, uint8_t value)
{
    const uint8_t buf[2] = { reg, value };
    return arc_i2c_transfer(bus, addr7, buf, sizeof(buf), NULL, 0u);
}
arc_status_t arc_i2c_read_regs(arc_i2c_bus_t *bus, uint8_t addr7, uint8_t reg, uint8_t *out, size_t n)
{
    return arc_i2c_transfer(bus, addr7, &reg, 1u, out, n);
}
uint32_t arc_i2c_scan(arc_i2c_bus_t *bus, uint8_t *found, uint32_t max)
{
    uint32_t n = 0u;
    for (uint8_t a = 0x08u; a <= 0x77u; a++) {
        if (arc_i2c_transfer(bus, a, NULL, 0u, NULL, 0u) == ARC_OK) {      /* address-only probe */
            if (found != NULL && n < max) {
                found[n] = a;
            }
            n++;
        }
    }
    return n;
}
