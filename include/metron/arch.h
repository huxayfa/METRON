/*
 * METRON architecture/port interface.
 *
 * A port provides exactly these primitives. Portable kernel code
 * never touches target registers, the UART, or the timer device.
 *
 * Execution contexts (see docs/architecture.md):
 *   - task context:      ordinary kernel/task C code, may block
 *   - interrupt context: entered from the port's trap/IRQ path, must
 *                        not block or allocate
 *   - deferred context:  runs at interrupt exit, bounded work only
 */
#ifndef METRON_ARCH_H
#define METRON_ARCH_H

#include "metron/types.h"

struct mt_task;

/* ---- boot and console ---------------------------------------------- */

/* Initialize platform: console, timer, interrupt controller. */
void mt_arch_init(void);

/* Write one character to the debug console. */
void mt_arch_putc(char c);

/* Enter low-power idle until the next interrupt (or a no-op in sim). */
void mt_arch_idle(void);

/* Raise the port's software interrupt. On the RISC-V target this sets
 * the CLINT msip bit; the trap handler clears it and dispatches the
 * handler registered for MT_IRQ_SOFT. On the host it queues the same
 * interrupt for the next checkpoint. */
void mt_arch_raise_soft_irq(void);

/* Stop the machine. Negative status means failure. Never returns. */
void mt_arch_halt(int status) __attribute__((noreturn));

/* ---- critical sections and interrupts ------------------------------ */

/* Disable interrupts, returning an opaque key for restore. */
uintptr_t mt_arch_irq_save(void);

/* Restore the interrupt state saved by mt_arch_irq_save(). */
void mt_arch_irq_restore(uintptr_t key);

/* Unconditionally enable/disable maskable interrupts. */
void mt_arch_irq_enable(void);
void mt_arch_irq_disable(void);

/* True when called with interrupts enabled (outside a critical section). */
bool mt_arch_irq_enabled(void);

/* ---- time base ----------------------------------------------------- */

/* Current monotonic time in nanoseconds. Never goes backwards. */
mt_time_t mt_arch_time_now(void);

/*
 * Program the timer interrupt for an absolute nanosecond deadline.
 * deadline == 0 disarms the timer. The port must guarantee that the
 * interrupt fires no earlier than the deadline (spurious early
 * interrupts are tolerated by the timer subsystem, late ones are
 * measured as jitter).
 */
void mt_arch_timer_set(mt_time_t deadline);

/* Acknowledge/clear the timer interrupt source. */
void mt_arch_timer_ack(void);

/* Enable the timer interrupt at the interrupt controller. */
void mt_arch_timer_enable(void);

/* ---- scheduling mechanism ------------------------------------------ */

/*
 * Initialize port-specific context storage for a new task.
 * The task's TCB fields (entry, arg, stack) are already set.
 */
void mt_arch_task_init(struct mt_task *task);

/*
 * Perform a scheduling operation: save the caller's context and
 * resume the task chosen by the scheduler. Returns when the caller
 * is scheduled again (simulator), or never returns the usual way on
 * the target (the trap return resumes another task; the caller
 * resumes later through the saved trap frame).
 *
 * Must be called with interrupts disabled; the restored task's
 * interrupt state is restored by the port.
 */
void mt_arch_schedule(void);

/* Start the first task. On the target this never returns; on the host
 * simulator it returns when the system is quiescent (all tasks blocked
 * or terminated and no pending timer/IRQ events). */
void mt_arch_start(struct mt_task *first);

/* Optional execution checkpoint for busy loops. On the host simulator
 * it advances virtual time by the configured cost and delivers due
 * interrupts; on the target it is a compiler barrier. */
void mt_arch_checkpoint(void);

/* ---- simulation support (host port only) --------------------------- */

/* True when running on the deterministic host simulator. */
bool mt_arch_is_sim(void);

#endif /* METRON_ARCH_H */
