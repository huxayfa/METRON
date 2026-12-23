/*
 * METRON interrupt context management and handler registry.
 *
 * Policy: interrupts are non-nested. The port enters the trap with
 * machine interrupts disabled and does not re-enable them until the
 * return from the trap, so a handler always runs to completion without
 * being preempted by a second interrupt. This keeps interrupt-context
 * reasoning simple and latencies bounded; the cost is that a long
 * handler delays all other interrupts (documented in
 * docs/interrupt-model.md).
 */
#include "internal.h"

typedef struct mt_irq_slot {
    mt_irq_handler_t handler;
    void *arg;
    bool used;
} mt_irq_slot_t;

static mt_irq_slot_t irq_table[METRON_MAX_IRQS];

mt_status_t mt_irq_register(int irq, mt_irq_handler_t handler, void *arg)
{
    if (irq < 0 || irq >= METRON_MAX_IRQS || !handler) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_arch_irq_save();
    if (irq_table[irq].used) {
        mt_arch_irq_restore(key);
        return MT_ERR_BUSY;
    }
    irq_table[irq].handler = handler;
    irq_table[irq].arg = arg;
    irq_table[irq].used = true;
    mt_arch_irq_restore(key);
    return MT_OK;
}

mt_status_t mt_irq_unregister(int irq)
{
    if (irq < 0 || irq >= METRON_MAX_IRQS) {
        return MT_ERR_INVAL;
    }
    uintptr_t key = mt_arch_irq_save();
    if (!irq_table[irq].used) {
        mt_arch_irq_restore(key);
        return MT_ERR_INVAL;
    }
    irq_table[irq].used = false;
    irq_table[irq].handler = NULL;
    irq_table[irq].arg = NULL;
    mt_arch_irq_restore(key);
    return MT_OK;
}

void mt_irq_dispatch(int irq)
{
    if (irq < 0 || irq >= METRON_MAX_IRQS || !irq_table[irq].used) {
        return;
    }
    irq_table[irq].handler(irq_table[irq].arg);
}

/* ---- interrupt context -------------------------------------------------- */

void mt_irq_enter(int irq)
{
    mt_k.irq_nesting++;
    mt_trace_event(MT_TRACE_IRQ_ENTER, MT_TRACE_TASK_ID(mt_k.current),
                   (uint16_t)irq);
}

void mt_irq_exit(void)
{
    if (mt_k.irq_nesting == 0) {
        mt_panic("mt_irq_exit without matching enter");
    }
    mt_k.irq_nesting--;
    mt_trace_event(MT_TRACE_IRQ_EXIT, MT_TRACE_TASK_ID(mt_k.current), 0);
    if (mt_k.irq_nesting == 0) {
        /* Deferred work runs before returning to any task. It is
         * bounded per exit; leftovers run at the next interrupt exit. */
        mt_defer_drain(METRON_DEFER_DRAIN_BATCH);
        if (mt_sched_preemption_pending()) {
            mt_k.need_resched = true;
        }
    }
}

bool mt_irq_in_interrupt(void)
{
    return mt_k.irq_nesting > 0;
}

uint32_t mt_irq_nesting(void)
{
    return mt_k.irq_nesting;
}

/* ---- critical sections ----------------------------------------------- */

uintptr_t mt_irq_save(void)
{
    return mt_arch_irq_save();
}

void mt_irq_restore(uintptr_t key)
{
    mt_arch_irq_restore(key);
}
