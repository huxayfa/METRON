/*
 * METRON kernel lifecycle, console formatting and fatal errors.
 */
#include <stdarg.h>
#include <string.h>

#include "internal.h"

mt_kernel_state_t mt_k = { 0 };

/* Dedicated idle stack; the idle task never blocks and only runs when
 * no other task is ready. */
static _Alignas(16) unsigned char idle_stack[METRON_IDLE_STACK_SIZE];

static void idle_main(void *arg);

/* ---- state names ---------------------------------------------------- */

const char *mt_task_state_name(mt_task_state_t state)
{
    switch (state) {
    case MT_TASK_UNUSED: return "unused";
    case MT_TASK_CREATED: return "created";
    case MT_TASK_READY: return "ready";
    case MT_TASK_RUNNING: return "running";
    case MT_TASK_BLOCKED: return "blocked";
    case MT_TASK_SUSPENDED: return "suspended";
    case MT_TASK_TERMINATED: return "terminated";
    default: return "?";
    }
}

const char *mt_block_reason_name(mt_block_reason_t reason)
{
    switch (reason) {
    case MT_BLOCK_NONE: return "none";
    case MT_BLOCK_SLEEP: return "sleep";
    case MT_BLOCK_MUTEX: return "mutex";
    case MT_BLOCK_SEMAPHORE: return "semaphore";
    case MT_BLOCK_EVENT: return "event";
    case MT_BLOCK_SUSPEND: return "suspend";
    case MT_BLOCK_JOIN: return "join";
    case MT_BLOCK_PERIOD: return "period";
    default: return "?";
    }
}

/* ---- console -------------------------------------------------------- */

void mt_putc(char c)
{
    mt_arch_putc(c);
}

void mt_puts(const char *s)
{
    while (*s) {
        mt_arch_putc(*s++);
    }
}

static void put_uint(uint64_t v, uint32_t base, bool upper, int min_width,
                     char pad)
{
    char buf[24];
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    int n = 0;
    int width = 0;
    uint64_t tmp = v;

    do {
        width++;
        tmp /= base;
    } while (tmp);
    while (width < min_width) {
        mt_putc(pad);
        width--;
    }
    if (v == 0) {
        mt_putc('0');
        return;
    }
    while (v) {
        buf[n++] = digits[v % base];
        v /= base;
    }
    while (n > 0) {
        mt_putc(buf[--n]);
    }
}

void mt_vprintf(const char *fmt, va_list ap)
{
    while (*fmt) {
        if (*fmt != '%') {
            mt_putc(*fmt++);
            continue;
        }
        fmt++;
        bool longarg = false;
        bool longlong = false;
        bool zero = false;
        int width = 0;
        if (*fmt == '0') {
            zero = true;
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        if (*fmt == 'l') {
            longarg = true;
            fmt++;
            if (*fmt == 'l') {
                longlong = true;
                fmt++;
            }
        }
        switch (*fmt) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            mt_puts(s ? s : "(null)");
            break;
        }
        case 'c':
            mt_putc((char)va_arg(ap, int));
            break;
        case 'd': {
            int64_t v = longlong ? va_arg(ap, long long)
                       : longarg ? va_arg(ap, long)
                                 : va_arg(ap, int);
            if (v < 0) {
                mt_putc('-');
                v = -v;
            }
            put_uint((uint64_t)v, 10, false, width, zero ? '0' : ' ');
            break;
        }
        case 'u': {
            uint64_t v = longlong ? va_arg(ap, unsigned long long)
                         : longarg ? va_arg(ap, unsigned long)
                                   : va_arg(ap, unsigned int);
            put_uint(v, 10, false, width, zero ? '0' : ' ');
            break;
        }
        case 'x': {
            uint64_t v = longlong ? va_arg(ap, unsigned long long)
                         : longarg ? va_arg(ap, unsigned long)
                                   : va_arg(ap, unsigned int);
            put_uint(v, 16, false, width, zero ? '0' : ' ');
            break;
        }
        case 'X': {
            uint64_t v = longlong ? va_arg(ap, unsigned long long)
                         : longarg ? va_arg(ap, unsigned long)
                                   : va_arg(ap, unsigned int);
            put_uint(v, 16, true, width, zero ? '0' : ' ');
            break;
        }
        case 'p': {
            uintptr_t v = (uintptr_t)va_arg(ap, void *);
            mt_puts("0x");
            put_uint(v, 16, false, 8, '0');
            break;
        }
        case '%':
            mt_putc('%');
            break;
        case '\0':
            return;
        default:
            mt_putc('?');
            break;
        }
        if (*fmt) {
            fmt++;
        }
    }
}

void mt_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    mt_vprintf(fmt, ap);
    va_end(ap);
}

/* ---- fatal error ------------------------------------------------------ */

void mt_panic(const char *fmt, ...)
{
    uintptr_t key = mt_arch_irq_save();
    (void)key;
    mt_puts("\n*** METRON PANIC: ");
    va_list ap;
    va_start(ap, fmt);
    mt_vprintf(fmt, ap);
    va_end(ap);
    mt_puts(" ***\n");
    if (mt_k.current) {
        mt_printf("current task: %d (%s) state=%s\n", mt_k.current->id,
                  mt_k.current->name,
                  mt_task_state_name(mt_k.current->state));
    }
    mt_trace_event(MT_TRACE_PANIC, MT_TRACE_TASK_ID(mt_k.current), 0);
    mt_arch_halt(-1);
}

/* ---- lifecycle -------------------------------------------------------- */

static void idle_main(void *arg)
{
    (void)arg;
    for (;;) {
        mt_arch_idle();
    }
}

static mt_status_t create_idle(void)
{
    struct mt_task *t = &mt_k.tasks[0];
    memset(t, 0, sizeof(*t));
    t->id = 0;
    strncpy(t->name, "idle", METRON_TASK_NAME_MAX - 1);
    t->state = MT_TASK_READY;
    t->priority = 0;
    t->base_priority = 0;
    t->entry = idle_main;
    t->arg = NULL;
    t->stack_base = idle_stack;
    t->stack_size = sizeof(idle_stack);
    mt_stack_prepare(idle_stack, sizeof(idle_stack));
    mt_arch_task_init(t);
    mt_k.idle = t;
    mt_k.task_count = 1;
    mt_k.next_id = 1;
    return MT_OK;
}

mt_status_t mt_kernel_init(void)
{
    if (mt_k.initialized) {
        return MT_ERR_STATE;
    }
    memset(&mt_k, 0, sizeof(mt_k));
    mt_k.round_robin = METRON_RR_QUANTUM_NS > 0;

    /* The port brings up console, time base and interrupt controller. */
    mt_arch_init();

    mt_mem_init();
    mt_trace_init();
    mt_deferred_init();
    mt_sched_init();
    if (create_idle() != MT_OK) {
        return MT_ERR_NOMEM;
    }
    mt_k.initialized = true;
    mt_k.running = false;
    mt_arch_irq_disable();
    return MT_OK;
}

void mt_kernel_start(void)
{
    if (!mt_k.initialized) {
        mt_panic("mt_kernel_start before mt_kernel_init");
    }
    mt_k.running = true;
    struct mt_task *first = mt_sched_next();
    mt_arch_start(first);
}

bool mt_kernel_running(void)
{
    return mt_k.running;
}

uint64_t mt_kernel_switch_count(void)
{
    return mt_k.switches;
}

uint64_t mt_kernel_preemption_count(void)
{
    return mt_k.preemptions;
}

uint64_t mt_kernel_deadline_miss_count(void)
{
    return mt_k.deadline_misses;
}
