/*
 * METRON synchronization primitives.
 *
 * All primitives are statically allocated by the caller. Waiting
 * tasks are woken in priority order (highest priority first, FIFO
 * within a priority). Mutexes support optional priority inheritance.
 * See docs/synchronization.md.
 */
#ifndef METRON_SYNC_H
#define METRON_SYNC_H

#include "metron/task.h"
#include "metron/types.h"

struct mt_mutex;
struct mt_sem;
struct mt_event;

/* ---- mutex --------------------------------------------------------- */

typedef struct mt_mutex {
    struct mt_task *owner;      /* NULL when free */
    struct mt_task *wait_head;  /* priority-ordered wait list */
    struct mt_task *wait_tail;
    uint32_t wait_count;
    uint32_t recursion;         /* recursive acquisitions by owner */
    bool pi_enabled;            /* priority inheritance */
    bool initialized;
    const char *name;
    struct mt_mutex *next_owned; /* owner's list of held mutexes */
} mt_mutex_t;

mt_status_t mt_mutex_init(mt_mutex_t *m, const char *name, bool pi_enabled);

/*
 * Acquire the mutex. timeout 0 means wait forever; otherwise the wait
 * is bounded and MT_ERR_TIMEOUT is returned on expiry.
 * A recursive acquisition by the owner increments the recursion count.
 * Returns MT_ERR_DEADLOCK when the caller would deadlock on a
 * non-recursive self-acquire (owner is the caller).
 */
mt_status_t mt_mutex_lock(mt_mutex_t *m, mt_time_t timeout);

mt_status_t mt_mutex_unlock(mt_mutex_t *m);

/* Non-blocking acquire: MT_ERR_BUSY when held. */
mt_status_t mt_mutex_trylock(mt_mutex_t *m);

struct mt_task *mt_mutex_owner(const mt_mutex_t *m);

/* ---- counting semaphore -------------------------------------------- */

typedef struct mt_sem {
    struct mt_task *wait_head;
    struct mt_task *wait_tail;
    uint32_t wait_count;
    int32_t count;
    int32_t max_count;
    bool initialized;
    const char *name;
} mt_sem_t;

mt_status_t mt_sem_init(mt_sem_t *s, const char *name, int32_t initial, int32_t max);

/* Take a token, blocking until one is available or the timeout
 * expires (timeout 0 = forever). */
mt_status_t mt_sem_take(mt_sem_t *s, mt_time_t timeout);

/* Give a token; MT_ERR_FULL when count is already max. Giving from
 * interrupt context is allowed and wakes the highest-priority waiter. */
mt_status_t mt_sem_give(mt_sem_t *s);

mt_status_t mt_sem_trytake(mt_sem_t *s);

int32_t mt_sem_value(const mt_sem_t *s);

/* ---- event flags ---------------------------------------------------- */

#define MT_EVENT_WAIT_ALL 0x1u
#define MT_EVENT_CLEAR 0x2u

typedef struct mt_event {
    struct mt_task *wait_head;
    struct mt_task *wait_tail;
    uint32_t wait_count;
    uint32_t flags;
    bool initialized;
    const char *name;
} mt_event_t;

mt_status_t mt_event_init(mt_event_t *e, const char *name, uint32_t initial);

/* Wait until (flags & mask) != 0 (ANY) or (flags & mask) == mask (ALL),
 * with optional clearing. timeout 0 = forever. */
mt_status_t mt_event_wait(mt_event_t *e, uint32_t mask, uint32_t options,
                          mt_time_t timeout, uint32_t *observed);

/* Set event bits; wakes waiters whose condition is satisfied.
 * Allowed from interrupt context. */
uint32_t mt_event_set(mt_event_t *e, uint32_t bits);

uint32_t mt_event_clear(mt_event_t *e, uint32_t bits);

uint32_t mt_event_flags(const mt_event_t *e);

#endif /* METRON_SYNC_H */
