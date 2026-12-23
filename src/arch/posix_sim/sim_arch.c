/*
 * METRON host simulator port (POSIX ucontext).
 *
 * Real stack switches, virtual time, deterministic interrupt delivery.
 * See simulator/sim.h and docs/target-platform.md.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

#include "internal.h"
#include "sim.h"

#define SIM_MAX_EVENTS 64
#define SIM_NO_EVENT UINT64_MAX

typedef struct sim_event {
    mt_time_t time;
    uint64_t seq;
    int irq;
} sim_event_t;

static mt_time_t sim_now;
static mt_time_t sim_checkpoint_cost = 1000;
static mt_time_t sim_timer_deadline;
static sim_event_t sim_events[SIM_MAX_EVENTS];
static uint32_t sim_event_count;
static uint64_t sim_seq;
static int irq_depth;
static ucontext_t boot_ctx;
static bool boot_valid;
static jmp_buf *panic_jmp;
static int panic_status;
static uint64_t delivered_timer_irqs;
static uint64_t delivered_ext_irqs;

/* ---- helpers ---------------------------------------------------------- */

static mt_time_t next_event_time(void)
{
    mt_time_t next = SIM_NO_EVENT;
    bool have = false;
    if (sim_timer_deadline) {
        next = sim_timer_deadline;
        have = true;
    }
    if (sim_event_count) {
        next = have ? mt_time_min(next, sim_events[0].time) : sim_events[0].time;
    }
    return next;
}

static void events_insert(mt_time_t time, int irq)
{
    if (sim_event_count >= SIM_MAX_EVENTS) {
        mt_panic("simulator event queue full");
    }
    sim_event_t ev = { .time = time, .seq = sim_seq++, .irq = irq };
    uint32_t i = sim_event_count;
    while (i > 0 && (mt_time_before(ev.time, sim_events[i - 1].time) ||
                    (ev.time == sim_events[i - 1].time &&
                     ev.seq < sim_events[i - 1].seq))) {
        sim_events[i] = sim_events[i - 1];
        i--;
    }
    sim_events[i] = ev;
    sim_event_count++;
}

static void events_remove_first(void)
{
    if (sim_event_count == 0) {
        return;
    }
    memmove(&sim_events[0], &sim_events[1],
            (sim_event_count - 1) * sizeof(sim_event_t));
    sim_event_count--;
}

/* Deliver every event due at or before `sim_now`. */
static void deliver_due(void)
{
    for (;;) {
        mt_time_t next = next_event_time();
        if (next == SIM_NO_EVENT || !mt_time_reached(sim_now, next)) {
            return;
        }
        if (sim_timer_deadline && mt_time_reached(sim_now, sim_timer_deadline)) {
            sim_timer_deadline = 0; /* handler reprograms */
            delivered_timer_irqs++;
            irq_depth++;
            mt_irq_enter(MT_IRQ_TIMER);
            mt_timer_irq();
            mt_irq_exit();
            irq_depth--;
        } else if (sim_event_count &&
                   mt_time_reached(sim_now, sim_events[0].time)) {
            int irq = sim_events[0].irq;
            events_remove_first();
            delivered_ext_irqs++;
            irq_depth++;
            mt_irq_enter(irq);
            mt_irq_dispatch(irq);
            mt_irq_exit();
            irq_depth--;
        } else {
            return;
        }
        /* Non-nested interrupt model: no further interrupt is taken until
         * the scheduler has run after the ISR returns. */
        if (mt_k.need_resched) {
            return;
        }
    }
}

/* Advance at most one step: to the next event or to `target`. */
static void advance_step(mt_time_t target)
{
    if (irq_depth > 0) {
        /* Time is frozen inside critical sections in this model. */
        return;
    }
    mt_time_t next = next_event_time();
    mt_time_t step = target;
    if (next != SIM_NO_EVENT && mt_time_before(next, target)) {
        step = next;
    }
    if (mt_time_before(sim_now, step)) {
        sim_now = step;
    }
    deliver_due();
}

static bool advance_to(mt_time_t target)
{
    while (mt_time_before(sim_now, target)) {
        advance_step(target);
        if (mt_k.need_resched) {
            return false;
        }
    }
    return true;
}

/* ---- simulator API ----------------------------------------------------- */

void mt_sim_reset(void)
{
    sim_now = 0;
    sim_timer_deadline = 0;
    sim_event_count = 0;
    sim_seq = 0;
    irq_depth = 0;
    boot_valid = false;
    panic_jmp = NULL;
    panic_status = 0;
    delivered_timer_irqs = 0;
    delivered_ext_irqs = 0;
    memset(&boot_ctx, 0, sizeof(boot_ctx));
    /* Allow mt_kernel_init() to run again in the same process. */
    mt_k.initialized = false;
    mt_k.running = false;
    mt_kernel_init();
}

mt_time_t mt_sim_now(void)
{
    return sim_now;
}

void mt_sim_set_now(mt_time_t now)
{
    if (mt_k.running) {
        mt_panic("mt_sim_set_now while the kernel is running");
    }
    sim_now = now;
}

