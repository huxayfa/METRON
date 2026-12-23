/*
 * METRON core types and time arithmetic.
 *
 * Time is a 64-bit monotonic nanosecond counter. It is never
 * wall-clock time and never adjusted backwards. Deadlines may be up
 * to 2^63 ns (~292 years) in the future; comparisons use signed
 * difference arithmetic so that a counter wrap cannot invert an
 * ordering (see mt_time_reached()).
 */
#ifndef METRON_TYPES_H
#define METRON_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint64_t mt_time_t;
typedef int32_t mt_status_t;
typedef uint8_t mt_prio_t;
typedef int mt_tid_t;

/* Status codes. All are negative except MT_OK. */
#define MT_OK 0
#define MT_ERR (-1)
#define MT_ERR_INVAL (-2)
#define MT_ERR_NOMEM (-3)
#define MT_ERR_TIMEOUT (-4)
#define MT_ERR_BUSY (-5)
#define MT_ERR_DEADLOCK (-6)
#define MT_ERR_PERM (-7)
#define MT_ERR_FULL (-8)
#define MT_ERR_EMPTY (-9)
#define MT_ERR_STATE (-10)
#define MT_ERR_NOTSUP (-11)
#define MT_ERR_OVERFLOW (-12)

/*
 * True when `now` has reached or passed `deadline`.
 *
 * Wrap-safe for as long as the distance between the two values is
 * less than 2^63 ns, which the timer subsystem enforces by rejecting
 * deadlines further away than METRON_MAX_SLEEP_NS.
 */
static inline bool mt_time_reached(mt_time_t now, mt_time_t deadline)
{
    return (int64_t)(now - deadline) >= 0;
}

/* True when `a` is strictly earlier than `b` in wrap-safe order. */
static inline bool mt_time_before(mt_time_t a, mt_time_t b)
{
    return (int64_t)(a - b) < 0;
}

static inline mt_time_t mt_time_min(mt_time_t a, mt_time_t b)
{
    return mt_time_before(a, b) ? a : b;
}

/* Maximum delay the timer subsystem accepts (half the time range). */
#define METRON_MAX_SLEEP_NS (0x7FFFFFFFFFFFFFFFULL)

/* Task execution states. See docs/scheduling-model.md for the
 * legal transitions. */
typedef enum mt_task_state {
    MT_TASK_UNUSED = 0, /* TCB slot is free */
    MT_TASK_CREATED,    /* initialized, not yet admitted */
    MT_TASK_READY,      /* runnable, waiting for the CPU */
    MT_TASK_RUNNING,    /* currently executing */
    MT_TASK_BLOCKED,    /* waiting on an object or a timeout */
    MT_TASK_SUSPENDED,  /* administratively held */
    MT_TASK_TERMINATED  /* finished; TCB reclaimable */
} mt_task_state_t;

const char *mt_task_state_name(mt_task_state_t state);

/* Blocking reasons, recorded for tracing and diagnostics. */
typedef enum mt_block_reason {
    MT_BLOCK_NONE = 0,
    MT_BLOCK_SLEEP,
    MT_BLOCK_MUTEX,
    MT_BLOCK_SEMAPHORE,
    MT_BLOCK_EVENT,
    MT_BLOCK_SUSPEND,
    MT_BLOCK_JOIN,
    MT_BLOCK_PERIOD
} mt_block_reason_t;

const char *mt_block_reason_name(mt_block_reason_t reason);

#endif /* METRON_TYPES_H */
