/*
 * METRON scheduler core: ready queues, fixed-priority selection and
 * blocking/wake-up bookkeeping.
 *
 * Policy summary (see docs/scheduling-model.md):
 *   - higher numeric priority is more urgent;
 *   - equal priorities are FIFO, rotated on yield;
 *   - the idle task is implicit at priority 0 and never queued;
 *   - preemption happens when a higher-priority task becomes ready.
 */
#include <string.h>

#include "internal.h"

/* ---- ready queue ---------------------------------------------------- */

static void bitmap_set(mt_prio_t p)
{
    mt_k.rq_bitmap[p / 32] |= (uint32_t)1u << (p % 32);
}

static void bitmap_clear(mt_prio_t p)
{
    mt_k.rq_bitmap[p / 32] &= ~((uint32_t)1u << (p % 32));
}

void mt_rq_insert(struct mt_task *task)
{
    mt_prio_t p = task->priority;
    task->rq_next = NULL;
    task->rq_prev = mt_k.rq_tail[p];
    if (mt_k.rq_tail[p]) {
        mt_k.rq_tail[p]->rq_next = task;
    } else {
        mt_k.rq_head[p] = task;
    }
    mt_k.rq_tail[p] = task;
    mt_k.rq_len[p]++;
    bitmap_set(p);
}

void mt_rq_push_front(struct mt_task *task)
{
    mt_prio_t p = task->priority;
    task->rq_prev = NULL;
    task->rq_next = mt_k.rq_head[p];
    if (mt_k.rq_head[p]) {
        mt_k.rq_head[p]->rq_prev = task;
    } else {
        mt_k.rq_tail[p] = task;
    }
    mt_k.rq_head[p] = task;
    mt_k.rq_len[p]++;
    bitmap_set(p);
}

void mt_rq_remove(struct mt_task *task)
{
    mt_prio_t p = task->priority;
    if (task->rq_prev) {
        task->rq_prev->rq_next = task->rq_next;
    } else {
        mt_k.rq_head[p] = task->rq_next;
    }
    if (task->rq_next) {
        task->rq_next->rq_prev = task->rq_prev;
    } else {
        mt_k.rq_tail[p] = task->rq_prev;
    }
    task->rq_next = NULL;
    task->rq_prev = NULL;
    if (mt_k.rq_len[p] > 0) {
        mt_k.rq_len[p]--;
    }
    if (mt_k.rq_len[p] == 0) {
        bitmap_clear(p);
    }
}

struct mt_task *mt_rq_peek(void)
{
    mt_prio_t p = mt_rq_highest_priority();
    for (int w = (METRON_MAX_PRIORITIES + 31) / 32 - 1; w >= 0; w--) {
        if (mt_k.rq_bitmap[w]) {
            p = (mt_prio_t)(w * 32 + (31 - __builtin_clz(mt_k.rq_bitmap[w])));
            return mt_k.rq_head[p];
        }
    }
    return NULL;
}

bool mt_rq_empty(void)
{
    for (size_t i = 0; i < sizeof(mt_k.rq_bitmap) / sizeof(mt_k.rq_bitmap[0]); i++) {
        if (mt_k.rq_bitmap[i]) {
            return false;
        }
    }
    return true;
}

mt_prio_t mt_rq_highest_priority(void)
{
    for (int w = (METRON_MAX_PRIORITIES + 31) / 32 - 1; w >= 0; w--) {
        if (mt_k.rq_bitmap[w]) {
            return (mt_prio_t)(w * 32 + (31 - __builtin_clz(mt_k.rq_bitmap[w])));
        }
    }
    return 0;
}

uint32_t mt_rq_total(void)
{
    uint32_t total = 0;
    for (int p = 0; p < METRON_MAX_PRIORITIES; p++) {
        total += mt_k.rq_len[p];
    }
    return total;
}

/* ---- priority-ordered wait lists -------------------------------------- */

