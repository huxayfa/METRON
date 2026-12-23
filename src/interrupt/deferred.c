/*
 * METRON deferred work: a bounded FIFO of function/argument pairs
 * drained at interrupt exit.
 *
 * Semantics:
 *   - capacity METRON_DEFER_QUEUE_SIZE entries;
 *   - mt_defer() from interrupt or task context;
 *   - overflow is refused (MT_ERR_FULL), counted and traced, never
 *     silently dropped;
 *   - at most METRON_DEFER_DRAIN_BATCH items run per interrupt exit;
 *   - deferred functions run with interrupts disabled, must not block,
 *     and must be short. They may enqueue more work.
 */
#include "internal.h"

typedef struct mt_defer_item {
    mt_defer_fn_t fn;
    void *arg;
} mt_defer_item_t;

static mt_defer_item_t defer_queue[METRON_DEFER_QUEUE_SIZE];
static uint32_t defer_head;
static uint32_t defer_tail;
static uint32_t defer_count;
static uint64_t defer_enqueued;
static uint64_t defer_dropped;
static uint64_t defer_executed;

void mt_deferred_init(void)
{
    defer_head = 0;
    defer_tail = 0;
    defer_count = 0;
    defer_enqueued = 0;
    defer_dropped = 0;
    defer_executed = 0;
}

mt_status_t mt_defer(mt_defer_fn_t fn, void *arg)
{
    if (!fn) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_arch_irq_save();
    if (defer_count >= METRON_DEFER_QUEUE_SIZE) {
        defer_dropped++;
        mt_trace_event(MT_TRACE_DEFER_DROP, MT_TRACE_TASK_ID(mt_k.current), 0);
        mt_arch_irq_restore(key);
        return MT_ERR_FULL;
    }
    defer_queue[defer_tail].fn = fn;
    defer_queue[defer_tail].arg = arg;
    defer_tail = (defer_tail + 1) % METRON_DEFER_QUEUE_SIZE;
    defer_count++;
    defer_enqueued++;
    mt_trace_event(MT_TRACE_DEFER_ENQUEUE, MT_TRACE_TASK_ID(mt_k.current), 0);
    mt_arch_irq_restore(key);
    return MT_OK;
}

uint32_t mt_defer_drain(uint32_t max_items)
{
    uint32_t n = 0;
    while (defer_count > 0 && n < max_items) {
        mt_defer_item_t item = defer_queue[defer_head];
        defer_head = (defer_head + 1) % METRON_DEFER_QUEUE_SIZE;
        defer_count--;
        n++;
        defer_executed++;
        mt_trace_event(MT_TRACE_DEFER_EXEC, MT_TRACE_TASK_ID(mt_k.current), 0);
        item.fn(item.arg);
    }
    return n;
}

uint32_t mt_defer_pending(void)
{
    uintptr_t key = mt_arch_irq_save();
    uint32_t n = defer_count;
    mt_arch_irq_restore(key);
    return n;
}

uint64_t mt_defer_enqueued(void) { return defer_enqueued; }
uint64_t mt_defer_dropped(void) { return defer_dropped; }
uint64_t mt_defer_executed(void) { return defer_executed; }
