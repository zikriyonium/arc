/* Fixed-size message queue with priority-ordered waiters and direct hand-off.
*/
#include "sched_internal.h"
#include <arc/arch/cpu.h>
#include <arc/heap.h>
#include <arc/lib/string.h>
#include <arc/queue.h>
arc_status_t arc_queue_init(arc_queue_t *q, void *buf, uint32_t item_size, uint32_t capacity)
{
    if (q == NULL || buf == NULL || item_size == 0u || capacity == 0u ||
        item_size > 0xFFFFu || capacity > 0xFFFFu) {
        return ARC_E_INVAL;
    }
    memset(q, 0, sizeof(*q));
    q->buf = buf;
    q->item_size = item_size;
    q->capacity = capacity;
    return ARC_OK;
}
arc_status_t arc_queue_create(arc_queue_t *q, uint32_t item_size, uint32_t capacity)
{
    if (q == NULL || item_size == 0u || capacity == 0u || item_size > 0xFFFFu || capacity > 0xFFFFu) {
        return ARC_E_INVAL;
    }
    void *buf = arc_malloc((size_t)item_size * capacity);
    if (buf == NULL) {
        return ARC_E_NOMEM;
    }
    arc_status_t rc = arc_queue_init(q, buf, item_size, capacity);
    q->owns_buf = true;
    return rc;
}
void arc_queue_destroy(arc_queue_t *q)
{
    if (q != NULL && q->owns_buf) {
        arc_free(q->buf);
        q->buf = NULL;
        q->owns_buf = false;
    }
}
static uint8_t *slot(const arc_queue_t *q, uint32_t index)
{
    return q->buf + (size_t)((q->head + index) % q->capacity) * q->item_size;
}
arc_status_t arc_queue_send(arc_queue_t *q, const void *item, uint32_t timeout_ticks)
{
    arc_status_t rc = ARC_OK;
    if (item == NULL || (arc_in_isr() && timeout_ticks != ARC_NO_WAIT)) {
        return ARC_E_INVAL;
    }
    uint32_t ps = arc_arch_irq_save();
    arc_task_t *rx = q->rx_waiters.head;
    if (rx != NULL) {                           /* queue is empty by construction: hand over directly */
        memcpy(rx->xfer, item, q->item_size);
        sched_wake(rx, 0u);
    } else if (q->count < q->capacity) {
        memcpy(slot(q, q->count), item, q->item_size);
        q->count++;
    } else if (timeout_ticks == ARC_NO_WAIT) {
        rc = ARC_E_TIMEOUT;
    } else {
        g_cur->xfer = (void *)item;             /* a receiver will pull it from here */
        rc = sched_block(&q->tx_waiters, q, WK_QUEUE_TX, timeout_ticks);
    }
    sched_preempt_point();
    arc_arch_irq_restore(ps);
    return rc;
}
arc_status_t arc_queue_recv(arc_queue_t *q, void *item, uint32_t timeout_ticks) {
    arc_status_t rc = ARC_OK;
    if (item == NULL || (arc_in_isr() && timeout_ticks != ARC_NO_WAIT)) {
        return ARC_E_INVAL;
    }
    uint32_t ps = arc_arch_irq_save();
    if (q->count > 0u) {
        memcpy(item, slot(q, 0u), q->item_size);
        q->head = (q->head + 1u) % q->capacity;
        q->count--;
        arc_task_t *tx = q->tx_waiters.head;
        if (tx != NULL) {                       /* a slot just opened: move the blocked sender's item in */
            memcpy(slot(q, q->count), tx->xfer, q->item_size);
            q->count++;
            sched_wake(tx, 0u);
        }
    } else if (timeout_ticks == ARC_NO_WAIT) {
        rc = ARC_E_TIMEOUT;
    } else {
        g_cur->xfer = item;                     /* a sender will copy straight into this buffer */
        rc = sched_block(&q->rx_waiters, q, WK_QUEUE_RX, timeout_ticks);
    }
    sched_preempt_point();
    arc_arch_irq_restore(ps);
    return rc;
}
uint32_t arc_queue_count(const arc_queue_t *q)
{
    return q->count;
}
