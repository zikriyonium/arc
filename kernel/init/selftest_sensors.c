/*
 * Sensor stack self-test. Only runs when the build's sensor config contains the simulated
 * weather sensor "bme" (tests/qemu/sensors_sim.cfg); production configs skip it.
 */
#include "kinit.h"
#include <arc/arch/cpu.h>
#include <arc/klog.h>
#include <arc/panic.h>
#include <arc/sensor.h>
#include <arc/soc/soc.h>
#include <arc/task.h>
#include <arc/time.h>
static void fail(const char *what)
{
    arc_panic("selftest sensors: %s", what);
}
void arc_kernel_selftest_sensors(void)
{
    int32_t t = 0, p = 0, h = 0;
    uint32_t age = 0u;
    if (arc_sensor_find("bme") == NULL) {
        ARC_LOGI("selftest", "sensors: skipped (no simulated sensor in this config)");
        return;
    }
    uint32_t t0 = arc_arch_cycle_count();
    while (arc_sensor_get("bme", "temperature", &t, &age) != ARC_OK) {
        if ((uint32_t)(arc_arch_cycle_count() - t0) > 5u * arc_soc_cpu_freq_hz()) {
            fail("no reading from the simulated BME280");
        }
        arc_task_sleep_ticks(1u);
    }
    if (arc_sensor_get("bme", "pressure", &p, NULL) != ARC_OK || arc_sensor_get("bme", "humidity", &h, NULL) != ARC_OK) {
        fail("pressure/humidity channel missing");
    }
    if (t < 20000 || t > 30000 || p < 990000 || p > 1015000 || h < 10000 || h > 75000) {
        fail("simulated readings out of the expected range");
    }
    if (arc_sensor_get("bme", "wind", &t, NULL) != ARC_E_INVAL || arc_sensor_get("nope", "x", &t, NULL) != ARC_E_INVAL) {
        fail("unknown sensor/channel must be refused");
    }
    arc_sensor_t *auto_s = arc_sensor_find("bmx280-76");           /* created by autodetect on sim1 */
    if (auto_s == NULL || auto_s->nch != 3u) {
        fail("autodetect did not create the sensor");
    }
    uint32_t n0 = arc_sensor_find("bme")->samples;
    uint32_t got;
    if (arc_evt_wait(arc_sensors_event(), 1u, ARC_EVT_CLEAR, 3000u, &got) != ARC_OK) {
        fail("sensor event never fired");
    }
    uint32_t t1 = arc_arch_cycle_count();
    while (arc_sensor_find("bme")->samples < n0 + 3u) {            /* 200 ms period: keeps sampling */
        if ((uint32_t)(arc_arch_cycle_count() - t1) > 5u * arc_soc_cpu_freq_hz()) {
            fail("sensor stopped sampling");
        }
        arc_task_sleep_ticks(2u);
    }
    ARC_LOGI("selftest", "sensors: PASS (bme %d.%02d C, %d.%02d hPa, %d.%02d %%RH; autodetect ok)",
             (int)(t / 1000), (int)((t % 1000) / 10), (int)(p / 1000), (int)((p % 1000) / 10),
             (int)(h / 1000), (int)((h % 1000) / 10));
}
