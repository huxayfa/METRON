/*
 * METRON scheduler API.
 *
 * Policy: preemptive fixed-priority. Higher numeric priority runs
 * first; equal priorities run FIFO, optionally round-robin with
 * METRON_RR_QUANTUM_NS. The idle task runs at priority 0.
 * See docs/scheduling-model.md.
 */
#ifndef METRON_SCHED_H
#define METRON_SCHED_H

#include "metron/task.h"
#include "metron/types.h"

/* Initialize scheduler state; called by mt_kernel_init(). */
void mt_sched_init(void);

/* Called by the port when a timer tick or other quantum boundary
 * occurs, to implement round-robin among equal priorities. */
void mt_sched_tick(void);

/* Give up the CPU voluntarily; stays runnable. */
void mt_sched_yield(void);

/* Number of ready tasks (excluding the caller if it is running). */
uint32_t mt_sched_ready_count(void);

/* Set/clear round-robin among equal priorities (default: on). */
void mt_sched_set_round_robin(bool enabled);
bool mt_sched_round_robin(void);

/* Round-robin time slice among equal-priority tasks (default from
 * METRON_RR_QUANTUM_NS; 0 disables time slicing, leaving rotation to
 * voluntary yields). */
void mt_sched_set_quantum(mt_time_t ns);
mt_time_t mt_sched_quantum(void);

#endif /* METRON_SCHED_H */
