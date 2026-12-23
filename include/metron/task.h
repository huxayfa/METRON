/*
 * METRON task management API.
 *
 * Tasks are statically pooled (METRON_MAX_TASKS) and each owns one
 * fixed-size stack slot (METRON_TASK_STACK_SIZE). There is no process
 * model, no address-space isolation and no user mode: every task runs
 * in the same privileged execution environment. See
 * docs/memory-model.md.
 */
#ifndef METRON_TASK_H
#define METRON_TASK_H

#include "metron/config.h"
#include "metron/types.h"

struct mt_task;
typedef struct mt_task mt_task_t;
typedef void (*mt_task_fn_t)(void *arg);

typedef struct mt_task_params {
    const char *name;     /* copied; may be NULL */
    mt_task_fn_t entry;   /* must not be NULL */
    void *arg;            /* passed to entry */
    mt_prio_t priority;   /* 1..METRON_MAX_PRIORITIES-1; 0 is idle */
    size_t stack_size;    /* 0 = full slot; else METRON_STACK_MIN..slot */
    mt_time_t period;     /* 0 = aperiodic */
    mt_time_t deadline;   /* relative deadline from release; 0 = none */
} mt_task_params_t;

/*
 * Create a task. On success the task is READY and *out receives its id.
 * Returns MT_ERR_INVAL for a bad configuration (NULL entry, invalid
 * priority, bad stack size, empty name), MT_ERR_NOMEM when the task or
 * stack pool is exhausted.
 */
mt_status_t mt_task_create(const mt_task_params_t *params, mt_tid_t *out);

/* Terminate a task (including self). A terminated task is reclaimed
 * lazily by the next mt_task_create(). */
mt_status_t mt_task_terminate(mt_tid_t tid);

/* Terminate the calling task. Never returns. */
void mt_task_exit(void) __attribute__((noreturn));

/* Suspend/resume: a suspended task never runs until resumed. */
mt_status_t mt_task_suspend(mt_tid_t tid);
mt_status_t mt_task_resume(mt_tid_t tid);

/* Change a task's base priority (priority inheritance uses the same
 * mechanism internally). */
mt_status_t mt_task_set_priority(mt_tid_t tid, mt_prio_t prio);

mt_task_state_t mt_task_state(mt_tid_t tid);
mt_prio_t mt_task_priority(mt_tid_t tid);
mt_tid_t mt_task_id(const mt_task_t *task);
const char *mt_task_name(mt_tid_t tid);
mt_task_t *mt_task_get(mt_tid_t tid);
mt_task_t *mt_task_self(void);

/* Mark the current periodic job complete; checks its deadline. */
mt_status_t mt_task_job_complete(void);

/* Block until the next periodic release of the current task. */
mt_status_t mt_task_wait_period(void);

/* Release a periodic/aperiodic task: make it READY if idle. */
mt_status_t mt_task_release(mt_tid_t tid);

/* Stack region of a task (lowest address and usable size), for
 * diagnostics and overflow tests. */
mt_status_t mt_task_stack_bounds(mt_tid_t tid, void **base, size_t *size);

/* Statistics (monotonic counters). */
typedef struct mt_task_stats {
    uint64_t releases;       /* times the task became ready from a release */
    uint64_t deadline_misses;
    uint64_t switches_in;    /* times scheduled on the CPU */
    uint64_t exec_ns;        /* accumulated execution time */
    uint32_t stack_high_water; /* bytes ever used, from fill-pattern scan */
} mt_task_stats_t;

mt_status_t mt_task_get_stats(mt_tid_t tid, mt_task_stats_t *out);

/* Verify stack canaries of a task; returns MT_ERR_OVERFLOW on damage. */
mt_status_t mt_task_check_stack(mt_tid_t tid);

/* Check every live task's stack canary; panics on overflow. */
void mt_task_check_all_stacks(void);

#endif /* METRON_TASK_H */
