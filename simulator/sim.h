/*
 * METRON host simulator control API.
 *
 * The simulator runs the same portable kernel as the target, but on a
 * single host thread with:
 *   - real stack switches (POSIX ucontext),
 *   - a virtual nanosecond clock advanced only at explicit checkpoints
 *     and while idle,
 *   - timer and external interrupts delivered exactly at their virtual
 *     deadline, in deterministic order.
 *
 * Consequences (documented in docs/target-platform.md):
 *   - results are SIMULATION results, not wall-clock measurements;
 *   - a busy task must call mt_sim_checkpoint() for time to advance
 *     and for pending interrupts to be delivered;
 *   - time does not advance inside kernel critical sections.
 *
 * Only available when the host port is built (METRON_SIM defined).
 */
#ifndef METRON_SIM_H
#define METRON_SIM_H

#include <setjmp.h>

#include "metron/types.h"

/* Re-initialize the kernel and the virtual clock. Must be called before
 * creating tasks for a new scenario. */
void mt_sim_reset(void);

/* Virtual time in nanoseconds. */
mt_time_t mt_sim_now(void);

/* Set the virtual clock. Only legal while no task is running (before
 * mt_kernel_start()); used for wraparound tests. */
void mt_sim_set_now(mt_time_t now);

/* Modeled execution cost of one checkpoint (default 1000 ns). The
 * cost stands in for a fixed amount of application work; it is a model
 * parameter, not a measurement. */
void mt_sim_set_checkpoint_cost(mt_time_t ns);
mt_time_t mt_sim_checkpoint_cost(void);

/* Advance virtual time by `cost` (default: the checkpoint cost),
 * deliver any interrupts that become due, and preempt if a higher
 * priority task became ready. Call from task code between work units. */
void mt_sim_checkpoint(void);

/* Queue an external interrupt at a virtual time. The IRQ handler must
 * already be registered with mt_irq_register(). Events at the same time
 * are delivered in injection order. */
mt_status_t mt_sim_inject_irq_at(mt_time_t time, int irq);

/* Number of pending injected events. */
uint32_t mt_sim_pending_events(void);

/* Counters. */
uint64_t mt_sim_delivered_timer_irqs(void);
uint64_t mt_sim_delivered_ext_irqs(void);

/* Install a jump target for mt_arch_halt() so failure tests can assert
 * on controlled kernel faults instead of exiting. */
void mt_sim_set_panic_jmp(jmp_buf *jb);

/* Status passed to the last intercepted halt. */
int mt_sim_panic_status(void);

#endif /* METRON_SIM_H */
