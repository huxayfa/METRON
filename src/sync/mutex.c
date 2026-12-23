/*
 * METRON mutex with optional priority inheritance.
 *
 * Ownership is handed directly from the releasing task to the
 * highest-priority waiter (no barging). Recursive acquisition by the
 * owner is supported (recursion counter). Priority inheritance boosts
 * the owner to the maximum priority among its waiters while it holds
 * the lock, and recomputes on every waiter arrival/departure.
 *
 * Limitation: deadlock between two tasks acquiring mutexes in
 * opposite orders is NOT detected (see docs/synchronization.md).
 */
#include <string.h>

#include "internal.h"

static void owned_push(struct mt_task *owner, mt_mutex_t *m)
{
    m->next_owned = owner->owned_mutexes;
    owner->owned_mutexes = m;
    owner->held_mutexes++;
}

static void owned_remove(struct mt_task *owner, mt_mutex_t *m)
{
    mt_mutex_t **pp = &owner->owned_mutexes;
    while (*pp && *pp != m) {
        pp = &(*pp)->next_owned;
    }
    if (*pp) {
        *pp = m->next_owned;
        m->next_owned = NULL;
        if (owner->held_mutexes > 0) {
            owner->held_mutexes--;
        }
    }
}

void mt_mutex_waiter_abandoned(struct mt_mutex *m)
{
    if (m && m->owner) {
        mt_task_recalc_priority(m->owner);
    }
}

mt_status_t mt_mutex_init(mt_mutex_t *m, const char *name, bool pi_enabled)
{
    if (!m) {
        return MT_ERR_INVAL;
    }
    memset(m, 0, sizeof(*m));
    m->name = name;
    m->pi_enabled = pi_enabled;
    m->initialized = true;
    return MT_OK;
}

static mt_status_t mutex_wait(mt_mutex_t *m, struct mt_task *cur,
                              mt_time_t remaining)
{
    mt_wl_insert(&m->wait_head, &m->wait_tail, cur);
    m->wait_count++;
    cur->wait_mutex = m;
    if (m->pi_enabled) {
        mt_task_recalc_priority(m->owner);
    }
    mt_trace_event(MT_TRACE_MUTEX_BLOCK, cur->id,
                   (uint16_t)(m->owner ? m->owner->id : 0xFF));
    mt_status_t st = mt_sched_block(MT_BLOCK_MUTEX, remaining, m);
    return st;
}

mt_status_t mt_mutex_lock(mt_mutex_t *m, mt_time_t timeout)
{
    if (!m || !m->initialized) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    struct mt_task *cur = mt_k.current;
    if (!cur || cur == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_STATE;
    }
    if (m->owner == cur) {
        m->recursion++;
        mt_irq_restore(key);
        return MT_OK;
    }
    mt_time_t abs_deadline = timeout ? mt_clock_now() + timeout : 0;

    while (m->owner) {
        if (abs_deadline && mt_time_reached(mt_clock_now(), abs_deadline)) {
            mt_irq_restore(key);
            return MT_ERR_TIMEOUT;
        }
        mt_time_t remaining = 0;
        if (abs_deadline) {
            mt_time_t now = mt_clock_now();
            remaining = abs_deadline - now;
            if (remaining == 0) {
                remaining = 1;
            }
        }
        mt_status_t st = mutex_wait(m, cur, remaining);
        if (st != MT_OK) {
            mt_irq_restore(key);
            return st;
        }
        /* Ownership was handed to us by the releaser. */
        if (m->owner == cur) {
            mt_irq_restore(key);
            return MT_OK;
        }
    }
    m->owner = cur;
    m->recursion = 1;
    owned_push(cur, m);
    mt_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_mutex_trylock(mt_mutex_t *m)
{
    if (!m || !m->initialized) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    struct mt_task *cur = mt_k.current;
    if (!cur || cur == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_STATE;
    }
    if (m->owner == cur) {
        m->recursion++;
        mt_irq_restore(key);
        return MT_OK;
    }
    if (m->owner) {
        mt_irq_restore(key);
        return MT_ERR_BUSY;
    }
    m->owner = cur;
    m->recursion = 1;
    owned_push(cur, m);
    mt_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_mutex_unlock(mt_mutex_t *m)
{
    if (!m || !m->initialized) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    struct mt_task *cur = mt_k.current;
    if (!m->owner || m->owner != cur) {
        mt_irq_restore(key);
        return MT_ERR_PERM;
    }
    if (m->recursion > 1) {
        m->recursion--;
        mt_irq_restore(key);
        return MT_OK;
    }
    struct mt_task *prev_owner = cur;
    owned_remove(cur, m);
    m->recursion = 0;

    struct mt_task *next = mt_wl_pop(&m->wait_head, &m->wait_tail);
    if (next) {
        if (m->wait_count > 0) {
            m->wait_count--;
        }
        next->wait_mutex = NULL;
        m->owner = next;
        m->recursion = 1;
        owned_push(next, m);
        mt_trace_event(MT_TRACE_MUTEX_WAKE, next->id, (uint16_t)prev_owner->id);
        mt_task_wake(next, MT_OK);
        /* Remaining waiters may outrank the new owner. */
        mt_task_recalc_priority(next);
    } else {
        m->owner = NULL;
    }
    /* Drop any inherited priority. */
    mt_task_recalc_priority(prev_owner);
    mt_sched_maybe_switch();
    mt_irq_restore(key);
    return MT_OK;
}

struct mt_task *mt_mutex_owner(const mt_mutex_t *m)
{
    return m ? m->owner : NULL;
}
