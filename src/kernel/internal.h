/*
 * METRON internal kernel definitions shared by the portable kernel
 * modules. Not part of the public API; applications include
 * <metron/metron.h> instead.
 */
#ifndef METRON_INTERNAL_H
#define METRON_INTERNAL_H

#include <stdarg.h>

#include "metron/metron.h"

/* Storage embedded in each TCB for the port's saved context.
 * The host simulator stores a ucontext_t there; the RV32 port only
 * needs a saved stack pointer. */
#if defined(__riscv)
#define MT_ARCH_CTX_SIZE 8
#else
#define MT_ARCH_CTX_SIZE 4608
#endif

/* Interrupt numbers used by the kernel itself. Ports may register
 * board interrupts at higher numbers. */
#define MT_IRQ_TIMER 0
#define MT_IRQ_SOFT 1
#define MT_IRQ_EXTERNAL 2

struct mt_mutex;

struct mt_task {
    /* identity */
    int id;
    char name[METRON_TASK_NAME_MAX];
    mt_task_state_t state;

    /* priority: `priority` is the effective (possibly inherited)
     * priority; `base_priority` is what the user configured. */
    mt_prio_t priority;
    mt_prio_t base_priority;

    /* entry point and stack */
    mt_task_fn_t entry;
    void *arg;
    void *stack_base; /* lowest address */
    size_t stack_size;
    uintptr_t sp; /* port-saved stack pointer (target) */
    _Alignas(16) unsigned char arch_ctx[MT_ARCH_CTX_SIZE];
    uint32_t sim_irq_depth; /* host simulator: saved interrupt-disable depth */

    /* intrusive ready-queue links (one queue at a time) */
    struct mt_task *rq_next;
    struct mt_task *rq_prev;

    /* intrusive wait-list links (one wait list at a time) */
    struct mt_task *wl_next;
    struct mt_task *wl_prev;
    struct mt_task **wl_head; /* owning wait list, for timeout removal */
    struct mt_task **wl_tail;
    void *wait_obj; /* object being waited on, for diagnostics */
    mt_block_reason_t block_reason;
    mt_status_t wait_result;
    struct mt_mutex *wait_mutex; /* mutex being waited on (for PI) */

    /* mutexes currently owned (for priority inheritance) */
    struct mt_mutex *owned_mutexes;
    uint32_t held_mutexes;

    /* timeout / sleep machinery */
    mt_timer_t wait_timer;
    bool wait_timer_armed;
    mt_time_t wake_deadline; /* 0 = no timeout */

    /* periodic / deadline metadata */
    mt_time_t period;
    mt_time_t deadline_ns; /* relative deadline */
    mt_time_t abs_deadline;
    bool job_active;
    bool job_missed;
    uint32_t pending_releases;
    mt_timer_t release_timer;
    bool release_timer_armed;
    mt_timer_t deadline_timer;
    bool deadline_timer_armed;

    /* suspension: a blocked task can also be suspended */
    uint32_t suspend_count;

    /* statistics */
    mt_task_stats_t stats;
    mt_time_t last_start;
};

/* Kernel-wide state. Single core, single instance. */
typedef struct mt_kernel_state {
    bool initialized;
    volatile bool running;

    struct mt_task *current;
    struct mt_task *idle;

    struct mt_task tasks[METRON_MAX_TASKS];
    uint32_t task_count;
    int next_id;

    /* ready queues: one FIFO per priority */
    struct mt_task *rq_head[METRON_MAX_PRIORITIES];
    struct mt_task *rq_tail[METRON_MAX_PRIORITIES];
    uint32_t rq_len[METRON_MAX_PRIORITIES];
    uint32_t rq_bitmap[(METRON_MAX_PRIORITIES + 31) / 32];

    /* timer sorted list */
    mt_timer_t *timer_head;
    uint32_t timer_active;
    uint32_t user_timers;

    /* interrupt state */
    volatile uint32_t irq_nesting;
    volatile bool need_resched;
    volatile bool in_timer_irq;
    uint32_t rr_quantum_used;
    mt_time_t rr_quantum;
    mt_timer_t rr_timer;

    /* counters */
    uint64_t switches;
    uint64_t idle_ns;
    uint64_t preemptions;
    uint64_t yields;
    uint64_t deadline_misses;

    bool round_robin;
} mt_kernel_state_t;