void mt_wl_insert(struct mt_task **head, struct mt_task **tail,
                  struct mt_task *task)
{
    task->wl_next = NULL;
    task->wl_prev = NULL;
    struct mt_task *pos = *head;
    while (pos && pos->priority >= task->priority) {
        pos = pos->wl_next;
    }
    if (!pos) {
        task->wl_prev = *tail;
        if (*tail) {
            (*tail)->wl_next = task;
        } else {
            *head = task;
        }
        *tail = task;
    } else {
        task->wl_next = pos;
        task->wl_prev = pos->wl_prev;
        if (pos->wl_prev) {
            pos->wl_prev->wl_next = task;
        } else {
            *head = task;
        }
        pos->wl_prev = task;
    }
}

void mt_wl_remove(struct mt_task **head, struct mt_task **tail,
                  struct mt_task *task)
{
    bool member = (*head == task) || task->wl_next || task->wl_prev;
    if (!member) {
        return;
    }
    if (task->wl_prev) {
        task->wl_prev->wl_next = task->wl_next;
    } else {
        *head = task->wl_next;
    }
    if (task->wl_next) {
        task->wl_next->wl_prev = task->wl_prev;
    } else {
        *tail = task->wl_prev;
    }
    task->wl_next = NULL;
    task->wl_prev = NULL;
}

struct mt_task *mt_wl_pop(struct mt_task **head, struct mt_task **tail)
{
    struct mt_task *t = *head;
    if (!t) {
        return NULL;
    }
    *head = t->wl_next;
    if (*head) {
        (*head)->wl_prev = NULL;
    } else {
        *tail = NULL;
    }
    t->wl_next = NULL;
    t->wl_prev = NULL;
    return t;
}

/* ---- scheduler core --------------------------------------------------- */

void mt_sched_init(void)
{
    memset(mt_k.rq_head, 0, sizeof(mt_k.rq_head));
    memset(mt_k.rq_tail, 0, sizeof(mt_k.rq_tail));
    memset(mt_k.rq_len, 0, sizeof(mt_k.rq_len));
    memset(mt_k.rq_bitmap, 0, sizeof(mt_k.rq_bitmap));
    mt_k.current = NULL;
    mt_k.need_resched = false;
    mt_k.rr_quantum = METRON_RR_QUANTUM_NS;
    memset(&mt_k.rr_timer, 0, sizeof(mt_k.rr_timer));
}

/* ---- round-robin quantum ----------------------------------------------- */

static void rr_expire(mt_timer_t *timer, void *arg);

void mt_sched_rr_update(void)
{
    struct mt_task *cur = mt_k.current;
    bool needed = mt_k.round_robin && mt_k.running && cur && cur != mt_k.idle &&
                  cur->state == MT_TASK_RUNNING &&
                  mt_k.rq_len[cur->priority] > 0;
    if (!needed) {
        if (mt_k.rr_timer.active) {
            mt_timer_kernel_cancel(&mt_k.rr_timer);
        }
        return;
    }
    if (!mt_k.rr_timer.active && mt_k.rr_quantum > 0) {
        mt_timer_kernel_start(&mt_k.rr_timer, mt_k.rr_quantum, 0,
                              rr_expire, NULL);
    }
}

static void rr_expire(mt_timer_t *timer, void *arg)
{
    (void)timer;
    (void)arg;
    struct mt_task *cur = mt_k.current;
    if (!cur || cur == mt_k.idle || cur->state != MT_TASK_RUNNING) {
        return;
    }
    if (mt_k.rq_len[cur->priority] == 0) {
        return;
    }
    /* Move the running task to the tail of its priority level and let the
     * scheduler pick the new head (equal priority does not otherwise
     * trigger preemption). */
    cur->state = MT_TASK_READY;
    mt_rq_insert(cur);
    mt_k.need_resched = true;
    mt_trace_event(MT_TRACE_TASK_READY, cur->id, 0);
}

