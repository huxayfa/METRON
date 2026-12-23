/*
 * Unit: interrupt-state bookkeeping and handler registry (host port).
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static int handler_calls;

static void handler(void *arg)
{
    (void)arg;
    handler_calls++;
}

static void run_tests(void)
{
    mt_sim_reset();
    /* mt_kernel_init leaves interrupts disabled; enable them to model a
     * running task context. */
    mt_arch_irq_enable();

    /* Nested critical sections restore the exact previous state. */
    CHECK(mt_arch_irq_enabled());
    uintptr_t k1 = mt_irq_save();
    CHECK(!mt_arch_irq_enabled());
    uintptr_t k2 = mt_irq_save();
    CHECK(!mt_arch_irq_enabled());
    mt_irq_restore(k2);
    CHECK(!mt_arch_irq_enabled());
    mt_irq_restore(k1);
    CHECK(mt_arch_irq_enabled());

    /* Interrupt context nesting counter. */
    CHECK_EQ(mt_irq_nesting(), 0);
    mt_irq_enter(3);
    CHECK_EQ(mt_irq_nesting(), 1);
    CHECK(mt_irq_in_interrupt());
    mt_irq_enter(3);
    CHECK_EQ(mt_irq_nesting(), 2);
    mt_irq_exit();
    mt_irq_exit();
    CHECK_EQ(mt_irq_nesting(), 0);
    CHECK(!mt_irq_in_interrupt());

    /* Handler registry. */
    handler_calls = 0;
    CHECK_EQ(mt_irq_register(4, handler, NULL), MT_OK);
    CHECK_EQ(mt_irq_register(4, handler, NULL), MT_ERR_BUSY);
    CHECK_EQ(mt_irq_register(-1, handler, NULL), MT_ERR_INVAL);
    CHECK_EQ(mt_irq_register(4, NULL, NULL), MT_ERR_INVAL);
    mt_irq_dispatch(4);
    CHECK_EQ(handler_calls, 1);
    CHECK_EQ(mt_irq_unregister(4), MT_OK);
    CHECK_EQ(mt_irq_unregister(4), MT_ERR_INVAL);
    mt_irq_dispatch(4); /* unregistered: no-op */
    CHECK_EQ(handler_calls, 1);
}

TEST_MAIN()
