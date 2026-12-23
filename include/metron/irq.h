/*
 * METRON interrupt and deferred-work API.
 *
 * Interrupt handlers must be short, must not block, and must not
 * allocate. Non-urgent work is pushed to a bounded deferred queue and
 * drained at interrupt exit in bounded batches. Queue overflow is
 * counted and traced, never silently dropped. See
 * docs/interrupt-model.md.
 */
#ifndef METRON_IRQ_H
#define METRON_IRQ_H

#include "metron/config.h"
#include "metron/types.h"

typedef void (*mt_irq_handler_t)(void *arg);
typedef void (*mt_defer_fn_t)(void *arg);

/* Interrupt numbers reserved by the kernel. Ports register board
 * interrupts at higher numbers. */
#define MT_IRQ_TIMER 0
#define MT_IRQ_SOFT 1
#define MT_IRQ_EXTERNAL 2

/* Register a handler for an interrupt number. Handlers run in
 * interrupt context. Returns MT_ERR_FULL when all slots are used,
 * MT_ERR_INVAL for bad arguments, MT_ERR_BUSY for a duplicate IRQ. */
mt_status_t mt_irq_register(int irq, mt_irq_handler_t handler, void *arg);
mt_status_t mt_irq_unregister(int irq);

/* Dispatch a registered handler. Called by the port from its trap
 * path. Increments the nesting count. */
void mt_irq_dispatch(int irq);

/* Enter/exit interrupt context (nesting-aware). Every enter must be
 * paired with exactly one exit. Exit drains deferred work and may set
 * a pending reschedule. */
void mt_irq_enter(int irq);
void mt_irq_exit(void);

/* True in interrupt context (including nested). */
bool mt_irq_in_interrupt(void);

/* Nesting depth. */
uint32_t mt_irq_nesting(void);

/* ---- critical sections --------------------------------------------- */

/* Disable interrupts and return the previous state. Balanced. */
uintptr_t mt_irq_save(void);
void mt_irq_restore(uintptr_t key);

/* ---- deferred work ------------------------------------------------- */

/*
 * Queue a function to run at interrupt exit. Safe from task and
 * interrupt context. Returns MT_OK, or MT_ERR_FULL if the queue is
 * saturated (the item is not queued; the caller keeps ownership of
 * any resources it attached to the work item).
 */
mt_status_t mt_defer(mt_defer_fn_t fn, void *arg);

/* Drain up to `max_items` deferred items. Called by mt_irq_exit(). */
uint32_t mt_defer_drain(uint32_t max_items);

/* Queue depth and lifetime counters. */
uint32_t mt_defer_pending(void);
uint64_t mt_defer_enqueued(void);
uint64_t mt_defer_dropped(void);
uint64_t mt_defer_executed(void);

#endif /* METRON_IRQ_H */
