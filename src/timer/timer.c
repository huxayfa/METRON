/*
 * METRON timer subsystem and monotonic clock.
 *
 * Timers live in a deadline-sorted singly-linked list. This is
 * O(n) insertion but n is bounded by METRON_MAX_TIMERS plus a small
 * number of kernel timers; a heap would be the next step if the pool
 * grew much larger (documented in docs/timing-model.md).
 *
 * The hardware timer is programmed one-shot to the earliest deadline
 * (tickless). A periodic-tick mode exists only in the host simulator
 * for comparison experiments.
 */
#include "internal.h"

static mt_timer_stats_t timer_stats;
static uint32_t timer_next_id = 1;

mt_time_t mt_clock_now(void)
{
    return mt_arch_time_now();
}

/* ---- sorted list ------------------------------------------------------ */

void mt_timer_list_insert(mt_timer_t *timer)
{
    mt_timer_t **pp = &mt_k.timer_head;
    /* Stable ordering: equal deadlines expire in insertion order. */
    while (*pp && mt_time_before((*pp)->deadline, timer->deadline)) {
        pp = &(*pp)->next;
    }
    timer->next = *pp;
    *pp = timer;
}

void mt_timer_list_remove(mt_timer_t *timer)
{
    mt_timer_t **pp = &mt_k.timer_head;
    while (*pp && *pp != timer) {
        pp = &(*pp)->next;
    }
    if (*pp) {
        *pp = timer->next;
        timer->next = NULL;
    }
}

void mt_timer_reprogram(void)
{
    mt_time_t next = mt_k.timer_head ? mt_k.timer_head->deadline : 0;
    mt_arch_timer_set(next);
}

/* ---- start/cancel ------------------------------------------------------ */

static mt_status_t timer_start_common(mt_timer_t *timer, mt_time_t delay,
                                      mt_time_t period, mt_timer_fn_t fn,
                                      void *arg, bool in_kernel)
{
    if (!timer || !fn || delay > METRON_MAX_SLEEP_NS ||
        period > METRON_MAX_SLEEP_NS) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_arch_irq_save();

    if (!timer->active && !in_kernel && mt_k.user_timers >= METRON_MAX_TIMERS) {
        mt_arch_irq_restore(key);
        return MT_ERR_FULL;
    }
    if (timer->active) {
        mt_timer_list_remove(timer);
        timer->active = false;
        if (!timer->in_kernel && mt_k.user_timers > 0) {
            mt_k.user_timers--;
        }
    }
    timer->callback = fn;
    timer->arg = arg;
    timer->period = period;
    timer->deadline = mt_clock_now() + delay;
    timer->in_kernel = in_kernel;
    timer->id = timer_next_id++;
    timer->active = true;
    mt_timer_list_insert(timer);
    if (!in_kernel) {
        mt_k.user_timers++;
    }
    mt_k.timer_active++;
    mt_timer_reprogram();
    mt_arch_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_timer_start(mt_timer_t *timer, mt_time_t delay, mt_time_t period,
                           mt_timer_fn_t fn, void *arg)
{
    return timer_start_common(timer, delay, period, fn, arg, false);
}

/* Internal variant used for task-owned timers. */
void mt_timer_kernel_start(mt_timer_t *timer, mt_time_t delay, mt_time_t period,
                           mt_timer_fn_t fn, void *arg)
{
    timer_start_common(timer, delay, period, fn, arg, true);
}

mt_status_t mt_timer_cancel(mt_timer_t *timer)
{
    if (!timer) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_arch_irq_save();
    if (!timer->active) {
        mt_arch_irq_restore(key);
        return MT_OK;
    }
    mt_timer_list_remove(timer);
    timer->active = false;
    if (!timer->in_kernel && mt_k.user_timers > 0) {
        mt_k.user_timers--;
    }
    if (mt_k.timer_active > 0) {
        mt_k.timer_active--;
    }
    mt_timer_reprogram();
    mt_arch_irq_restore(key);
    return MT_OK;
}

void mt_timer_kernel_cancel(mt_timer_t *timer)
{
    mt_timer_cancel(timer);
}

bool mt_timer_active(const mt_timer_t *timer)
{
    return timer && timer->active;
}

mt_time_t mt_timer_deadline(const mt_timer_t *timer)
{
    return timer && timer->active ? timer->deadline : 0;
}

mt_time_t mt_timer_next_deadline(void)
{
    uintptr_t key = mt_arch_irq_save();
    mt_time_t d = mt_k.timer_head ? mt_k.timer_head->deadline : 0;
    mt_arch_irq_restore(key);
    return d;
}

uint32_t mt_timer_active_count(void)
{
    return mt_k.timer_active;
}

/* ---- interrupt service -------------------------------------------------- */

void mt_timer_irq(void)
{
    mt_k.in_timer_irq = true;
    mt_arch_timer_ack();
    mt_time_t now = mt_clock_now();

    if (mt_k.timer_head) {
        int64_t lateness = (int64_t)(now - mt_k.timer_head->deadline);
        timer_stats.irqs++;
        timer_stats.last_lateness = lateness;
        if (lateness > 0) {
            timer_stats.late_count++;
            if ((mt_time_t)lateness > timer_stats.max_lateness) {
                timer_stats.max_lateness = (mt_time_t)lateness;
            }
        }
    }

    while (mt_k.timer_head && mt_time_reached(now, mt_k.timer_head->deadline)) {
        mt_timer_t *t = mt_k.timer_head;
        mt_timer_list_remove(t);
        t->active = false;
        if (!t->in_kernel && mt_k.user_timers > 0) {
            mt_k.user_timers--;
        }
        if (mt_k.timer_active > 0) {
            mt_k.timer_active--;
        }
        mt_trace_event(MT_TRACE_TIMER_EXPIRE, 0xFF, (uint16_t)(t->id & 0xFFFF));

        if (t->period > 0) {
            /* Re-arm relative to the previous deadline, skipping whole
             * periods if the system fell behind, so a periodic timer
             * never bursts. Skipped periods are visible as lateness. */
            mt_time_t next = t->deadline + t->period;
            while (mt_time_reached(now, next)) {
                next += t->period;
            }
            t->deadline = next;
            t->active = true;
            mt_timer_list_insert(t);
            if (!t->in_kernel) {
                mt_k.user_timers++;
            }
            mt_k.timer_active++;
        }
        if (t->callback) {
            t->callback(t, t->arg);
        }
    }
    mt_timer_reprogram();
    mt_k.in_timer_irq = false;
}

void mt_timer_get_stats(mt_timer_stats_t *out)
{
    if (!out) {
        return;
    }
    uintptr_t key = mt_arch_irq_save();
    *out = timer_stats;
    mt_arch_irq_restore(key);
}

/* ---- task sleep ----------------------------------------------------------- */

mt_status_t mt_delay(mt_time_t ns)
{
    if (ns == 0) {
        mt_sched_yield();
        return MT_OK;
    }
    if (ns > METRON_MAX_SLEEP_NS) {
        return MT_ERR_INVAL;
    }
    mt_status_t r = mt_sched_block(MT_BLOCK_SLEEP, ns, NULL);
    /* A timeout is the normal wake-up for a sleep. */
    return r == MT_ERR_TIMEOUT ? MT_OK : r;
}

mt_status_t mt_sleep_until(mt_time_t deadline)
{
    mt_time_t now = mt_clock_now();
    if (mt_time_reached(now, deadline)) {
        return MT_OK;
    }
    return mt_delay(deadline - now);
}
