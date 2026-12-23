/*
 * METRON execution tracing.
 *
 * A bounded ring buffer records timestamped events. Recording is a
 * fixed-cost write (interrupts briefly disabled); when the buffer is
 * full the oldest entry is overwritten and `dropped` counts the
 * overwritten entries, so loss is always visible. Events can be
 * exported as CSV through any character sink. See
 * docs/architecture.md and tools/trace_analyze.py.
 */
#ifndef METRON_TRACE_H
#define METRON_TRACE_H

#include "metron/config.h"
#include "metron/types.h"

typedef enum mt_trace_type {
    MT_TRACE_NONE = 0,
    MT_TRACE_TASK_CREATE,
    MT_TRACE_TASK_READY,
    MT_TRACE_TASK_RUN,
    MT_TRACE_TASK_BLOCK,
    MT_TRACE_TASK_UNBLOCK,
    MT_TRACE_TASK_SUSPEND,
    MT_TRACE_TASK_RESUME,
    MT_TRACE_TASK_TERMINATE,
    MT_TRACE_SWITCH,
    MT_TRACE_IRQ_ENTER,
    MT_TRACE_IRQ_EXIT,
    MT_TRACE_TIMER_EXPIRE,
    MT_TRACE_DEADLINE_MISS,
    MT_TRACE_MUTEX_BLOCK,
    MT_TRACE_MUTEX_WAKE,
    MT_TRACE_PRIO_CHANGE,
    MT_TRACE_DEFER_ENQUEUE,
    MT_TRACE_DEFER_EXEC,
    MT_TRACE_DEFER_DROP,
    MT_TRACE_STACK_WARN,
    MT_TRACE_STACK_OVERFLOW,
    MT_TRACE_PANIC,
    MT_TRACE_RELEASE,
    MT_TRACE_MAX
} mt_trace_type_t;

typedef struct mt_trace_event {
    mt_time_t timestamp; /* ns */
    uint8_t type;        /* mt_trace_type_t */
    uint8_t task;        /* task id or 0xFF */
    uint16_t arg;        /* type-specific payload */
} mt_trace_event_t;

void mt_trace_init(void);
void mt_trace_enable(bool enabled);
bool mt_trace_enabled(void);

/* Record an event. Cheap no-op when tracing is disabled. */
void mt_trace_event(mt_trace_type_t type, int task, uint16_t arg);

/* Record an event with an explicit timestamp (used by ports that
 * timestamp at interrupt entry). */
void mt_trace_event_at(mt_trace_type_t type, int task, uint16_t arg,
                       mt_time_t timestamp);

/* Read up to `max` events in chronological order from the ring.
 * Returns the number copied. */
size_t mt_trace_read(mt_trace_event_t *out, size_t max);

/* Total events recorded and events lost to ring overflow. */
uint64_t mt_trace_count(void);
uint64_t mt_trace_dropped(void);

/* Export all retained events as CSV through `sink`:
 * "timestamp_ns,type,task,arg" with a header line. */
void mt_trace_dump_csv(void (*sink)(const char *line, void *ctx), void *ctx);

/* Human-readable name for an event type. */
const char *mt_trace_type_name(mt_trace_type_t type);

#endif /* METRON_TRACE_H */
