/*
 * METRON task management: static TCB pool, lifecycle, priorities,
 * deadline tracking and stack supervision.
 */
#include <string.h>

#include "internal.h"

/* One stack slot per task index. Index 0 is reserved for the idle
 * task, which uses its own stack in kernel.c. */
static _Alignas(16) unsigned char stack_slots[METRON_MAX_TASKS][METRON_TASK_STACK_SIZE];

void *mt_stack_slot(size_t slot)
{
    if (slot >= METRON_MAX_TASKS) {
        return NULL;
    }
    return stack_slots[slot];
}

size_t mt_stack_slot_size(void)
{
    return METRON_TASK_STACK_SIZE;
}

/* ---- lookup ------------------------------------------------------------ */

struct mt_task *mt_task_find(mt_tid_t tid)
{
    for (int i = 0; i < METRON_MAX_TASKS; i++) {
        struct mt_task *t = &mt_k.tasks[i];
        if (t->id == tid && t->state != MT_TASK_UNUSED &&
            t->state != MT_TASK_TERMINATED) {
            return t;
        }
    }
    return NULL;
}

struct mt_task *mt_task_self(void)
{
    return mt_k.current;
}

mt_tid_t mt_task_id(const mt_task_t *task)
{
    return task ? task->id : -1;
}

mt_task_t *mt_task_get(mt_tid_t tid)
{
    return mt_task_find(tid);
}

const char *mt_task_name(mt_tid_t tid)
{
    struct mt_task *t = mt_task_find(tid);
    return t ? t->name : "?";
}

mt_task_state_t mt_task_state(mt_tid_t tid)
{
    /* Reports TERMINATED as well, so tests can observe the full
     * lifecycle; other accessors only see live tasks. */
    for (int i = 0; i < METRON_MAX_TASKS; i++) {
        struct mt_task *t = &mt_k.tasks[i];
        if (t->id == tid && t->state != MT_TASK_UNUSED) {
            return t->state;
        }
    }
    return MT_TASK_UNUSED;
}

mt_prio_t mt_task_priority(mt_tid_t tid)
{
    struct mt_task *t = mt_task_find(tid);
    return t ? t->priority : 0;
}

/* ---- priority management ---------------------------------------------- */

static void change_effective_priority(struct mt_task *task, mt_prio_t p)
{
    if (task->priority == p || task->state == MT_TASK_UNUSED ||
        task->state == MT_TASK_TERMINATED) {
        return;
    }
    mt_prio_t old = task->priority;
    bool queued = (task->state == MT_TASK_READY);
    if (queued) {
        mt_rq_remove(task);
    }
    bool in_wait = task->wl_head &&
                   (*task->wl_head == task || task->wl_next || task->wl_prev);
    if (in_wait) {
        struct mt_task **h = task->wl_head;
        struct mt_task **tl = task->wl_tail;
        mt_wl_remove(h, tl, task);
        task->priority = p;
        mt_wl_insert(h, tl, task);
    } else {
        task->priority = p;
    }
    if (queued) {
        mt_rq_insert(task);
    }
    mt_trace_event(MT_TRACE_PRIO_CHANGE, task->id,
                   (uint16_t)((old << 8) | p));
    if (task == mt_k.current) {
        if (mt_sched_preemption_pending()) {
            mt_k.need_resched = true;
        }
    } else if (task->state == MT_TASK_READY &&
               (!mt_k.current || p > mt_k.current->priority)) {
        mt_k.need_resched = true;
    }
}

void mt_task_recalc_priority(struct mt_task *task)
{
    if (!task) {
        return;
    }
    mt_prio_t p = task->base_priority;
    for (struct mt_mutex *m = task->owned_mutexes; m; m = m->next_owned) {
        if (m->pi_enabled && m->wait_head && m->wait_head->priority > p) {
            p = m->wait_head->priority;
        }
    }
    change_effective_priority(task, p);
}

mt_status_t mt_task_set_priority(mt_tid_t tid, mt_prio_t prio)
{
    if (prio == 0 || prio >= METRON_MAX_PRIORITIES) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_task_find(tid);
    if (!t) {
        mt_irq_restore(key);
        return MT_ERR_INVAL;
    }
    t->base_priority = prio;
    mt_task_recalc_priority(t);
    mt_sched_maybe_switch();
    mt_irq_restore(key);
    return MT_OK;
}

