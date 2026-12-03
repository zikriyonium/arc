/*
 * Digital GPIO sensor: rain/soil-moisture modules with a comparator output, water-level floats,
 * door switches, buttons. Config: pin=<gpio> active=low|high pull=up|down|none
channel=<name>.
 * The channel reads 1.000 when the pin is at its active level and 0.000 otherwise; the input is
 * read three times and accepted only when the reads agree (switch bounce / noise).
 */
#include <arc/gpio.h>
#include <arc/heap.h>
#include <arc/lib/string.h>
#include <arc/sensor.h>
#include <arc/time.h>
typedef struct {
    uint32_t pin;
    bool active_high;
    char channel[ARC_CFG_VAL_LEN];
} gpio_sensor_t;
static arc_status_t gpio_create(arc_sensor_t *s, const arc_cfg_entry_t *cfg) {
    uint32_t pin = 0u;
    const char *active = arc_cfg_get(cfg, "active");
    const char *pull = arc_cfg_get(cfg, "pull");
    const char *channel = arc_cfg_get(cfg, "channel");
    bool active_high = false;
    if (arc_cfg_get(cfg, "pin") == NULL || !arc_cfg_get_u32(cfg, "pin", &pin, 0u)) {
        return ARC_E_INVAL;
    }
    if (active != NULL) {
        if (strcmp(active, "high") == 0) {
            active_high = true;
        } else if (strcmp(active, "low") != 0) {
            return ARC_E_INVAL;
        }
    }
    arc_gpio_pull_t pl = active_high ? ARC_GPIO_PULL_DOWN : ARC_GPIO_PULL_UP;
    if (pull != NULL) {
        if (strcmp(pull, "up") == 0) {
            pl = ARC_GPIO_PULL_UP;
        } else if (strcmp(pull, "down") == 0) {
            pl = ARC_GPIO_PULL_DOWN;
        } else if (strcmp(pull, "none") == 0) {
            pl = ARC_GPIO_PULL_NONE;
        } else {
            return ARC_E_INVAL;
        }
    }
    arc_status_t rc = arc_gpio_config(pin, ARC_GPIO_INPUT, pl);
    if (rc != ARC_OK) {
        return rc;
    }
    gpio_sensor_t *g = arc_calloc(1u, sizeof(*g));
    if (g == NULL) {
        return ARC_E_NOMEM;
    }
    g->pin = pin;
    g->active_high = active_high;
    size_t n = strlen(channel != NULL ? channel : "state");
    memcpy(g->channel, channel != NULL ? channel : "state", n + 1u);
    s->priv = g;
    return arc_sensor_add_channel(s, g->channel, "");
}
static arc_status_t gpio_sample(arc_sensor_t *s)
{
    const gpio_sensor_t *g = (const gpio_sensor_t *)s->priv;
    bool a = arc_gpio_read(g->pin);
    arc_delay_us(200u);
    bool b = arc_gpio_read(g->pin);
    arc_delay_us(200u);
    bool c = arc_gpio_read(g->pin);
    if (a != b || b != c) {
        return ARC_E_IO;                            /* unstable: keep the previous value */
    }
    s->ch[0].milli = (a == g->active_high) ? 1000 : 0;
    return ARC_OK;
}
const arc_driver_t arc_drv_gpio = { "gpio", gpio_create, gpio_sample };
