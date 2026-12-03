/*
 * Software timers. One service task owns a list sorted by expiry and sleeps on a semaphore with
 * a timeout equal to the time until the earliest timer, so an idle timer system costs nothing.
 */
#include "sched_internal.h"
#include <arc/arch/cpu.h>
#include <arc/panic.h>
#include <arc/time.h>
#include <arc/timer.h>
#define TIMER_TASK_PRIO   28u
#define TIMER_TASK_STACK  3072u
static arc_timer_t *g_timers;           /* sorted by expiry, wrap-safe */
static arc_sem_t g_wake;
static bool g_service_up;
static void list_insert(arc_timer_t *t)
{
    arc_timer_t **pp = &g_timers;
    while (*pp != NULL && (int32_t)((*pp)->expiry - t->expiry) <= 0) {
        pp = &(*pp)->next;
    }
    t->next = *pp;
    *pp = t;
}
static void list_remove(arc_timer_t *t)
{
    for (arc_timer_t **pp = &g_timers; *pp != NULL; pp = &(*pp)->next) {
        if (*pp == t) {
            *pp = t->next;
            break;
        }
    }
    t->next = NULL;
}
arc_status_t arc_timer_init(arc_timer_t *t, arc_timer_cb_t cb, void *arg, uint32_t period_ticks,
                            bool periodic)
{
    if (t == NULL || cb == NULL || period_ticks == 0u) {
        return ARC_E_INVAL;
    }
    t->next = NULL;
    t->cb = cb;
    t->arg = arg;
    t->period = period_ticks;
    t->periodic = periodic;
    t->active = false;
    t->expiry = 0u;
    return ARC_OK;
}
arc_status_t arc_timer_start(arc_timer_t *t)
{
    if (!g_service_up) {
        return ARC_E_BUSY;
    }
    uint32_t ps = arc_arch_irq_save();
    if (t->active) {
        list_remove(t);
    }
    t->expiry = arc_tick_count32() + t->period;
    t->active = true;
    list_insert(t);
    if (g_timers == t) {
        (void)arc_sem_give(&g_wake);            /* new earliest deadline: let the service re-plan */
    }
    arc_arch_irq_restore(ps);
    return ARC_OK;
}
void arc_timer_stop(arc_timer_t *t)
{
    uint32_t ps = arc_arch_irq_save();
    if (t->active) {
        list_remove(t);
        t->active = false;
    }
    arc_arch_irq_restore(ps);
}
bool arc_timer_is_active(const arc_timer_t *t)
{
    return t->active;
}
static void service_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t wait = ARC_WAIT_FOREVER;
        arc_timer_t *due = NULL;
        uint32_t ps = arc_arch_irq_save();
        if (g_timers != NULL) {
            int32_t delta = (int32_t)(g_timers->expiry - arc_tick_count32());
            if (delta <= 0) {
                due = g_timers;
                list_remove(due);
                if (due->periodic) {
                    uint32_t now = arc_tick_count32();
                    due->expiry += due->period;
                    while ((int32_t)(due->expiry - now) <= 0) {
                        due->expiry += due->period;     /* skip periods lost to a long callback */
                    }
                    list_insert(due);
                } else {
                    due->active = false;
                }
            } else {
                wait = (uint32_t)delta;
            }
        }
        arc_arch_irq_restore(ps);
        if (due != NULL) {
            due->cb(due->arg);                  /* task context, interrupts enabled */
        } else {
            (void)arc_sem_take(&g_wake, wait);
        }
    }
}
arc_status_t arc_timer_service_start(void)
{
    if (g_service_up) {
        return ARC_E_BUSY;
    }
    (void)arc_sem_init(&g_wake, 0u, 1u);
    arc_status_t rc = arc_task_create(NULL, "timers", service_task, NULL, TIMER_TASK_PRIO,
                                      TIMER_TASK_STACK);
    g_service_up = (rc == ARC_OK);
    return rc;
}
