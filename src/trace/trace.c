/*
 * METRON tracing: bounded ring buffer with explicit overflow counting.
 *
 * Overhead per event: one IRQ save/restore pair, a timestamp read, and
 * a 16-byte store. When the ring is full the oldest event is
 * overwritten and the loss is counted in mt_trace_dropped() (and the
 * overwritten event is simply gone; the ring always contains the most
 * recent events).
 */
#include <string.h>

#include "internal.h"

static mt_trace_event_t ring[METRON_TRACE_SIZE];
static volatile uint32_t ring_head; /* next write index */
static volatile uint32_t ring_count;
static volatile bool trace_enabled;
static uint64_t trace_total;
static uint64_t trace_dropped;

static const char *const type_names[MT_TRACE_MAX] = {
    [MT_TRACE_NONE] = "none",
    [MT_TRACE_TASK_CREATE] = "task_create",
    [MT_TRACE_TASK_READY] = "task_ready",
    [MT_TRACE_TASK_RUN] = "task_run",
    [MT_TRACE_TASK_BLOCK] = "task_block",
    [MT_TRACE_TASK_UNBLOCK] = "task_unblock",
    [MT_TRACE_TASK_SUSPEND] = "task_suspend",
    [MT_TRACE_TASK_RESUME] = "task_resume",
    [MT_TRACE_TASK_TERMINATE] = "task_terminate",
    [MT_TRACE_SWITCH] = "switch",
    [MT_TRACE_IRQ_ENTER] = "irq_enter",
    [MT_TRACE_IRQ_EXIT] = "irq_exit",
    [MT_TRACE_TIMER_EXPIRE] = "timer_expire",
    [MT_TRACE_DEADLINE_MISS] = "deadline_miss",
    [MT_TRACE_MUTEX_BLOCK] = "mutex_block",
    [MT_TRACE_MUTEX_WAKE] = "mutex_wake",
    [MT_TRACE_PRIO_CHANGE] = "prio_change",
    [MT_TRACE_DEFER_ENQUEUE] = "defer_enqueue",
    [MT_TRACE_DEFER_EXEC] = "defer_exec",
    [MT_TRACE_DEFER_DROP] = "defer_drop",
    [MT_TRACE_STACK_WARN] = "stack_warn",
    [MT_TRACE_STACK_OVERFLOW] = "stack_overflow",
    [MT_TRACE_PANIC] = "panic",
    [MT_TRACE_RELEASE] = "release",
};

const char *mt_trace_type_name(mt_trace_type_t type)
{
    if ((unsigned)type >= MT_TRACE_MAX || !type_names[type]) {
        return "unknown";
    }
    return type_names[type];
}

void mt_trace_init(void)
{
    memset(ring, 0, sizeof(ring));
    ring_head = 0;
    ring_count = 0;
    trace_enabled = true;
    trace_total = 0;
    trace_dropped = 0;
}

void mt_trace_enable(bool enabled)
{
    trace_enabled = enabled;
}

bool mt_trace_enabled(void)
{
    return trace_enabled;
}

void mt_trace_event_at(mt_trace_type_t type, int task, uint16_t arg,
                       mt_time_t timestamp)
{
    if (!trace_enabled) {
        return;
    }
    uintptr_t key = mt_arch_irq_save();
    if (ring_count == METRON_TRACE_SIZE) {
        trace_dropped++;
    } else {
        ring_count++;
    }
    ring[ring_head].timestamp = timestamp;
    ring[ring_head].type = (uint8_t)type;
    ring[ring_head].task = (uint8_t)task;
    ring[ring_head].arg = arg;
    ring_head = (ring_head + 1) % METRON_TRACE_SIZE;
    trace_total++;
    mt_arch_irq_restore(key);
}

void mt_trace_event(mt_trace_type_t type, int task, uint16_t arg)
{
    if (!trace_enabled) {
        return;
    }
    mt_trace_event_at(type, task, arg, mt_clock_now());
}

size_t mt_trace_read(mt_trace_event_t *out, size_t max)
{
    if (!out) {
        return 0;
    }
    uintptr_t key = mt_arch_irq_save();
    uint32_t count = ring_count;
    uint32_t head = ring_head;
    size_t n = count < max ? count : max;
    uint32_t start = (head + METRON_TRACE_SIZE - count) % METRON_TRACE_SIZE;
    for (size_t i = 0; i < n; i++) {
        out[i] = ring[(start + i) % METRON_TRACE_SIZE];
    }
    mt_arch_irq_restore(key);
    return n;
}

uint64_t mt_trace_count(void)
{
    return trace_total;
}

uint64_t mt_trace_dropped(void)
{
    return trace_dropped;
}

/* ---- CSV export --------------------------------------------------------- */

static char *append_str(char *p, const char *end, const char *s)
{
    while (*s && p < end) {
        *p++ = *s++;
    }
    return p;
}

static char *append_uint(char *p, const char *end, uint64_t v)
{
    char tmp[24];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n > 0 && p < end) {
        *p++ = tmp[--n];
    }
    return p;
}

static void format_event(const mt_trace_event_t *ev, char *line, size_t len)
{
    char *p = line;
    const char *end = line + len - 1;
    p = append_uint(p, end, ev->timestamp);
    p = append_str(p, end, ",");
    p = append_str(p, end, mt_trace_type_name((mt_trace_type_t)ev->type));
    p = append_str(p, end, ",");
    if (ev->task == 0xFF) {
        p = append_str(p, end, "-");
    } else {
        p = append_uint(p, end, ev->task);
    }
    p = append_str(p, end, ",");
    p = append_uint(p, end, ev->arg);
    *p = '\0';
}

void mt_trace_dump_csv(void (*sink)(const char *line, void *ctx), void *ctx)
{
    if (!sink) {
        return;
    }
    sink("timestamp_ns,type,task,arg", ctx);
    mt_trace_event_t batch[16];
    size_t total = 0;
    uint32_t count = ring_count;
    for (;;) {
        size_t n;
        {
            uintptr_t key = mt_arch_irq_save();
            if (total >= count) {
                mt_arch_irq_restore(key);
                break;
            }
            uint32_t head = ring_head;
            uint32_t start = (head + METRON_TRACE_SIZE - count) % METRON_TRACE_SIZE;
            n = count - total;
            if (n > 16) {
                n = 16;
            }
            for (size_t i = 0; i < n; i++) {
                batch[i] = ring[(start + total + i) % METRON_TRACE_SIZE];
            }
            mt_arch_irq_restore(key);
        }
        for (size_t i = 0; i < n; i++) {
            char line[96];
            format_event(&batch[i], line, sizeof(line));
            sink(line, ctx);
        }
        total += n;
    }
}
