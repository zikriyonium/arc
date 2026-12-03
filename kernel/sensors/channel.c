#include <arc/sensor.h>
arc_status_t arc_sensor_add_channel(arc_sensor_t *s, const char *name, const char *unit)
{
    if (s == NULL || name == NULL || s->nch >= ARC_SENSOR_MAX_CHANNELS) {
        return ARC_E_NOMEM;
    }
    arc_channel_t *c = &s->ch[s->nch++];
    c->name = name;
    c->unit = (unit != NULL) ? unit : "";
    c->milli = 0;
    c->valid = false;
    c->tick = 0u;
    return ARC_OK;
}
