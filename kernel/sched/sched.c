/*
 * Preemptive priority scheduler.
 *
 * Context switching is done at the exit of the level-1 interrupt / syscall vector: the
 * interrupted context lives in the task's own exception frame (struct arc_task.frame), and
 * switching means restoring a different task's frame. Before a switch, all of the outgoing
 * task's live register windows are spilled to its stack, so each task owns its call chain.
 *
 * O(1) selection: one FIFO ready list per priority plus a bitmap of non-empty lists.
 */
#include "sched_internal.h"
#include <arc/arch/cpu.h>
#include <arc/heap.h>
#include <arc/irq.h>
#include <arc/klog.h>
#include <arc/lib/string.h>
#include <arc/panic.h>
#include <arc/time.h>
#define STACK_FILL     0xA5u
#define CANARY_WORD    0xDEADBEEFu
#define CANARY_WORDS   4u
#define ARC_ROOT_RESERVE 128u     /* top of every task stack that real frames never use */
#define ARC_ROOT_SEED    256u     /* words below the root sp pre-filled with the reserve pointer */
extern uint8_t _arc_stack_bottom[];
extern uint8_t _arc_stack_top[];
extern arc_exc_frame_t *arc_cur_frame;       /* defined in vectors.S: frame of the running task */
arc_task_t *g_cur;
volatile bool g_need_resched;
static volatile bool g_slice_expired;
static bool g_started;
static arc_tlist_t g_ready[ARC_PRIO_LEVELS];
static uint32_t g_ready_bits;
static arc_task_t *g_delay_head;
static arc_task_t *g_zombies;
static arc_task_t g_boot_task;
static arc_task_t *g_idle_task;
static uint32_t g_switches;
static inline void yield_now(void)
{
    __asm__ volatile("syscall" : : : "memory");
}
/* ---- lists ---- */
static void tl_push_tail(arc_tlist_t *l, arc_task_t *t)
{
    t->next = NULL;
    t->prev = l->tail;
    if (l->tail != NULL) {
        l->tail->next = t;
    } else {
        l->head = t;
    }
    l->tail = t;
}
static void tl_push_head(arc_tlist_t *l, arc_task_t *t)
{
    t->prev = NULL;
    t->next = l->head;
    if (l->head != NULL) {
        l->head->prev = t;
    } else {
        l->tail = t;
    }
    l->head = t;
}
void tl_remove(arc_tlist_t *l, arc_task_t *t)
{
    if (t->prev != NULL) {
        t->prev->next = t->next;
    } else {
        l->head = t->next;
    }
    if (t->next != NULL) {
        t->next->prev = t->prev;
    } else {
        l->tail = t->prev;
    }
    t->next = NULL;
    t->prev = NULL;
}
/* Insert before the first task of lower priority (FIFO among equals). */
void tl_insert_prio(arc_tlist_t *l, arc_task_t *t)
{
    arc_task_t *p = l->head;
    while (p != NULL && p->prio >= t->prio) {
        p = p->next;
    }
    if (p == NULL) {
        tl_push_tail(l, t);
        return;
    }
    t->next = p;
    t->prev = p->prev;
    if (p->prev != NULL) {
        p->prev->next = t;
    } else {
        l->head = t;
    }
    p->prev = t;
}
static void ready_push(arc_task_t *t)
{
    t->state = TS_READY;
    tl_push_tail(&g_ready[t->prio], t);
    g_ready_bits |= 1u << t->prio;
}
static void ready_remove(arc_task_t *t)
{
    tl_remove(&g_ready[t->prio], t);
    if (g_ready[t->prio].head == NULL) {
        g_ready_bits &= ~(1u << t->prio);
    }
}
/* ---- delay list (sleepers and timed waits), sorted by wake tick, wrap-safe - --- */
static void delay_insert(arc_task_t *t)
{
    arc_task_t **pp = &g_delay_head;
    while (*pp != NULL && (int32_t)((*pp)->wake_tick - t->wake_tick) <= 0) {
        pp = &(*pp)->dnext;
    }
    t->dnext = *pp;
    *pp = t;
    t->in_delay = 1u;
}
static void delay_remove(arc_task_t *t)
{
    for (arc_task_t **pp = &g_delay_head; *pp != NULL; pp = &(*pp)->dnext) {
        if (*pp == t) {
            *pp = t->dnext;
            break;
        }
    }
    t->dnext = NULL;
    t->in_delay = 0u;
}
/* ---- stack protection ---- */
static void stack_init(arc_task_t *t, bool fill)
{
    uint32_t *w = (uint32_t *)(void *)t->stack_base;
    if (fill) {
        memset(t->stack_base, (int)STACK_FILL, t->stack_size);
    }
    for (uint32_t i = 0u; i < CANARY_WORDS; i++) {
        w[i] = CANARY_WORD;
    }
}
static void stack_check(const arc_task_t *t)
{
    const uint32_t *w = (const uint32_t *)(const void *)t->stack_base;
    for (uint32_t i = 0u; i < CANARY_WORDS; i++) {
        if (w[i] != CANARY_WORD) {
            arc_panic("stack overflow in task '%s'", t->name);
        }
    }
}
size_t arc_task_stack_used(const arc_task_t *t)
{
    size_t untouched = 0u;
    if (!t->owns_stack) {
        return 0u;                              /* boot stack is not pre-filled
*/
    }
    for (size_t i = CANARY_WORDS * 4u; i < t->stack_size && t->stack_base[i] == STACK_FILL; i++) {
        untouched++;
    }
    return t->stack_size - CANARY_WORDS * 4u - untouched;
}
/* ---- priority handling ---- */
void sched_set_eff_prio(arc_task_t *t, uint8_t prio)
{
    if (t->prio == prio) {
        return;
    }
    if (t->state == TS_READY) {
        ready_remove(t);
        t->prio = prio;
        if (t == g_cur) {
            tl_push_head(&g_ready[prio], t);     /* the running task stays at the head */
            g_ready_bits |= 1u << prio;
            t->state = TS_READY;
        } else {
            ready_push(t);
        }
    } else if (t->state == TS_WAIT && t->wait_list != NULL) {
        tl_remove(t->wait_list, t);
        t->prio = prio;
        tl_insert_prio(t->wait_list, t);
    } else {
        t->prio = prio;
    }
    g_need_resched = true;
}
/* ---- waking and blocking ---- */
void sched_wake(arc_task_t *t, uint8_t result)
{
    if (t->wait_list != NULL) {
        tl_remove(t->wait_list, t);
        t->wait_list = NULL;
    }
    if (t->in_delay != 0u) {
        delay_remove(t);
    }
    t->wait_result = result;
    t->wait_obj = NULL;
    t->wait_kind = WK_NONE;
    ready_push(t);
    g_need_resched = true;
}
arc_status_t sched_block(arc_tlist_t *list, void *obj, uint8_t kind, uint32_t timeout_ticks)
{
    arc_task_t *cur = g_cur;
    ready_remove(cur);
    cur->state = TS_WAIT;
    cur->wait_obj = obj;
    cur->wait_kind = kind;
    cur->wait_list = list;
    cur->wait_result = 0u;
    tl_insert_prio(list, cur);
    if (timeout_ticks != ARC_WAIT_FOREVER) {
        cur->wake_tick = arc_tick_count32() + timeout_ticks;
        delay_insert(cur);
    }
    g_need_resched = true;
    yield_now();
    return (cur->wait_result == 0u) ? ARC_OK : ARC_E_TIMEOUT;
}
/* Switch now if the last change made a higher-priority task runnable. Task context only. */
void sched_preempt_point(void)
{
    if (g_started && !arc_in_isr() && g_need_resched) {
        yield_now();
    }
}
/* ---- tick and dispatch (interrupt context) ---- */
void arc_sched_tick(void)
{
    if (!g_started) {
        return;
    }
    uint32_t now = arc_tick_count32();
    while (g_delay_head != NULL && (int32_t)(now - g_delay_head->wake_tick) >= 0) {
        arc_task_t *t = g_delay_head;
        g_delay_head = t->dnext;
        t->dnext = NULL;
        t->in_delay = 0u;
        if (t->state == TS_SLEEP) {
            t->wait_result = 0u;
            ready_push(t);
            g_need_resched = true;
        } else if (t->state == TS_WAIT) {
            void *obj = t->wait_obj;
            uint8_t kind = t->wait_kind;
            sched_wake(t, 1u);                  /* timed out */
            if (kind == WK_MUTEX) {
                sync_on_wait_timeout((arc_mutex_t *)obj);
            }
        }
    }
    arc_task_t *cur = g_cur;
    if (cur->state == TS_READY) {
        if (cur->slice_left > 0u) {
            cur->slice_left--;
        }
        if (cur->slice_left == 0u) {
            cur->slice_left = ARC_SCHED_SLICE_TICKS;
            if (g_ready[cur->prio].head != g_ready[cur->prio].tail) {
                g_slice_expired = true;
                g_need_resched = true;
            }
        }
    }
}
uint32_t arc_sched_dispatch(void)
{
    if (!g_started || !g_need_resched) {
        return 0u;
    }
    g_need_resched = false;
    arc_task_t *cur = g_cur;
    if (g_slice_expired) {
        g_slice_expired = false;
        arc_tlist_t *l = &g_ready[cur->prio];
        if (cur->state == TS_READY && l->head == cur && l->tail != cur) {
            tl_remove(l, cur);                  /* rotate: give equal-priority peers a turn */
            tl_push_tail(l, cur);
        }
    }
    unsigned top = 31u - (unsigned)__builtin_clz(g_ready_bits);
    arc_task_t *next = g_ready[top].head;
    if (next == cur) {
        return 0u;
    }
    stack_check(cur);
    g_switches++;
    g_cur = next;
    arc_cur_frame = &next->frame;
    next->slice_left = ARC_SCHED_SLICE_TICKS;
    arc_arch_spill_windows();                   /* outgoing task's call chain goes to its stack */
    return 1u;
}
uint32_t arc_syscall_dispatch(void)
{
    return arc_sched_dispatch();
}
/* ---- tasks ---- */
static void task_trampoline(arc_task_fn_t fn, void *arg)
{
    fn(arg);
    arc_task_exit();
}
arc_status_t arc_task_create(arc_task_t **out, const char *name, arc_task_fn_t fn, void *arg,
                             uint8_t prio, size_t stack_bytes)
{
    if (fn == NULL || prio >= ARC_PRIO_LEVELS || stack_bytes < ARC_MIN_STACK_BYTES) {
        return ARC_E_INVAL;
    }
    arc_task_t *t = arc_calloc(1u, sizeof(*t));
    uint8_t *stack = arc_malloc(stack_bytes + 16u);
    if (t == NULL || stack == NULL) {
        arc_free(t);
        arc_free(stack);
        return ARC_E_NOMEM;
    }
    t->name = (name != NULL) ? name : "task";
    t->raw_stack = stack;
    t->stack_base = (uint8_t *)(((uintptr_t)stack + 15u) & ~(uintptr_t)15u);
    t->stack_size = stack_bytes & ~(size_t)15u;
    t->owns_stack = true;
    t->fn = fn;
    t->arg = arg;
    t->prio = prio;
    t->base_prio = prio;
    t->slice_left = ARC_SCHED_SLICE_TICKS;
    stack_init(t, true);
    /*
     * Root frame. When the task's oldest window is spilled, the overflow handler reads a pointer
     * to its "extra save area" from the word 12 bytes below that window's stack pointer. Nothing
     * has run yet, so seed the whole area below the initial sp with a pointer into a reserved,
     * never-used block at the very top of the stack.
     */
    uintptr_t top = (uintptr_t)t->stack_base + t->stack_size;
    uintptr_t root_sp = top - ARC_ROOT_RESERVE;
    uint32_t reserve_ptr = (uint32_t)(top - 64u);
    for (uintptr_t a = root_sp - ARC_ROOT_SEED; a < root_sp; a += 4u) {
        *(uint32_t *)a = reserve_ptr;
    }
    t->frame.a[1] = (uint32_t)root_sp;
    t->frame.a[2] = (uint32_t)(uintptr_t)fn;
    t->frame.a[3] = (uint32_t)(uintptr_t)arg;
    t->frame.pc = (uint32_t)(uintptr_t)task_trampoline;
    t->frame.ps = ARC_PS_WOE | ARC_PS_UM;       /* interrupts enabled, windowed ABI */
    uint32_t ps = arc_arch_irq_save();
    ready_push(t);
    if (g_started && prio > g_cur->prio) {
        g_need_resched = true;
    }
    sched_preempt_point();
    arc_arch_irq_restore(ps);
    if (out != NULL) {
        *out = t;
    }
    return ARC_OK;
}
static void reap_zombies(void)
{
    for (;;) {
        uint32_t ps = arc_arch_irq_save();
        arc_task_t *t = g_zombies;
        if (t != NULL) {
            g_zombies = t->dnext;
        }
        arc_arch_irq_restore(ps);
        if (t == NULL) {
            return;
        }
        arc_free(t->raw_stack);
        arc_free(t);
    }
}
void arc_task_exit(void)
{
    uint32_t ps = arc_arch_irq_save();
    arc_task_t *cur = g_cur;
    (void)ps;
    ready_remove(cur);
    cur->state = TS_DEAD;
    cur->dnext = g_zombies;
    g_zombies = cur;
    g_need_resched = true;
    for (;;) {
        yield_now();
    }
}
static void idle_task(void *arg)
{
    (void)arg;
    for (;;) {
        reap_zombies();
        arc_arch_wait_for_interrupt();
    }
}
arc_status_t arc_sched_init(void)
{
    memset(&g_boot_task, 0, sizeof(g_boot_task));
    g_boot_task.name = "init";
    g_boot_task.prio = ARC_PRIO_NORMAL;
    g_boot_task.base_prio = ARC_PRIO_NORMAL;
    g_boot_task.stack_base = _arc_stack_bottom;
    g_boot_task.stack_size = (size_t)(_arc_stack_top - _arc_stack_bottom);
    g_boot_task.owns_stack = false;
    g_boot_task.slice_left = ARC_SCHED_SLICE_TICKS;
    stack_init(&g_boot_task, false);
    uint32_t ps = arc_arch_irq_save();
    g_cur = &g_boot_task;
    arc_cur_frame = &g_boot_task.frame;
    ready_push(&g_boot_task);
    arc_arch_irq_restore(ps);
    arc_status_t rc = arc_task_create(&g_idle_task, "idle", idle_task, NULL, ARC_PRIO_IDLE, 2048u);
    if (rc != ARC_OK) {
        return rc;
    }
    g_started = true;
    return ARC_OK;
}
void arc_task_yield(void)
{
    uint32_t ps = arc_arch_irq_save();
    arc_task_t *cur = g_cur;
    arc_tlist_t *l = &g_ready[cur->prio];
    if (l->head != l->tail) {
        g_slice_expired = true;
        g_need_resched = true;
        yield_now();
    }
    arc_arch_irq_restore(ps);
}
void arc_task_sleep_ticks(uint32_t ticks)
{
    if (ticks == 0u) {
        arc_task_yield();
        return;
    }
    uint32_t ps = arc_arch_irq_save();
    arc_task_t *cur = g_cur;
    ready_remove(cur);
    cur->state = TS_SLEEP;
    cur->wake_tick = arc_tick_count32() + ticks;
    delay_insert(cur);
    g_need_resched = true;
    yield_now();
    arc_arch_irq_restore(ps);
}
uint32_t arc_ms_to_ticks(uint32_t ms)
{
    uint64_t t = ((uint64_t)ms * arc_tick_hz() + 999u) / 1000u;
    return (ms != 0u && t == 0u) ? 1u : (uint32_t)t;
}
void arc_task_sleep_ms(uint32_t ms)
{
    arc_task_sleep_ticks(arc_ms_to_ticks(ms));
}
arc_task_t *arc_task_current(void) { return g_cur; }
const char *arc_task_name(const arc_task_t *t) { return t->name; }
uint8_t arc_task_priority(const arc_task_t *t) { return t->prio; }
uint32_t arc_sched_switch_count(void) { return g_switches; }
arc_status_t arc_task_set_priority(arc_task_t *t, uint8_t prio)
{
    if (t == NULL || prio >= ARC_PRIO_LEVELS) {
        return ARC_E_INVAL;
    }
    uint32_t ps = arc_arch_irq_save();
    uint8_t eff = prio;
    t->base_prio = prio;
    for (arc_mutex_t *m = t->held; m != NULL; m = m->next_held) {
        if (m->waiters.head != NULL && m->waiters.head->prio > eff) {
            eff = m->waiters.head->prio;
        }
    }
    sched_set_eff_prio(t, eff);
    sched_preempt_point();
    arc_arch_irq_restore(ps);
    return ARC_OK;
}
