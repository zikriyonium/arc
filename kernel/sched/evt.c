/* Event flags: 32 bits, wait for ANY/ALL, optional clear-on-exit. */
#include "sched_internal.h"
#include <arc/arch/cpu.h>
#include <arc/evt.h>
static bool satisfied(uint32_t flags, uint32_t mask, uint32_t opts)
{
    uint32_t hit = flags & mask;
    return ((opts & ARC_EVT_ALL) != 0u) ? (hit == mask) : (hit != 0u);
}
arc_status_t arc_evt_init(arc_evt_t *e)
{
    if (e == NULL) {
        return ARC_E_INVAL;
    }
    e->waiters.head = NULL;
    e->waiters.tail = NULL;
    e->flags = 0u;
    return ARC_OK;
}
uint32_t arc_evt_get(const arc_evt_t *e)
{
    return e->flags;
}
void arc_evt_clear(arc_evt_t *e, uint32_t bits)
{
    uint32_t ps = arc_arch_irq_save();
    e->flags &= ~bits;
    arc_arch_irq_restore(ps);
}
void arc_evt_set(arc_evt_t *e, uint32_t bits)
{
    uint32_t ps = arc_arch_irq_save();
    uint32_t to_clear = 0u;
    e->flags |= bits;
    for (arc_task_t *t = e->waiters.head; t != NULL;) {
        arc_task_t *next = t->next;
        if (satisfied(e->flags, t->evt_mask, t->evt_opts)) {
            t->evt_result = e->flags & t->evt_mask;
            if ((t->evt_opts & ARC_EVT_CLEAR) != 0u) {
                to_clear |= t->evt_mask;
            }
            sched_wake(t, 0u);
        }
        t = next;
    }
    e->flags &= ~to_clear;                      /* applied after every waiter saw the same flags */
    sched_preempt_point();
    arc_arch_irq_restore(ps);
}
arc_status_t arc_evt_wait(arc_evt_t *e, uint32_t bits, uint32_t opts, uint32_t timeout_ticks,
                          uint32_t *got)
{
    arc_status_t rc = ARC_OK;
    if (bits == 0u || (arc_in_isr() && timeout_ticks != ARC_NO_WAIT)) {
        return ARC_E_INVAL;
    }
    uint32_t ps = arc_arch_irq_save();
    if (satisfied(e->flags, bits, opts)) {
        if (got != NULL) {
            *got = e->flags & bits;
        }
        if ((opts & ARC_EVT_CLEAR) != 0u) {
            e->flags &= ~bits;
        }
    } else if (timeout_ticks == ARC_NO_WAIT) {
        rc = ARC_E_TIMEOUT;
    } else {
        g_cur->evt_mask = bits;
        g_cur->evt_opts = opts;
        rc = sched_block(&e->waiters, e, WK_EVT, timeout_ticks);
        if (rc == ARC_OK && got != NULL) {
            *got = g_cur->evt_result;
        }
    }
    arc_arch_irq_restore(ps);
    return rc;
}