/* ---- timers owned by tasks ----------------------------------------------- */

void mt_task_wait_timeout(mt_timer_t *timer, void *arg)
{
    (void)timer;
    struct mt_task *task = arg;
    task->wait_timer_armed = false;
    if (task->state != MT_TASK_BLOCKED) {
        return;
    }
    if (task->wl_head &&
        (*task->wl_head == task || task->wl_next || task->wl_prev)) {
        mt_wl_remove(task->wl_head, task->wl_tail, task);
    }
    if (task->wait_mutex) {
        struct mt_mutex *m = task->wait_mutex;
        task->wait_mutex = NULL;
        if (m->wait_count > 0) {
            m->wait_count--;
        }
        mt_mutex_waiter_abandoned(m);
    }
    mt_trace_event(MT_TRACE_TASK_UNBLOCK, task->id, 0);
    mt_task_wake(task, MT_ERR_TIMEOUT);
}

static void release_timer_cb(mt_timer_t *timer, void *arg)
{
    (void)timer;
    struct mt_task *task = arg;
    task->release_timer_armed = false;
    if (task->state == MT_TASK_UNUSED || task->state == MT_TASK_TERMINATED) {
        return;
    }
    if (task->job_active && !task->job_missed) {
        task->job_missed = true;
        task->stats.deadline_misses++;
        mt_k.deadline_misses++;
        mt_trace_event(MT_TRACE_DEADLINE_MISS, task->id, 0);
    }
    mt_task_release_locked(task);
    mt_timer_kernel_start(&task->release_timer, task->period, task->period,
                          release_timer_cb, task);
    task->release_timer_armed = true;
}
void mt_task_deadline_expired(mt_timer_t *timer, void *arg)
{
    (void)timer;
    struct mt_task *task = arg;
    task->deadline_timer_armed = false;
    if (task->state == MT_TASK_UNUSED || task->state == MT_TASK_TERMINATED) {
        return;
    }
    if (task->job_active && !task->job_missed &&
        mt_time_reached(mt_clock_now(), task->abs_deadline)) {
        task->job_missed = true;
        task->stats.deadline_misses++;
        mt_k.deadline_misses++;
        mt_trace_event(MT_TRACE_DEADLINE_MISS, task->id, 1);
    }
}

/* ---- lifecycle ------------------------------------------------------------ */

mt_status_t mt_task_create(const mt_task_params_t *params, mt_tid_t *out)
{
    if (!params || !params->entry || !out) {
        return MT_ERR_INVAL;
    }
    if (params->priority == 0 || params->priority >= METRON_MAX_PRIORITIES) {
        return MT_ERR_INVAL;
    }
    size_t stack_size = params->stack_size ? params->stack_size
                                          : METRON_TASK_STACK_SIZE;
    if (stack_size < METRON_STACK_MIN || stack_size > METRON_TASK_STACK_SIZE ||
        (stack_size & 15u) != 0) {
        return MT_ERR_INVAL;
    }
    if (params->deadline > params->period && params->period > 0) {
        return MT_ERR_INVAL; /* deadline must not exceed period */
    }

    uintptr_t key = mt_irq_save();
    struct mt_task *t = NULL;
    size_t slot = 0;
    for (size_t i = 1; i < METRON_MAX_TASKS; i++) {
        if (mt_k.tasks[i].state == MT_TASK_UNUSED ||
            mt_k.tasks[i].state == MT_TASK_TERMINATED) {
            t = &mt_k.tasks[i];
            slot = i;
            break;
        }
    }
    if (!t) {
        mt_irq_restore(key);
        return MT_ERR_NOMEM;
    }

    memset(t, 0, sizeof(*t));
    t->id = mt_k.next_id++;
    t->entry = params->entry;
    t->arg = params->arg;
    t->priority = params->priority;
    t->base_priority = params->priority;
    t->period = params->period;
    t->deadline_ns = params->deadline;
    t->last_start = mt_clock_now();
    const char *name = params->name ? params->name : "task";
    strncpy(t->name, name, METRON_TASK_NAME_MAX - 1);
    t->name[METRON_TASK_NAME_MAX - 1] = '\0';

    /* Use the top of the slot when a smaller stack is requested, so an
     * overflow still runs into the canary rather than another slot. */
    unsigned char *slot_base = stack_slots[slot];
    t->stack_base = slot_base + (METRON_TASK_STACK_SIZE - stack_size);
    t->stack_size = stack_size;
    mt_stack_prepare(t->stack_base, t->stack_size);

    mt_arch_task_init(t);
    t->state = MT_TASK_READY;
    mt_rq_insert(t);
    mt_sched_rr_update();
    mt_k.task_count++;
    mt_trace_event(MT_TRACE_TASK_CREATE, t->id, params->priority);

    if (params->period > 0) {
        t->job_active = true;
        t->abs_deadline = params->deadline
                              ? mt_clock_now() + params->deadline
                              : 0;
        mt_timer_kernel_start(&t->release_timer, params->period,
                              params->period, release_timer_cb, t);
        t->release_timer_armed = true;
        if (params->deadline) {
            mt_timer_kernel_start(&t->deadline_timer, params->deadline, 0,
                                  mt_task_deadline_expired, t);
            t->deadline_timer_armed = true;
        }
    }

    if (t->priority > (mt_k.current ? mt_k.current->priority : 0)) {
        mt_k.need_resched = true;
    }
    *out = t->id;
    mt_irq_restore(key);
    return MT_OK;
}

