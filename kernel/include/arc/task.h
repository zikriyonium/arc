#ifndef ARC_TASK_H
#define ARC_TASK_H
#include <arc/compiler.h>
#include <arc/types.h>
#define ARC_PRIO_LEVELS       32u
#define ARC_PRIO_IDLE         0u
#define ARC_PRIO_NORMAL       10u
#define ARC_PRIO_MAX          31u
#define ARC_WAIT_FOREVER      0xFFFFFFFFu
#define ARC_NO_WAIT           0u
#define ARC_MIN_STACK_BYTES   2048u
/* Round-robin quantum for tasks of equal priority. */
#ifndef ARC_SCHED_SLICE_TICKS
#define ARC_SCHED_SLICE_TICKS 5u
#endif
typedef struct arc_task arc_task_t;
typedef void (*arc_task_fn_t)(void *arg);
/* FIFO list of tasks (used for ready queues and wait queues). */
typedef struct {
    arc_task_t *head;
    arc_task_t *tail;
} arc_tlist_t;
/*
 * Preemptive priority scheduler (higher number = higher priority, 0 = idle).
 * arc_sched_init() turns the running boot context into task "init" and starts the idle
 * task; call it after the heap and tick are up and before interrupts are enabled.
 */
arc_status_t arc_sched_init(void);
arc_status_t arc_task_create(arc_task_t **out, const char *name, arc_task_fn_t fn, void *arg,
                             uint8_t prio, size_t stack_bytes);
ARC_NORETURN void arc_task_exit(void);
void arc_task_yield(void);
void arc_task_sleep_ticks(uint32_t ticks);
void arc_task_sleep_ms(uint32_t ms);
uint32_t arc_ms_to_ticks(uint32_t ms);
arc_task_t *arc_task_current(void);
const char *arc_task_name(const arc_task_t *t);
uint8_t arc_task_priority(const arc_task_t *t);                  /* effective priority (may be boosted) */
arc_status_t arc_task_set_priority(arc_task_t *t, uint8_t prio); /* base priority */
size_t arc_task_stack_used(const arc_task_t *t);                 /* high-water mark in bytes */
uint32_t arc_sched_switch_count(void);
/* Context helpers. */
bool arc_in_isr(void);
/* Hooks used by the tick ISR and the vector code - not for application use. */
void arc_sched_tick(void);
uint32_t arc_sched_dispatch(void);
#endif /* ARC_TASK_H */
