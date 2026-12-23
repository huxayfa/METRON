/*
 * Failure test: deferred-work queue saturation.
 *
 * A handler floods the queue. Overflow must be refused and counted,
 * never silently dropped; the accepted items must all execute.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static int executed;
static int refused;
static int accepted;

static void deferred_fn(void *arg)
{
    (void)arg;
    executed++;
}

static void flood_handler(void *arg)
{
    (void)arg;
    for (int i = 0; i < METRON_DEFER_QUEUE_SIZE + 10; i++) {
        if (mt_defer(deferred_fn, NULL) == MT_OK) {
            accepted++;
        } else {
            refused++;
        }
    }
}

static void worker(void *arg)
{
    (void)arg;
    mt_sim_checkpoint();
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    executed = refused = accepted = 0;
    CHECK_EQ(mt_irq_register(7, flood_handler, NULL), MT_OK);
    CHECK_EQ(mt_sim_inject_irq_at(1000, 7), MT_OK);
    mt_tid_t t;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "worker",
                                                 .entry = worker,
                                                 .priority = 1 },
                            &t), MT_OK);
    mt_kernel_start();
    CHECK_EQ(accepted, METRON_DEFER_QUEUE_SIZE);
    CHECK_EQ(refused, 10);
    CHECK_EQ(mt_defer_dropped(), 10);
    /* One bounded batch was drained at interrupt exit. */
    CHECK_EQ(executed, METRON_DEFER_DRAIN_BATCH);
    CHECK_EQ(mt_defer_pending(), METRON_DEFER_QUEUE_SIZE - METRON_DEFER_DRAIN_BATCH);

    /* Drain the rest from task context. */
    uintptr_t key = mt_irq_save();
    mt_defer_drain(1000);
    mt_irq_restore(key);
    CHECK_EQ(executed, METRON_DEFER_QUEUE_SIZE);
    CHECK_EQ(mt_defer_pending(), 0);
}

TEST_MAIN()