void mt_task_terminate_locked(struct mt_task *task)
{
    if (!task || task == mt_k.idle) {
        return; /* the idle task cannot be terminated */
    }
    if (task->held_mutexes > 0) {
        mt_panic("task %d (%s) terminated while holding %u mutex(es)",
                 task->id, task->name, (unsigned)task->held_mutexes);
    }
    if (task->wait_timer_armed) {
        mt_timer_kernel_cancel(&task->wait_timer);
        task->wait_timer_armed = false;
    }
    if (task->release_timer_armed) {
        mt_timer_kernel_cancel(&task->release_timer);
        task->release_timer_armed = false;
    }
    if (task->deadline_timer_armed) {
        mt_timer_kernel_cancel(&task->deadline_timer);
        task->deadline_timer_armed = false;
    }
    if (task->wl_head &&
        (*task->wl_head == task || task->wl_next || task->wl_prev)) {
        mt_wl_remove(task->wl_head, task->wl_tail, task);
    }
    if (task->state == MT_TASK_READY) {
        mt_rq_remove(task);
    }
    mt_trace_event(MT_TRACE_TASK_TERMINATE, task->id, 0);
    if (task == mt_k.current) {
        mt_task_account_exec(task);
    }
    task->state = MT_TASK_TERMINATED;
    task->job_active = false;
    if (mt_k.task_count > 0) {
        mt_k.task_count--;
    }
    if (task == mt_k.current) {
        mt_k.need_resched = true;
        mt_arch_schedule(); /* never returns to this task */
    }
}

mt_status_t mt_task_terminate(mt_tid_t tid)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_task_find(tid);
    if (!t || t == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_INVAL;
    }
    if (t->held_mutexes > 0) {
        mt_irq_restore(key);
        return MT_ERR_BUSY;
    }
    mt_task_terminate_locked(t);
    mt_irq_restore(key);
    return MT_OK;
}

void mt_task_exit(void)
{
    uintptr_t key = mt_irq_save();
    mt_task_terminate_locked(mt_k.current);
    (void)key;
    mt_panic("terminated task resumed");
}

mt_status_t mt_task_suspend(mt_tid_t tid)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_task_find(tid);
    if (!t || t == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_INVAL;
    }
    t->suspend_count++;
    mt_trace_event(MT_TRACE_TASK_SUSPEND, t->id, t->suspend_count);
    if (t->state == MT_TASK_READY) {
        mt_rq_remove(t);
        t->state = MT_TASK_SUSPENDED;
    } else if (t->state == MT_TASK_RUNNING && t == mt_k.current) {
        mt_task_account_exec(t);
        t->state = MT_TASK_SUSPENDED;
        mt_k.need_resched = true;
        mt_arch_schedule();
    }
    mt_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_task_resume(mt_tid_t tid)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_task_find(tid);
    if (!t || t == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_INVAL;
    }
    if (t->suspend_count == 0) {
        mt_irq_restore(key);
        return MT_ERR_STATE;
    }
    t->suspend_count--;
    mt_trace_event(MT_TRACE_TASK_RESUME, t->id, t->suspend_count);
    if (t->suspend_count == 0 && t->state == MT_TASK_SUSPENDED) {
        t->state = MT_TASK_READY;
        mt_rq_insert(t);
        if (!mt_k.current || t->priority > mt_k.current->priority) {
            mt_k.need_resched = true;
        }
    }
    mt_sched_maybe_switch();
    mt_irq_restore(key);
    return MT_OK;
}

