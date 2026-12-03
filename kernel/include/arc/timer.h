#ifndef ARC_TIMER_H
#define ARC_TIMER_H
#include <arc/types.h>
/*
 * Software timers. Callbacks run in the timer service task (not in an interrupt), so they may
 * use any task-level API, but must stay short: all timers share that one task.
 * Times are in ticks. start/stop are safe from tasks and interrupt handlers.
 */
typedef void (*arc_timer_cb_t)(void *arg);
typedef struct arc_timer {
    struct arc_timer *next;
    arc_timer_cb_t cb;
    void *arg;
    uint32_t expiry;
    uint32_t period;
    bool periodic;
    bool active;
} arc_timer_t;
/* Create the timer service task (call once, after arc_sched_init). */
arc_status_t arc_timer_service_start(void);
arc_status_t arc_timer_init(arc_timer_t *t, arc_timer_cb_t cb, void *arg, uint32_t period_ticks,
                            bool periodic);
arc_status_t arc_timer_start(arc_timer_t *t);   /* (re)starts a full period
from now */
void arc_timer_stop(arc_timer_t *t);
bool arc_timer_is_active(const arc_timer_t *t);
#endif /* ARC_TIMER_H */
