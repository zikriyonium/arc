#ifndef ARC_QUEUE_H
#define ARC_QUEUE_H
#include <arc/task.h>
/*
 * Fixed-size message queue (FIFO, copies items). Blocking send/receive with timeouts.
 * From interrupt handlers only the ARC_NO_WAIT forms are allowed. Waiting tasks are served in
 * priority order; a waiting receiver gets the item copied straight into its buffer.
 */
typedef struct {
    arc_tlist_t rx_waiters;
    arc_tlist_t tx_waiters;
    uint8_t *buf;
    uint32_t item_size;
    uint32_t capacity;
    uint32_t head;
    uint32_t count;
    bool owns_buf;
} arc_queue_t;
/* Static storage: buf must hold item_size * capacity bytes. */
arc_status_t arc_queue_init(arc_queue_t *q, void *buf, uint32_t item_size, uint32_t capacity);
/* Heap storage (released by arc_queue_destroy). */
arc_status_t arc_queue_create(arc_queue_t *q, uint32_t item_size, uint32_t capacity);
void arc_queue_destroy(arc_queue_t *q);
arc_status_t arc_queue_send(arc_queue_t *q, const void *item, uint32_t timeout_ticks);
arc_status_t arc_queue_recv(arc_queue_t *q, void *item, uint32_t timeout_ticks);
uint32_t arc_queue_count(const arc_queue_t *q);
#endif /* ARC_QUEUE_H */