struct mt_task *mt_sched_next(void)
{
    struct mt_task *prev = mt_k.current;

    /* Supervise the outgoing task's stack at every scheduling point. */
    if (prev && prev != mt_k.idle && prev->state != MT_TASK_TERMINATED &&
        mt_stack_check_canary(prev->stack_base, prev->stack_size) != MT_OK) {
        mt_trace_event(MT_TRACE_STACK_OVERFLOW, prev->id, 0);
        mt_panic("stack overflow in task %d (%s)", prev->id, prev->name);
    }

    struct mt_task *next = mt_rq_peek();
    if (!next) {
        next = mt_k.idle;
    }
    if (next == prev && prev != NULL) {
        prev->state = MT_TASK_RUNNING;
        mt_k.need_resched = false;
        mt_sched_rr_update();
        return prev;
    }

    mt_time_t now = mt_clock_now();
    if (prev) {
        if (prev->state == MT_TASK_RUNNING) {
            mt_task_account_exec(prev);
            prev->state = MT_TASK_READY;
            if (prev != mt_k.idle) {
                mt_rq_insert(prev);
            }
        }
    }
    if (!next) {
        mt_panic("scheduler has no runnable task and no idle task");
    }
    mt_rq_remove(next);
    mt_trace_event(MT_TRACE_SWITCH, next->id, prev ? prev->id : 0xFF);
    mt_k.switches++;
    next->state = MT_TASK_RUNNING;
    next->stats.switches_in++;
    next->last_start = now;
    mt_k.current = next;
    mt_k.need_resched = false;
    mt_k.rr_quantum_used = 0;
    if (mt_k.rr_timer.active) {
        mt_timer_kernel_cancel(&mt_k.rr_timer);
    }
    mt_sched_rr_update();
    return next;
}

bool mt_sched_preemption_pending(void)
{
    if (mt_rq_empty()) {
        return false;
    }
    struct mt_task *cur = mt_k.current;
    if (!cur) {
        return true;
    }
    return mt_rq_highest_priority() > cur->priority;
}

void mt_task_account_exec(struct mt_task *task)
{
    if (!task || task == mt_k.idle) {
        return;
    }
    mt_time_t now = mt_clock_now();
    if (task->last_start && mt_time_reached(now, task->last_start)) {
        task->stats.exec_ns += now - task->last_start;
    }
    task->last_start = now;
}

mt_status_t mt_sched_block(mt_block_reason_t reason, mt_time_t timeout_ns,
                           void *wait_obj)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *cur = mt_k.current;
    if (!cur || cur == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_STATE;
    }
    if (mt_irq_in_interrupt()) {
        mt_panic("blocking call from interrupt context (task %d)", cur->id);
    }
    mt_task_account_exec(cur);
    cur->state = MT_TASK_BLOCKED;
    cur->block_reason = reason;
    cur->wait_obj = wait_obj;
    cur->wait_result = MT_ERR; /* pending */
    cur->wake_deadline = 0;

    if (timeout_ns > 0 && timeout_ns <= METRON_MAX_SLEEP_NS) {
        cur->wake_deadline = mt_clock_now() + timeout_ns;
        mt_timer_kernel_start(&cur->wait_timer, timeout_ns, 0,
                              mt_task_wait_timeout, cur);
        cur->wait_timer_armed = true;
    }

    mt_trace_event(MT_TRACE_TASK_BLOCK, cur->id, (uint16_t)reason);
    mt_arch_schedule();

    /* Resumed: the waker set wait_result before making us ready. */
    mt_irq_restore(key);
    return cur->wait_result;
}

