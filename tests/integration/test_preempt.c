/*
 * Integration: fixed-priority preemption.
 *
 * A high-priority task sleeps; a low-priority task busy-loops with
 * modeled checkpoints. The timer wake-up must preempt the low task at
 * the exact virtual deadline.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static char order[64];
static int order_len;

static void record(char c)
{
    if (order_len < (int)sizeof(order) - 1) {
        order[order_len++] = c;
        order[order_len] = '\0';
    }
}

static void high_task(void *arg)
{
    (void)arg;
    record('h');
    mt_delay(3000);
    record('H');
    mt_task_exit();
}

static void low_task(void *arg)
{
    (void)arg;
    for (int i = 0; i < 8; i++) {
        record('l');
        mt_sim_checkpoint();
    }
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    mt_tid_t low, high;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "low",
                                                 .entry = low_task,
                                                 .priority = 1 },
                            &low), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "high",
                                                 .entry = high_task,
                                                 .priority = 2 },
                            &high), MT_OK);
    mt_kernel_start();
    /* high runs first, sleeps at t=0 with deadline 3000; low checkpoints
     * 1000 ns at a time; at t=3000 high preempts, then low finishes. */
    CHECK_STR(order, "hlllHlllll");
    CHECK_EQ(mt_task_state(low), MT_TASK_TERMINATED);
    CHECK_EQ(mt_task_state(high), MT_TASK_TERMINATED);
}

TEST_MAIN()
