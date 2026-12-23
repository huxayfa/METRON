/*
 * METRON event flags.
 *
 * A 32-bit flag word with ANY/ALL wait semantics and optional clear
 * on consumption. Setters wake every waiter; waiters re-evaluate their
 * condition and re-block if it is still false. The number of waiters
 * is bounded by METRON_MAX_TASKS, so the thundering herd is bounded by
 * construction (documented in docs/synchronization.md).
 */
#include <string.h>

#include "internal.h"

mt_status_t mt_event_init(mt_event_t *e, const char *name, uint32_t initial)
{
    if (!e) {
        return MT_ERR_INVAL;
    }
    memset(e, 0, sizeof(*e));
    e->name = name;
    e->flags = initial;
    e->initialized = true;
    return MT_OK;
}

mt_status_t mt_event_wait(mt_event_t *e, uint32_t mask, uint32_t options,
                          mt_time_t timeout, uint32_t *observed)
{
    if (!e || !e->initialized || mask == 0) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    struct mt_task *cur = mt_k.current;
    if (!cur || cur == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_STATE;
    }
    mt_time_t abs_deadline = timeout ? mt_clock_now() + timeout : 0;
    bool wait_all = (options & MT_EVENT_WAIT_ALL) != 0;

    for (;;) {
        uint32_t f = e->flags;
        bool satisfied = wait_all ? ((f & mask) == mask) : ((f & mask) != 0);
        if (satisfied) {
            if (options & MT_EVENT_CLEAR) {
                e->flags &= ~mask;
            }
            if (observed) {
                *observed = f;
            }
            mt_irq_restore(key);
            return MT_OK;
        }
        if (abs_deadline && mt_time_reached(mt_clock_now(), abs_deadline)) {
            mt_irq_restore(key);
            return MT_ERR_TIMEOUT;
        }
        mt_time_t remaining = 0;
        if (abs_deadline) {
            remaining = abs_deadline - mt_clock_now();
            if (remaining == 0) {
                remaining = 1;
            }
        }
        mt_wl_insert(&e->wait_head, &e->wait_tail, cur);
        e->wait_count++;
        mt_status_t st = mt_sched_block(MT_BLOCK_EVENT, remaining, e);
        if (st != MT_OK) {
            mt_irq_restore(key);
            return st;
        }
    }
}

uint32_t mt_event_set(mt_event_t *e, uint32_t bits)
{
    if (!e || !e->initialized) {
        return 0;
    }
    uintptr_t key = mt_irq_save();
    e->flags |= bits;
    struct mt_task *w;
    while ((w = mt_wl_pop(&e->wait_head, &e->wait_tail)) != NULL) {
        e->wait_count--;
        mt_task_wake(w, MT_OK);
    }
    mt_sched_maybe_switch();
    uint32_t f = e->flags;
    mt_irq_restore(key);
    return f;
}

uint32_t mt_event_clear(mt_event_t *e, uint32_t bits)
{
    if (!e || !e->initialized) {
        return 0;
    }
    uintptr_t key = mt_irq_save();
    e->flags &= ~bits;
    uint32_t f = e->flags;
    mt_irq_restore(key);
    return f;
}

uint32_t mt_event_flags(const mt_event_t *e)
{
    return e ? e->flags : 0;
}