void mt_sim_set_checkpoint_cost(mt_time_t ns)
{
    sim_checkpoint_cost = ns;
}

mt_time_t mt_sim_checkpoint_cost(void)
{
    return sim_checkpoint_cost;
}

void mt_sim_checkpoint(void)
{
    mt_time_t target = sim_now + sim_checkpoint_cost;
    while (mt_time_before(sim_now, target)) {
        if (!advance_to(target)) {
            mt_arch_schedule();
        }
    }
}

mt_status_t mt_sim_inject_irq_at(mt_time_t time, int irq)
{
    if (irq < 0 || irq >= METRON_MAX_IRQS) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_arch_irq_save();
    if (mt_time_before(time, sim_now)) {
        time = sim_now;
    }
    events_insert(time, irq);
    mt_arch_irq_restore(key);
    return MT_OK;
}

uint32_t mt_sim_pending_events(void)
{
    return sim_event_count + (sim_timer_deadline ? 1u : 0u);
}

uint64_t mt_sim_delivered_timer_irqs(void) { return delivered_timer_irqs; }
uint64_t mt_sim_delivered_ext_irqs(void) { return delivered_ext_irqs; }

void mt_sim_set_panic_jmp(jmp_buf *jb)
{
    panic_jmp = jb;
}

int mt_sim_panic_status(void)
{
    return panic_status;
}

/* ---- arch interface ------------------------------------------------------ */

bool mt_arch_is_sim(void)
{
    return true;
}

void mt_arch_init(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
}

void mt_arch_putc(char c)
{
    putchar((unsigned char)c);
}

uintptr_t mt_arch_irq_save(void)
{
    uintptr_t key = irq_depth ? 1u : 0u;
    irq_depth++;
    return key;
}

void mt_arch_irq_restore(uintptr_t key)
{
    (void)key;
    if (irq_depth > 0) {
        irq_depth--;
    }
}

void mt_arch_irq_enable(void)
{
    irq_depth = 0;
}

void mt_arch_irq_disable(void)
{
    irq_depth++;
}

bool mt_arch_irq_enabled(void)
{
    return irq_depth == 0;
}

mt_time_t mt_arch_time_now(void)
{
    return sim_now;
}

void mt_arch_timer_set(mt_time_t deadline)
{
    sim_timer_deadline = deadline;
}

void mt_arch_timer_ack(void)
{
}

void mt_arch_timer_enable(void)
{
}

void mt_arch_idle(void)
{
    if (irq_depth > 0) {
        return;
    }
    if (mt_k.need_resched) {
        mt_arch_schedule();
        return;
    }
    mt_time_t next = next_event_time();
    if (next == SIM_NO_EVENT) {
        if (boot_valid) {
            boot_valid = false;
            struct mt_task *cur = mt_k.current;
            cur->sim_irq_depth = (uint32_t)irq_depth;
            swapcontext((ucontext_t *)cur->arch_ctx, &boot_ctx);
            /* If ever resumed, keep idling. */
        }
        return;
    }
    advance_to(next);
}

void mt_arch_checkpoint(void)
{
    mt_sim_checkpoint();
}

void mt_arch_raise_soft_irq(void)
{
    uintptr_t key = mt_arch_irq_save();
    events_insert(sim_now, MT_IRQ_SOFT);
    mt_arch_irq_restore(key);
}

void mt_arch_schedule(void)
{
    struct mt_task *prev = mt_k.current;
    if (!prev) {
        return;
    }
    struct mt_task *next = mt_sched_next();
    if (next == prev) {
        return;
    }
    prev->sim_irq_depth = (uint32_t)irq_depth;
    irq_depth = (int)next->sim_irq_depth;
    swapcontext((ucontext_t *)prev->arch_ctx, (ucontext_t *)next->arch_ctx);
}

static void task_trampoline(int tid)
{
    struct mt_task *t = mt_task_find(tid);
    if (!t) {
        mt_panic("simulator: task %d vanished", tid);
    }
    t->entry(t->arg);
    mt_task_exit();
}

void mt_arch_task_init(struct mt_task *task)
{
    ucontext_t *uc = (ucontext_t *)task->arch_ctx;
    if (sizeof(ucontext_t) > MT_ARCH_CTX_SIZE) {
        mt_panic("ucontext_t does not fit in TCB storage");
    }
    getcontext(uc);
    uc->uc_stack.ss_sp = task->stack_base;
    uc->uc_stack.ss_size = task->stack_size;
    uc->uc_link = NULL;
    makecontext(uc, (void (*)(void))task_trampoline, 1, task->id);
    task->sim_irq_depth = 0;
}

void mt_arch_start(struct mt_task *first)
{
    boot_valid = true;
    irq_depth = (int)first->sim_irq_depth;
    swapcontext(&boot_ctx, (ucontext_t *)first->arch_ctx);
    /* Reached when the idle task finds no pending events and returns
     * control to the boot context: the simulation is quiescent. */
}

void mt_arch_halt(int status)
{
    fflush(stdout);
    panic_status = status;
    if (panic_jmp) {
        longjmp(*panic_jmp, 1);
    }
    exit(status < 0 ? 1 : status);
}
