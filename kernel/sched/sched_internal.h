#ifndef ARC_SCHED_INTERNAL_H
#define ARC_SCHED_INTERNAL_H
#include <arc/arch/frame.h>
#include <arc/sync.h>
#include <arc/task.h>
/* Task states. READY includes the running task (it stays at the head of its ready list). */
enum { TS_READY = 1, TS_SLEEP, TS_WAIT, TS_DEAD };
enum { WK_NONE = 0, WK_SEM, WK_MUTEX, WK_QUEUE_RX, WK_QUEUE_TX, WK_EVT };
struct arc_task {
    arc_exc_frame_t frame;          /* MUST stay first: the vector code saves/restores here */
    struct arc_task *next;          /* ready list or wait list */
    struct arc_task *prev;
    struct arc_task *dnext;         /* delay list (sorted by wake tick) */
    arc_tlist_t *wait_list;         /* list the task is queued on while waiting
*/
    void *wait_obj;
    void *xfer;                     /* queue: source/destination buffer of a blocked send/receive */
    uint32_t evt_mask; /* event flags this task waits for */
    uint32_t evt_opts;
    uint32_t evt_result;
    arc_mutex_t *held;              /* mutexes owned (for priority inheritance)
*/
    const char *name;
    uint8_t *raw_stack;             /* heap block backing the stack */
    uint8_t *stack_base;
    size_t stack_size;
    arc_task_fn_t fn;
    void *arg;
    uint32_t wake_tick;
    uint32_t slice_left;
    uint8_t prio;                   /* effective */
    uint8_t base_prio;
    uint8_t state;
    uint8_t wait_kind;
    uint8_t wait_result;            /* 0 = granted, 1 = timed out */
    uint8_t in_delay;
    bool owns_stack;
};
extern arc_task_t *g_cur;
extern volatile bool g_need_resched;
/* Everything below must be called with interrupts masked. */
void tl_insert_prio(arc_tlist_t *l, arc_task_t *t);
void tl_remove(arc_tlist_t *l, arc_task_t *t);
void sched_wake(arc_task_t *t, uint8_t result);
arc_status_t sched_block(arc_tlist_t *list, void *obj, uint8_t kind, uint32_t timeout_ticks);
void sched_set_eff_prio(arc_task_t *t, uint8_t prio);
void sched_preempt_point(void);
/* Implemented by sync.c: a mutex waiter timed out, so the owner's inherited priority may drop. */
void sync_on_wait_timeout(arc_mutex_t *m);
#endif /* ARC_SCHED_INTERNAL_H */
