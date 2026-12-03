#ifndef ARC_EVT_H
#define ARC_EVT_H
#include <arc/task.h>
/* 32 event flags. set() may be called from interrupt handlers. */
typedef struct {
    arc_tlist_t waiters;
    uint32_t flags;
} arc_evt_t;
#define ARC_EVT_ALL    1u   /* wait until ALL requested bits are set (default: ANY) */
#define ARC_EVT_CLEAR  2u   /* clear the requested bits when the wait is satisfied */
arc_status_t arc_evt_init(arc_evt_t *e);
void arc_evt_set(arc_evt_t *e, uint32_t bits);
void arc_evt_clear(arc_evt_t *e, uint32_t bits);
uint32_t arc_evt_get(const arc_evt_t *e);
/* On success *got holds the requested bits that were set. ARC_E_TIMEOUT on timeout. */
arc_status_t arc_evt_wait(arc_evt_t *e, uint32_t bits, uint32_t opts, uint32_t timeout_ticks,
                          uint32_t *got);
#endif /* ARC_EVT_H */
