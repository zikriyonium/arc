/* Counting semaphore and priority-inheritance mutex. */
#include "sched_internal.h"
#include <arc/arch/cpu.h>
/* ---- semaphore ---- */
arc_status_t arc_sem_init(arc_sem_t *s, uint32_t initial, uint32_t max)
{
    if (s == NULL || max == 0u || initial > max) {
        return ARC_E_INVAL;
    }
    s->waiters.head = NULL;
    s->waiters.tail = NULL;
    s->count = initial;
    s->max = max;
    return ARC_OK;
}
arc_status_t arc_sem_take(arc_sem_t *s, uint32_t timeout_ticks)
{
    arc_status_t rc = ARC_OK;
    uint32_t ps = arc_arch_irq_save();
    if (s->count > 0u) {
        s->count--;
    } else if (timeout_ticks == ARC_NO_WAIT) {
        rc = ARC_E_TIMEOUT;
    } else {
        rc = sched_block(&s->waiters, s, WK_SEM, timeout_ticks);
    }
    arc_arch_irq_restore(ps);
    return rc;
}
arc_status_t arc_sem_give(arc_sem_t *s)
{
    arc_status_t rc = ARC_OK;
    uint32_t ps = arc_arch_irq_save();
    if (s->waiters.head != NULL) {
        sched_wake(s->waiters.head, 0u);        /* hand the token straight to the best waiter */
    } else if (s->count < s->max) {
        s->count++;
    } else {
        rc = ARC_E_BUSY;
    }
    sched_preempt_point();
    arc_arch_irq_restore(ps);
    return rc;
}
/* ---- mutex with priority inheritance ---- */
arc_status_t arc_mutex_init(arc_mutex_t *m)
{
    if (m == NULL) {
        return ARC_E_INVAL;
    }
    m->waiters.head = NULL;
    m->waiters.tail = NULL;
    m->owner = NULL;
    m->count = 0u;
    m->next_held = NULL;
    return ARC_OK;
}
static void held_add(arc_task_t *t, arc_mutex_t *m)
{
    m->next_held = t->held;
    t->held = m;
}
static void held_remove(arc_task_t *t, arc_mutex_t *m)
{
    for (arc_mutex_t **pp = &t->held; *pp != NULL; pp = &(*pp)->next_held) {
        if (*pp == m) {
            *pp = m->next_held;
            break;
        }
    }
    m->next_held = NULL;
}
/* Effective priority = base priority raised to the best waiter of any mutex held. */
static void recompute_priority(arc_task_t *t)
{
    uint8_t eff = t->base_prio;
    for (arc_mutex_t *m = t->held; m != NULL; m = m->next_held) {
        if (m->waiters.head != NULL && m->waiters.head->prio > eff) {
            eff = m->waiters.head->prio;
        }
    }
    sched_set_eff_prio(t, eff);
}
void sync_on_wait_timeout(arc_mutex_t *m)
{
    if (m->owner != NULL) {
        recompute_priority(m->owner);
    }
}
arc_status_t arc_mutex_lock(arc_mutex_t *m, uint32_t timeout_ticks)
{
    arc_status_t rc = ARC_OK;
    uint32_t ps = arc_arch_irq_save();
    arc_task_t *cur = g_cur;
    if (m->owner == NULL) {
        m->owner = cur;
        m->count = 1u;
        held_add(cur, m);
    } else if (m->owner == cur) {
        m->count++;
    } else if (timeout_ticks == ARC_NO_WAIT) {
        rc = ARC_E_TIMEOUT;
    } else {
        /* Boost the owner (and, transitively, whatever the owner is itself waiting on). */
        arc_task_t *o = m->owner;
        while (o != NULL && o->prio < cur->prio) {
            sched_set_eff_prio(o, cur->prio);
            o = (o->state == TS_WAIT && o->wait_kind == WK_MUTEX)
                    ? ((arc_mutex_t *)o->wait_obj)->owner
                    : NULL;
        }
        rc = sched_block(&m->waiters, m, WK_MUTEX, timeout_ticks);
        /* On success ownership was handed to us by unlock(); on timeout we own nothing. */
    }
    arc_arch_irq_restore(ps);
    return rc;
}
arc_status_t arc_mutex_unlock(arc_mutex_t *m)
{
    uint32_t ps = arc_arch_irq_save();
    arc_task_t *cur = g_cur;
    if (m->owner != cur) {
        arc_arch_irq_restore(ps);
        return ARC_E_INVAL;
    }
    if (m->count > 1u) {
        m->count--;
        arc_arch_irq_restore(ps);
        return ARC_OK;
    }
    held_remove(cur, m);
    arc_task_t *next = m->waiters.head;
    if (next != NULL) {
        sched_wake(next, 0u);                   /* direct hand-over: no barging, no lost wake-up */
        m->owner = next;
        m->count = 1u;
        held_add(next, m);
        recompute_priority(next);               /* remaining waiters keep boosting the new owner */
    } else {
        m->owner = NULL;
        m->count = 0u;
    }
    recompute_priority(cur);                    /* drop back to base (or what other mutexes demand) */
    sched_preempt_point();
    arc_arch_irq_restore(ps);
    return ARC_OK;
}
