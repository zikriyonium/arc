#ifndef ARC_SYNC_H
#define ARC_SYNC_H
#include <arc/task.h>
/*
 * Counting semaphore. give() may be called from interrupt handlers; take() only from tasks.
 * Timeouts are in ticks (ARC_NO_WAIT = poll, ARC_WAIT_FOREVER = block until given).
 * take() returns ARC_OK, or ARC_E_TIMEOUT.
 */
typedef struct {
    arc_tlist_t waiters;
    uint32_t count;
    uint32_t max;
} arc_sem_t;
arc_status_t arc_sem_init(arc_sem_t *s, uint32_t initial, uint32_t max);
arc_status_t arc_sem_take(arc_sem_t *s, uint32_t timeout_ticks);
arc_status_t arc_sem_give(arc_sem_t *s);       /* ARC_E_BUSY if already at max
*/
/*
 * Recursive mutex with priority inheritance: while a higher-priority task waits for the
 * mutex, the owner runs at that priority, so a medium-priority task cannot starve it.
 * Tasks only (never from an interrupt handler).
 */
typedef struct arc_mutex {
    arc_tlist_t waiters;
    arc_task_t *owner;
    uint32_t count;
    struct arc_mutex *next_held;
} arc_mutex_t;
arc_status_t arc_mutex_init(arc_mutex_t *m);
arc_status_t arc_mutex_lock(arc_mutex_t *m, uint32_t timeout_ticks);
arc_status_t arc_mutex_unlock(arc_mutex_t *m); /* ARC_E_INVAL if the caller does not own it */
#endif /* ARC_SYNC_H */
