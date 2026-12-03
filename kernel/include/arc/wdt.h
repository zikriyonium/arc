#ifndef ARC_WDT_H
#define ARC_WDT_H
#include <arc/types.h>
/*
 * Two-level watchdog.
 *  - Task watchdog: tasks register with a deadline and call arc_wdt_feed() before it expires.
 *  - Hardware watchdog (MWDT0): fed by the supervisor task only while every registered task
 *    is healthy and the scheduler is running, so a hung system or interrupts stuck off reset
 *    the chip even if no task notices.
 */
typedef enum {
    ARC_WDT_ACTION_RESET = 0,   /* log and reset the chip (production default)
*/
    ARC_WDT_ACTION_PANIC,       /* log and panic with a register dump (development) */
    ARC_WDT_ACTION_CALLBACK     /* call the callback once per missed deadline (tests, soft recovery) */
} arc_wdt_action_t;
typedef void (*arc_wdt_cb_t)(const char *name);
/* Start the supervisor task and arm the hardware watchdog (hw_timeout_ms, 0 = leave it off). */
arc_status_t arc_wdt_init(uint32_t hw_timeout_ms);
void arc_wdt_set_action(arc_wdt_action_t action, arc_wdt_cb_t cb);
/* Returns a handle (>= 0) or a negative arc_status_t. */
int arc_wdt_register(const char *name, uint32_t timeout_ms);
void arc_wdt_feed(int handle);
void arc_wdt_unregister(int handle);
#endif /* ARC_WDT_H */
