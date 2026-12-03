/*
 * Sensor manager: builds buses and sensors from the configuration text, auto-detects known
 * chips on buses that ask for it, and polls everything from one supervised task.
 */
#include <arc/arch/cpu.h>
#include <arc/heap.h>
#include <arc/klog.h>
#include <arc/lib/printf.h>
#include <arc/lib/string.h>
#include <arc/sensor.h>
#include <arc/task.h>
#include <arc/time.h>
#include <arc/wdt.h>
#define TAG "sensor"
#define SENSOR_TASK_PRIO   14u
#define SENSOR_TASK_STACK  4096u
#define SENSOR_WDT_MS      10000u
#define DEFAULT_PERIOD_MS  5000u
#define MAX_WAIT_MS        1000u         /* wake at least this often to feed the watchdog */
#define FAILS_BEFORE_STALE 3u
typedef struct {
    char name[ARC_CFG_NAME_LEN];
    arc_i2c_bus_t *bus;
} bus_slot_t;
static arc_sensor_t g_sensors[ARC_SENSOR_MAX];
static uint32_t g_nsensors;
static bus_slot_t g_buses[ARC_SENSOR_MAX_BUSES];
static uint32_t g_nbuses;
static arc_evt_t g_evt;
static bool g_started;
static const arc_driver_t *const k_drivers[] = { &arc_drv_bmx280, &arc_drv_gpio
};
arc_i2c_bus_t *arc_bus_find(const char *name)
{
    for (uint32_t i = 0u; i < g_nbuses; i++) {
        if (strcmp(g_buses[i].name, name) == 0) {
            return g_buses[i].bus;
        }
    }
    return NULL;
}
static const arc_driver_t *find_driver(const char *type)
{
    for (size_t i = 0u; i < sizeof(k_drivers) / sizeof(k_drivers[0]); i++) {
        if (strcmp(k_drivers[i]->type, type) == 0) {
            return k_drivers[i];
        }
    }
    return NULL;
}
arc_sensor_t *arc_sensor_find(const char *name)
{
    for (uint32_t i = 0u; i < g_nsensors; i++) {
        if (strcmp(g_sensors[i].name, name) == 0) {
            return &g_sensors[i];
        }
    }
    return NULL;
}
uint32_t arc_sensor_count(void) { return g_nsensors; }
arc_sensor_t *arc_sensor_at(uint32_t i) { return (i < g_nsensors) ? &g_sensors[i] : NULL; }
arc_evt_t *arc_sensors_event(void) { return &g_evt; }
/* ---- building the system from the config ---- */
static arc_status_t add_bus(const arc_cfg_entry_t *e)
{
    uint32_t sda = 0u;
    uint32_t scl = 0u;
    uint32_t freq = 100000u;
    const char *type = arc_cfg_get(e, "type");
    if (g_nbuses >= ARC_SENSOR_MAX_BUSES || type == NULL || arc_bus_find(e->name) != NULL) {
        return ARC_E_INVAL;
    }
    bus_slot_t *slot = &g_buses[g_nbuses];
    memcpy(slot->name, e->name, sizeof(slot->name));
    if (strcmp(type, "i2c-soft") == 0) {
        if (arc_cfg_get(e, "sda") == NULL || arc_cfg_get(e, "scl") == NULL ||
            !arc_cfg_get_u32(e, "sda", &sda, 0u) || !arc_cfg_get_u32(e, "scl", &scl, 0u) ||
            !arc_cfg_get_u32(e, "freq", &freq, 100000u)) {
            return ARC_E_INVAL;
        }
        arc_i2c_soft_t *b = arc_calloc(1u, sizeof(*b));
        if (b == NULL) {
            return ARC_E_NOMEM;
        }
        arc_status_t rc = arc_i2c_soft_init(b, slot->name, sda, scl, freq);
        if (rc != ARC_OK) {
            arc_free(b);
            return rc;
        }
        slot->bus = &b->bus;
        ARC_LOGI(TAG, "bus %s: i2c-soft sda=%u scl=%u %u Hz", slot->name, (unsigned)sda, (unsigned)scl,
                 (unsigned)freq);
    } else if (strcmp(type, "sim") == 0) {
        arc_status_t rc = arc_sim_bus_create(slot->name, &slot->bus);
        if (rc != ARC_OK) {
            return rc;
        }
        ARC_LOGI(TAG, "bus %s: simulated (BME280 at 0x76)", slot->name);
    } else {
        return ARC_E_UNSUPP;
    }
    g_nbuses++;
    return ARC_OK;
}
static arc_status_t add_sensor(const arc_cfg_entry_t *e)
{
    const char *type = arc_cfg_get(e, "type");
    uint32_t period_ms = DEFAULT_PERIOD_MS;
    uint32_t log_every = 0u;
    if (type == NULL || g_nsensors >= ARC_SENSOR_MAX || arc_sensor_find(e->name) != NULL) {
        return ARC_E_INVAL;
    }
    const arc_driver_t *drv = find_driver(type);
    if (drv == NULL) {
        return ARC_E_UNSUPP;
    }
    if (!arc_cfg_get_u32(e, "period", &period_ms, DEFAULT_PERIOD_MS) || period_ms < 10u ||
        period_ms > 3600000u) {
        return ARC_E_INVAL;
    }
    log_every = (period_ms >= DEFAULT_PERIOD_MS) ? 1u : (DEFAULT_PERIOD_MS + period_ms - 1u) / period_ms;
    if (!arc_cfg_get_u32(e, "log", &log_every, log_every)) {
        return ARC_E_INVAL;
    }
    arc_sensor_t *s = &g_sensors[g_nsensors];
    memset(s, 0, sizeof(*s));
    memcpy(s->name, e->name, sizeof(s->name));
    s->drv = drv;
    s->period_ticks = arc_ms_to_ticks(period_ms);
    s->log_every = log_every;
    arc_status_t rc = drv->create(s, e);
    if (rc != ARC_OK) {
        arc_free(s->priv);
        return rc;
    }
    s->next_due = arc_tick_count32();
    g_nsensors++;
    ARC_LOGI(TAG, "sensor %s: %s, %u channel(s), every %u ms", s->name, drv->type, (unsigned)s->nch,
             (unsigned)period_ms);
    return ARC_OK;
}
static bool configured_addr(const arc_cfg_t *cfg, const char *bus, uint32_t addr)
{
    for (uint8_t i = 0u; i < cfg->n; i++) {
        const arc_cfg_entry_t *e = &cfg->e[i];
        const char *b = arc_cfg_get(e, "bus");
        uint32_t a = 0u;
        if (strcmp(e->directive, "sensor") == 0 && b != NULL && strcmp(b, bus) == 0 &&
            arc_cfg_get_u32(e, "addr", &a, 0u) && arc_cfg_get(e, "addr") != NULL && a == addr) {
            return true;
        }
    }
    return false;
}
/* Probe every address on the bus and create a sensor for each chip we recognise. */
static void autodetect(const arc_cfg_t *cfg, uint32_t bus_index)
{
    bus_slot_t *slot = &g_buses[bus_index];
    uint8_t found[16];
    uint32_t n = arc_i2c_scan(slot->bus, found, sizeof(found));
    if (n == 0u) {
        ARC_LOGI(TAG, "bus %s: scan found no devices", slot->name);
        return;
    }
    for (uint32_t i = 0u; i < n && i < sizeof(found); i++) {
        if (configured_addr(cfg, slot->name, found[i])) {
            continue;
        }
        arc_cfg_entry_t tmp;
        memset(&tmp, 0, sizeof(tmp));
        memcpy(tmp.directive, "sensor", 7);
        (void)arc_snprintf(tmp.name, sizeof(tmp.name), "bmx280-%02x", (unsigned)found[i]);
        (void)arc_snprintf(tmp.kv[0].key, sizeof(tmp.kv[0].key), "type");
        (void)arc_snprintf(tmp.kv[0].val, sizeof(tmp.kv[0].val), "bmx280");
        (void)arc_snprintf(tmp.kv[1].key, sizeof(tmp.kv[1].key), "bus");
        (void)arc_snprintf(tmp.kv[1].val, sizeof(tmp.kv[1].val), "%s", slot->name);
        (void)arc_snprintf(tmp.kv[2].key, sizeof(tmp.kv[2].key), "addr");
        (void)arc_snprintf(tmp.kv[2].val, sizeof(tmp.kv[2].val), "%u", (unsigned)found[i]);
        tmp.nkv = 3u;
        if (add_sensor(&tmp) != ARC_OK) {
            ARC_LOGI(TAG, "bus %s: device at 0x%02x is not a known sensor", slot->name, (unsigned)found[i]);
        }
    }
}
int arc_sensors_init(const char *cfg_text)
{
    static arc_cfg_t cfg;                      /* ~1.4 KiB: static, not on the task stack */
    arc_cfg_error_t err = { 0u, NULL };
    g_nsensors = 0u;
    g_nbuses = 0u;
    (void)arc_evt_init(&g_evt);
    if (arc_cfg_parse(cfg_text, &cfg, &err) != ARC_OK) {
        ARC_LOGE(TAG, "config error on line %u: %s", (unsigned)err.line, err.msg);
        return (int)ARC_E_INVAL;
    }
    for (uint8_t i = 0u; i < cfg.n; i++) {
        if (strcmp(cfg.e[i].directive, "bus") == 0) {
            arc_status_t rc = add_bus(&cfg.e[i]);
            if (rc != ARC_OK) {
                ARC_LOGE(TAG, "bus %s: cannot create (error %d)", cfg.e[i].name, (int)rc);
            }
        }
    }
    for (uint8_t i = 0u; i < cfg.n; i++) {
        if (strcmp(cfg.e[i].directive, "sensor") == 0) {
            arc_status_t rc = add_sensor(&cfg.e[i]);
            if (rc != ARC_OK) {
                ARC_LOGE(TAG, "sensor %s: cannot create (error %d)", cfg.e[i].name, (int)rc);
            }
        }
    }
    for (uint32_t b = 0u; b < g_nbuses; b++) {
        for (uint8_t i = 0u; i < cfg.n; i++) {
            uint32_t on = 0u;
            if (strcmp(cfg.e[i].directive, "bus") == 0 && strcmp(cfg.e[i].name, g_buses[b].name) == 0 &&
                arc_cfg_get_u32(&cfg.e[i], "autodetect", &on, 0u) && on != 0u) {
                autodetect(&cfg, b);
            }
        }
    }
    return (int)g_nsensors;
}
/* ---- polling ---- */
static void fmt_milli(char *buf, size_t n, int32_t milli)
{
    uint32_t mag = (milli < 0) ? (uint32_t)(-(int64_t)milli) : (uint32_t)milli;
    (void)arc_snprintf(buf, n, "%s%u.%02u", (milli < 0) ? "-" : "", (unsigned) (mag / 1000u),
                       (unsigned)((mag % 1000u) / 10u));
}
static void log_sample(const arc_sensor_t *s)
{
    char line[128];
    size_t used = 0u;
    for (uint8_t i = 0u; i < s->nch && used + 24u < sizeof(line); i++) {
        char v[16];
        fmt_milli(v, sizeof(v), s->ch[i].milli);
        used += (size_t)arc_snprintf(line + used, sizeof(line) - used, "%s%s=%s%s%s", (i == 0u) ? "" : " ",
                                     s->ch[i].name, v, (s->ch[i].unit[0] != '\0') ? " " : "", s->ch[i].unit);
    }
    ARC_LOGI(TAG, "%s: %s", s->name, line);
}
static void poll_one(arc_sensor_t *s)
{
    arc_status_t rc = s->drv->sample(s);
    if (rc == ARC_OK) {
        uint32_t now = arc_tick_count32();
        uint32_t ps = arc_arch_irq_save();
        for (uint8_t i = 0u; i < s->nch; i++) {
            s->ch[i].valid = true;
            s->ch[i].tick = now;
        }
        arc_arch_irq_restore(ps);
        s->errors = 0u;
        s->samples++;
        arc_evt_set(&g_evt, 1u);
        if (s->log_every != 0u && ((s->samples - 1u) % s->log_every) == 0u) {
            log_sample(s);                          /* first sample, then every log_every-th */
        }
        return;
    }
    s->errors++;
    s->total_errors++;
    if (s->errors == FAILS_BEFORE_STALE) {
        uint32_t ps = arc_arch_irq_save();
        for (uint8_t i = 0u; i < s->nch; i++) {
            s->ch[i].valid = false;                 /* stale data must not look current */
        }
        arc_arch_irq_restore(ps);
        ARC_LOGW(TAG, "%s: %u failed readings in a row (error %d), values marked invalid", s->name,
                 (unsigned)s->errors, (int)rc);
    }
}
static void sensor_task(void *arg)
{
    (void)arg;
    int wd = arc_wdt_register("sensors", SENSOR_WDT_MS);
    for (;;) {
        uint32_t now = arc_tick_count32();
        for (uint32_t i = 0u; i < g_nsensors; i++) {
            arc_sensor_t *s = &g_sensors[i];
            if ((int32_t)(now - s->next_due) >= 0) {
                poll_one(s);
                s->next_due = arc_tick_count32() + s->period_ticks;
            }
        }
        now = arc_tick_count32();
        uint32_t wait = arc_ms_to_ticks(MAX_WAIT_MS);
        for (uint32_t i = 0u; i < g_nsensors; i++) {
            int32_t d = (int32_t)(g_sensors[i].next_due - now);
            if (d < 1) {
                d = 1;
            }
            if ((uint32_t)d < wait) {
                wait = (uint32_t)d;
            }
        }
        arc_wdt_feed(wd);
        arc_task_sleep_ticks(wait);
    }
}
arc_status_t arc_sensors_start(void)
{
    if (g_started || g_nsensors == 0u) {
        return (g_nsensors == 0u) ? ARC_OK : ARC_E_BUSY;
    }
    arc_status_t rc = arc_task_create(NULL, "sensors", sensor_task, NULL, SENSOR_TASK_PRIO,
                                      SENSOR_TASK_STACK);
    g_started = (rc == ARC_OK);
    return rc;
}
arc_status_t arc_sensor_get(const char *sensor, const char *channel, int32_t *milli, uint32_t *age_ticks)
{
    arc_sensor_t *s = arc_sensor_find(sensor);
    if (s == NULL) {
        return ARC_E_INVAL;
    }
    for (uint8_t i = 0u; i < s->nch; i++) {
        if (strcmp(s->ch[i].name, channel) == 0) {
            uint32_t ps = arc_arch_irq_save();
            bool valid = s->ch[i].valid;
            int32_t v = s->ch[i].milli;
            uint32_t t = s->ch[i].tick;
            arc_arch_irq_restore(ps);
            if (!valid) {
                return ARC_E_IO;
            }
            if (milli != NULL) {
                *milli = v;
            }
            if (age_ticks != NULL) {
                *age_ticks = arc_tick_count32() - t;
            }
            return ARC_OK;
        }
    }
    return ARC_E_INVAL;
}
