#ifndef ARC_SENSOR_H
#define ARC_SENSOR_H
#include <arc/cfg.h>
#include <arc/evt.h>
#include <arc/i2c.h>
/*
 * Sensor framework. A sensor is created from a config line, owned by a driver (looked up by
 * "type="), and polled by the sensor task. Every measurement is a "channel" with a name, a unit
 * and a fixed-point value in thousandths, so applications never need to know the chip:
 *     arc_sensor_get("bme280", "temperature", &milli_c, NULL);
 */
#define ARC_SENSOR_MAX_CHANNELS 4u
#define ARC_SENSOR_MAX          8u
#define ARC_SENSOR_MAX_BUSES    4u
typedef struct {
    const char *name;           /* "temperature", "pressure", "humidity", "wet", ... */
    const char *unit;           /* "C", "hPa", "%RH", "" */
    int32_t milli;              /* value * 1000 */
    bool valid;
    uint32_t tick;              /* tick of the last good sample */
} arc_channel_t;
struct arc_sensor;
typedef struct arc_driver {
    const char *type;
    /* Build driver state for the config entry. ARC_OK = ready to sample. */
    arc_status_t (*create)(struct arc_sensor *s, const arc_cfg_entry_t *cfg);
    /* Take one measurement and fill s->ch[*].milli. */
    arc_status_t (*sample)(struct arc_sensor *s);
} arc_driver_t;
typedef struct arc_sensor {
    char name[ARC_CFG_NAME_LEN];
    const arc_driver_t *drv;
    void *priv;
    arc_i2c_bus_t *bus;
    arc_channel_t ch[ARC_SENSOR_MAX_CHANNELS];
    uint8_t nch;
    uint32_t period_ticks;
    uint32_t next_due;
    uint32_t log_every;         /* print every Nth good sample (0 = never) */
    uint32_t samples;
    uint32_t errors;            /* consecutive failures */
    uint32_t total_errors;
} arc_sensor_t;
/* Built-in drivers (kernel/sensors). */
extern const arc_driver_t arc_drv_bmx280;
extern const arc_driver_t arc_drv_gpio;
/* I2C buses known to the framework. */
arc_i2c_bus_t *arc_bus_find(const char *name);
/* Simulated I2C bus carrying a BME280 at 0x76 whose readings drift over time.
*/
arc_status_t arc_sim_bus_create(const char *name, arc_i2c_bus_t **out);
/* Parse the config text, create buses and sensors. Returns the number of sensors created. */
int arc_sensors_init(const char *cfg_text);
/* Create the polling task (watchdog-supervised). Call after the scheduler and timers are up. */
arc_status_t arc_sensors_start(void);
uint32_t arc_sensor_count(void);
arc_sensor_t *arc_sensor_at(uint32_t index);
arc_sensor_t *arc_sensor_find(const char *name);
/* Latest valid value of a channel. ARC_E_INVAL if unknown, ARC_E_IO if no good sample yet. */
arc_status_t arc_sensor_get(const char *sensor, const char *channel, int32_t *milli, uint32_t *age_ticks);
/* Event flags: bit 0 is set after every new sample of any sensor. */
arc_evt_t *arc_sensors_event(void);
/* Helpers for drivers. */
arc_status_t arc_sensor_add_channel(arc_sensor_t *s, const char *name, const char *unit);
#endif /* ARC_SENSOR_H */