/* ---- release and completion ------------------------------------------------ */

mt_status_t mt_task_release(mt_tid_t tid)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_task_find(tid);
    if (!t) {
        mt_irq_restore(key);
        return MT_ERR_INVAL;
    }
    mt_task_release_locked(t);
    mt_sched_maybe_switch();
    mt_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_task_job_complete(void)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_k.current;
    if (!t || t == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_STATE;
    }
    if (t->job_active && t->deadline_ns && !t->job_missed &&
        mt_time_reached(mt_clock_now(), t->abs_deadline)) {
        t->job_missed = true;
        t->stats.deadline_misses++;
        mt_k.deadline_misses++;
        mt_trace_event(MT_TRACE_DEADLINE_MISS, t->id, 2);
    }
    t->job_active = false;
    t->job_missed = false;
    if (t->deadline_timer_armed) {
        mt_timer_kernel_cancel(&t->deadline_timer);
        t->deadline_timer_armed = false;
    }
    mt_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_task_wait_period(void)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_k.current;
    if (!t || t == mt_k.idle || t->period == 0) {
        mt_irq_restore(key);
        return MT_ERR_STATE;
    }
    if (t->pending_releases > 0) {
        t->pending_releases--;
        mt_irq_restore(key);
        return MT_OK;
    }
    mt_status_t st = mt_sched_block(MT_BLOCK_PERIOD, 0, NULL);
    if (t->pending_releases > 0) {
        t->pending_releases--;
    }
    mt_irq_restore(key);
    return st == MT_OK ? MT_OK : st;
}

/* ---- statistics and stack supervision ----------------------------------- */

/* Includes terminated tasks whose slot has not been reused yet, so
 * post-mortem statistics remain readable. */
static struct mt_task *find_task_any(mt_tid_t tid)
{
    for (int i = 0; i < METRON_MAX_TASKS; i++) {
        struct mt_task *t = &mt_k.tasks[i];
        if (t->id == tid && t->state != MT_TASK_UNUSED) {
            return t;
        }
    }
    return NULL;
}

mt_status_t mt_task_get_stats(mt_tid_t tid, mt_task_stats_t *out)
{
    if (!out) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    struct mt_task *t = find_task_any(tid);
    if (!t) {
        mt_irq_restore(key);
        return MT_ERR_INVAL;
    }
    *out = t->stats;
    out->stack_high_water = (uint32_t)mt_stack_high_water(t->stack_base,
                                                         t->stack_size);
    mt_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_task_check_stack(mt_tid_t tid)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_task_find(tid);
    if (!t) {
        mt_irq_restore(key);
        return MT_ERR_INVAL;
    }
    mt_status_t st = mt_stack_check_canary(t->stack_base, t->stack_size);
    mt_irq_restore(key);
    if (st != MT_OK) {
        mt_trace_event(MT_TRACE_STACK_OVERFLOW, t->id, 0);
    }
    return st;
}

mt_status_t mt_task_stack_bounds(mt_tid_t tid, void **base, size_t *size)
{
    uintptr_t key = mt_irq_save();
    struct mt_task *t = mt_task_find(tid);
    if (!t || !base || !size) {
        mt_irq_restore(key);
        return MT_ERR_INVAL;
    }
    *base = t->stack_base;
    *size = t->stack_size;
    mt_irq_restore(key);
    return MT_OK;
}

void mt_task_check_all_stacks(void)
{
    for (int i = 1; i < METRON_MAX_TASKS; i++) {
        struct mt_task *t = &mt_k.tasks[i];
        if (t->state == MT_TASK_UNUSED || t->state == MT_TASK_TERMINATED) {
            continue;
        }
        if (mt_stack_check_canary(t->stack_base, t->stack_size) != MT_OK) {
            mt_trace_event(MT_TRACE_STACK_OVERFLOW, t->id, 0);
            mt_panic("stack overflow in task %d (%s)", t->id, t->name);
        }
    }
}
