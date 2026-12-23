/*
 * METRON timer and monotonic clock API.
 *
 * Time is monotonic nanoseconds. Timer callbacks run in interrupt
 * context (or deferred context, if registered so) and must be short
 * and non-blocking. See docs/timing-model.md.
 */
#ifndef METRON_TIMER_H
#define METRON_TIMER_H

#include "metron/config.h"
#include "metron/types.h"

struct mt_timer;
typedef void (*mt_timer_fn_t)(struct mt_timer *timer, void *arg);

typedef struct mt_timer {
    struct mt_timer *next; /* intrusive sorted-list link */
    mt_time_t deadline;    /* absolute ns */
    mt_time_t period;      /* 0 = one-shot */
    mt_timer_fn_t callback;
    void *arg;
    bool active;
    bool in_kernel; /* allocated from the kernel pool, do not free */
    uint32_t id;
} mt_timer_t;

/* Current monotonic time in nanoseconds. */
mt_time_t mt_clock_now(void);

/*
 * Start (or restart) a timer. delay is relative; period 0 means
 * one-shot. fn runs in interrupt context when the timer expires.
 * Returns MT_ERR_INVAL for a NULL callback or a delay beyond
 * METRON_MAX_SLEEP_NS, MT_ERR_FULL when the timer pool is exhausted.
 */
mt_status_t mt_timer_start(mt_timer_t *timer, mt_time_t delay, mt_time_t period,
                           mt_timer_fn_t fn, void *arg);

/* Stop a timer. Safe on an inactive timer. */
mt_status_t mt_timer_cancel(mt_timer_t *timer);

/* True while the timer is armed. */
bool mt_timer_active(const mt_timer_t *timer);

/* Absolute deadline of an armed timer. */
mt_time_t mt_timer_deadline(const mt_timer_t *timer);

/* Sleep the calling task for at least `ns` nanoseconds.
 * Returns MT_ERR_TIMEOUT only if the sleep was cut short by termination. */
mt_status_t mt_delay(mt_time_t ns);

/* Sleep until an absolute deadline. */
mt_status_t mt_sleep_until(mt_time_t deadline);

/* Earliest armed deadline, or 0 when no timer is armed. */
mt_time_t mt_timer_next_deadline(void);

/* Number of currently armed timers. */
uint32_t mt_timer_active_count(void);

/* Timer interrupt service routine: expires due timers in deadline
 * order and reprograms the hardware timer. Called by the port. */
void mt_timer_irq(void);

/* Jitter statistics for the timer interrupt (ns, observed). */
typedef struct mt_timer_stats {
    uint64_t irqs;
    uint64_t late_count;
    mt_time_t max_lateness;
    int64_t last_lateness;
} mt_timer_stats_t;

void mt_timer_get_stats(mt_timer_stats_t *out);

#endif /* METRON_TIMER_H */
