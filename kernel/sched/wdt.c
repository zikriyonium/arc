/*
 * Watchdog supervisor. A high-priority task wakes every WDT_PERIOD_MS, checks that every
 * registered task fed its deadline, and only then feeds the hardware watchdog. A starved task
 * triggers the configured action; a hung system (scheduler dead, interrupts masked forever)
 * stops the hardware feed and the chip resets by itself.
 */
#include <arc/arch/cpu.h>
#include <arc/klog.h>
#include <arc/panic.h>
#include <arc/soc/soc.h>
#include <arc/task.h>
#include <arc/time.h>
#include <arc/wdt.h>
#define WDT_MAX_ENTRIES 16u
#define WDT_PERIOD_MS   100u
#define WDT_TASK_PRIO   30u
#define WDT_TASK_STACK  2560u
typedef struct {
    const char *name;
    uint32_t timeout_ticks;
    uint32_t last_feed;
    bool used;
    bool reported;
} wdt_entry_t;
static wdt_entry_t g_entries[WDT_MAX_ENTRIES];
static arc_wdt_action_t g_action = ARC_WDT_ACTION_RESET;
static arc_wdt_cb_t g_cb;
static bool g_hw_armed;
static bool g_started;
void arc_wdt_set_action(arc_wdt_action_t action, arc_wdt_cb_t cb)
{
    g_action = action;
    g_cb = cb;
}
int arc_wdt_register(const char *name, uint32_t timeout_ms)
{
    int handle = (int)ARC_E_NOMEM;
    uint32_t ps = arc_arch_irq_save();
    if (timeout_ms == 0u) {
        handle = (int)ARC_E_INVAL;
    } else {
        for (uint32_t i = 0u; i < WDT_MAX_ENTRIES; i++) {
            if (!g_entries[i].used) {
                g_entries[i].name = (name != NULL) ? name : "task";
                g_entries[i].timeout_ticks = arc_ms_to_ticks(timeout_ms);
                g_entries[i].last_feed = arc_tick_count32();
                g_entries[i].reported = false;
                g_entries[i].used = true;
                handle = (int)i;
                break;
            }
        }
    }
    arc_arch_irq_restore(ps);
    return handle;
}
void arc_wdt_feed(int handle)
{
    if (handle >= 0 && (uint32_t)handle < WDT_MAX_ENTRIES) {
        g_entries[handle].last_feed = arc_tick_count32();
        g_entries[handle].reported = false;
    }
}
void arc_wdt_unregister(int handle)
{
    if (handle >= 0 && (uint32_t)handle < WDT_MAX_ENTRIES) {
        uint32_t ps = arc_arch_irq_save();
        g_entries[handle].used = false;
        arc_arch_irq_restore(ps);
    }
}
static void supervisor_task(void *arg)
{
    (void)arg;
    for (;;) {
        arc_task_sleep_ms(WDT_PERIOD_MS);
        bool healthy = true;
        uint32_t now = arc_tick_count32();
        for (uint32_t i = 0u; i < WDT_MAX_ENTRIES; i++) {
            wdt_entry_t *e = &g_entries[i];
            if (!e->used || (uint32_t)(now - e->last_feed) <= e->timeout_ticks) {
                continue;
            }
            if (g_action == ARC_WDT_ACTION_CALLBACK) {
                if (!e->reported) {
                    e->reported = true;
                    if (g_cb != NULL) {
                        g_cb(e->name);
                    }
                }
                continue;                       /* handled by the application
*/
            }
            healthy = false;
            ARC_LOGE("wdt", "task '%s' missed its deadline", e->name);
            if (g_action == ARC_WDT_ACTION_PANIC) {
                arc_panic("task watchdog: '%s' starved", e->name);
            }
            arc_soc_reset();
        }
        if (healthy && g_hw_armed) {
            arc_soc_wdt_feed();
        }
    }
}
arc_status_t arc_wdt_init(uint32_t hw_timeout_ms)
{
    if (g_started) {
        return ARC_E_BUSY;
    }
    if (hw_timeout_ms != 0u) {
        if (hw_timeout_ms < 4u * WDT_PERIOD_MS) {
            return ARC_E_INVAL;                 /* must leave room for several supervisor periods */
        }
        arc_soc_wdt_arm(hw_timeout_ms);
        g_hw_armed = true;
    }
    arc_status_t rc = arc_task_create(NULL, "wdt", supervisor_task, NULL, WDT_TASK_PRIO,
                                      WDT_TASK_STACK);
    g_started = (rc == ARC_OK);
    return rc;
}