extern mt_kernel_state_t mt_k;

/* ---- ready queue ---------------------------------------------------- */

void mt_rq_insert(struct mt_task *task);   /* at tail */
void mt_rq_push_front(struct mt_task *task);
void mt_rq_remove(struct mt_task *task);
struct mt_task *mt_rq_peek(void);
bool mt_rq_empty(void);
mt_prio_t mt_rq_highest_priority(void);
uint32_t mt_rq_total(void);

/* ---- wait lists (priority ordered, FIFO within priority) ------------- */

void mt_wl_insert(struct mt_task **head, struct mt_task **tail,
                  struct mt_task *task);
void mt_wl_remove(struct mt_task **head, struct mt_task **tail,
                  struct mt_task *task);
struct mt_task *mt_wl_pop(struct mt_task **head, struct mt_task **tail);

/* ---- scheduler core ------------------------------------------------- */

/* Select the next task to run and update all state. IRQs must be off.
 * Never returns NULL: falls back to the idle task. */
struct mt_task *mt_sched_next(void);

/* True when a ready task outranks the current one. */
bool mt_sched_preemption_pending(void);

/* Block the current task. timeout_ns 0 means no timeout. The result
 * is stored in the task and returned by this call when it wakes. */
mt_status_t mt_sched_block(mt_block_reason_t reason, mt_time_t timeout_ns,
                           void *wait_obj);

/* Make a task ready. IRQs must be off. */
void mt_task_wake(struct mt_task *task, mt_status_t result);

/* Release a periodic (or aperiodic) task: if not already active,
 * mark a new job and make it ready. IRQs must be off. */
void mt_task_release_locked(struct mt_task *task);

/* Charge elapsed CPU time to a running task and reset its start mark. */
void mt_task_account_exec(struct mt_task *task);

/* Called at kernel exit points to switch if needed. IRQs must be off. */
void mt_sched_maybe_switch(void);

/* Round-robin accounting on the timer tick. */
void mt_sched_tick_locked(void);

/* Arm/disarm the round-robin quantum timer for the running task. */
void mt_sched_rr_update(void);

/* ---- task internals -------------------------------------------------- */

struct mt_task *mt_task_find(mt_tid_t tid);
void mt_task_set_state(struct mt_task *task, mt_task_state_t state);
void mt_task_recalc_priority(struct mt_task *task);
void mt_task_terminate_locked(struct mt_task *task);
void mt_task_wait_timeout(mt_timer_t *timer, void *arg);
void mt_task_deadline_expired(mt_timer_t *timer, void *arg);
void mt_mutex_waiter_abandoned(struct mt_mutex *m);

/* ---- timer internals ------------------------------------------------- */

void mt_timer_list_insert(mt_timer_t *timer);
void mt_timer_list_remove(mt_timer_t *timer);
void mt_timer_reprogram(void);
void mt_timer_kernel_start(mt_timer_t *timer, mt_time_t delay,
                           mt_time_t period, mt_timer_fn_t fn, void *arg);
void mt_timer_kernel_cancel(mt_timer_t *timer);

/* ---- trace helpers --------------------------------------------------- */

#define MT_TRACE_TASK_ID(task) ((task) ? (task)->id : 0xFF)

/* ---- deferred work internals ------------------------------------------ */

void mt_deferred_init(void);

/* ---- console internals ------------------------------------------------ */

void mt_console_init(void);
void mt_vprintf(const char *fmt, va_list ap);

/* ---- memory internals -------------------------------------------------- */

void mt_stack_slots_init(void);

#endif /* METRON_INTERNAL_H */