void mt_task_wake(struct mt_task *task, mt_status_t result)
{
    if (!task) {
        return;
    }
    if (task->state != MT_TASK_BLOCKED && task->state != MT_TASK_SUSPENDED) {
        /* Already woken (e.g. duplicate release): ignore. */
        return;
    }
    if (task->wait_timer_armed) {
        mt_timer_kernel_cancel(&task->wait_timer);
        task->wait_timer_armed = false;
    }
    task->wait_result = result;
    task->block_reason = MT_BLOCK_NONE;
    task->wait_obj = NULL;
    task->wait_mutex = NULL;
    task->wake_deadline = 0;

    if (task->suspend_count > 0) {
        task->state = MT_TASK_SUSPENDED;
        return;
    }
    if (task == mt_k.idle) {
        task->state = MT_TASK_READY;
        return;
    }
    task->state = MT_TASK_READY;
    mt_rq_insert(task);
    mt_trace_event(MT_TRACE_TASK_UNBLOCK, task->id, 0);
    if (!mt_k.current || task->priority > mt_k.current->priority) {
        mt_k.need_resched = true;
    }
    mt_sched_rr_update();
}

void mt_task_release_locked(struct mt_task *task)
{
    if (!task || task->state == MT_TASK_UNUSED ||
        task->state == MT_TASK_TERMINATED || task->state == MT_TASK_SUSPENDED) {
        return;
    }
    task->stats.releases++;
    task->job_active = true;
    task->job_missed = false;
    if (task->deadline_ns) {
        task->abs_deadline = mt_clock_now() + task->deadline_ns;
        if (task->deadline_timer_armed) {
            mt_timer_kernel_cancel(&task->deadline_timer);
            task->deadline_timer_armed = false;
        }
        mt_timer_kernel_start(&task->deadline_timer, task->deadline_ns, 0,
                              mt_task_deadline_expired, task);
        task->deadline_timer_armed = true;
    }
    mt_trace_event(MT_TRACE_RELEASE, task->id, 0);
    if (task->state == MT_TASK_BLOCKED &&
        task->block_reason == MT_BLOCK_PERIOD) {
        mt_task_wake(task, MT_OK);
    } else {
        /* Count releases that arrive while the task is running or ready;
         * mt_task_wait_period() consumes them without blocking. */
        task->pending_releases++;
    }
}

void mt_sched_maybe_switch(void)
{
    /* Never switch from interrupt context, and never before the
     * scheduler has started: the trap/IRQ exit path performs the switch
     * after the handler has returned. */
    if (mt_k.need_resched && mt_k.running && mt_k.irq_nesting == 0) {
        mt_arch_schedule();
    }
}

void mt_sched_tick_locked(void)
{
    /* Round-robin is implemented with a one-shot quantum timer
     * (mt_sched_rr_update); this hook is kept for ports with a periodic
     * tick and performs no additional work. */
    (void)0;
}

/* ---- public scheduler API --------------------------------------------- */

void mt_sched_yield(void)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *cur = mt_k.current;
    if (cur && cur != mt_k.idle && cur->state == MT_TASK_RUNNING) {
        mt_task_account_exec(cur);
        cur->state = MT_TASK_READY;
        mt_rq_insert(cur);
        mt_k.yields++;
        mt_sched_rr_update();
    }
    mt_k.need_resched = true;
    mt_arch_schedule();
    mt_irq_restore(key);
}

uint32_t mt_sched_ready_count(void)
{
    return mt_rq_total();
}

void mt_sched_set_round_robin(bool enabled)
{
    mt_k.round_robin = enabled;
}

bool mt_sched_round_robin(void)
{
    return mt_k.round_robin;
}

void mt_sched_set_quantum(mt_time_t ns)
{
    uintptr_t key = mt_irq_save();
    mt_k.rr_quantum = ns;
    if (mt_k.rr_timer.active) {
        mt_timer_kernel_cancel(&mt_k.rr_timer);
    }
    mt_sched_rr_update();
    mt_irq_restore(key);
}

mt_time_t mt_sched_quantum(void)
{
    return mt_k.rr_quantum;
}
