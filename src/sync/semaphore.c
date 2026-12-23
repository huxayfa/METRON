/*
 * METRON counting semaphore.
 *
 * Tokens are handed directly to the highest-priority waiter; FIFO
 * within equal priorities. No priority inheritance: a low-priority
 * task holding the "resource" protected by a semaphore can be
 * preempted by any medium-priority task, which is real priority
 * inversion (deliberately kept for the inversion experiments).
 */
#include <string.h>

#include "internal.h"

mt_status_t mt_sem_init(mt_sem_t *s, const char *name, int32_t initial,
                        int32_t max)
{
    if (!s || initial < 0 || max <= 0 || initial > max) {
        return MT_ERR_INVAL;
    }
    memset(s, 0, sizeof(*s));
    s->name = name;
    s->count = initial;
    s->max_count = max;
    s->initialized = true;
    return MT_OK;
}

mt_status_t mt_sem_take(mt_sem_t *s, mt_time_t timeout)
{
    if (!s || !s->initialized) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    struct mt_task *cur = mt_k.current;
    if (!cur || cur == mt_k.idle) {
        mt_irq_restore(key);
        return MT_ERR_STATE;
    }
    mt_time_t abs_deadline = timeout ? mt_clock_now() + timeout : 0;

    for (;;) {
        if (s->count > 0 && s->wait_count == 0) {
            s->count--;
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
        mt_wl_insert(&s->wait_head, &s->wait_tail, cur);
        s->wait_count++;
        mt_status_t st = mt_sched_block(MT_BLOCK_SEMAPHORE, remaining, s);
        if (st == MT_OK) {
            /* A token was handed to us directly. */
            mt_irq_restore(key);
            return MT_OK;
        }
        if (st != MT_OK) {
            mt_irq_restore(key);
            return st;
        }
    }
}

mt_status_t mt_sem_give(mt_sem_t *s)
{
    if (!s || !s->initialized) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    struct mt_task *waiter = mt_wl_pop(&s->wait_head, &s->wait_tail);
    if (waiter) {
        s->wait_count--;
        mt_task_wake(waiter, MT_OK);
    } else {
        if (s->count >= s->max_count) {
            mt_irq_restore(key);
            return MT_ERR_FULL;
        }
        s->count++;
    }
    mt_sched_maybe_switch();
    mt_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_sem_trytake(mt_sem_t *s)
{
    if (!s || !s->initialized) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_irq_save();
    if (s->count > 0 && s->wait_count == 0) {
        s->count--;
        mt_irq_restore(key);
        return MT_OK;
    }
    mt_irq_restore(key);
    return MT_ERR_BUSY;
}

int32_t mt_sem_value(const mt_sem_t *s)
{
    return s ? s->count : 0;
}
