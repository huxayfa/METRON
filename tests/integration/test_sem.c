/*
 * Integration: semaphore blocking and direct priority handoff.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static mt_sem_t sem;
static char order[32];
static int olen;

static void record(char c)
{
    if (olen < (int)sizeof(order) - 1) {
        order[olen++] = c;
        order[olen] = '\0';
    }
}

static void consumer(void *arg)
{
    (void)arg;
    for (int i = 0; i < 3; i++) {
        CHECK_EQ(mt_sem_take(&sem, 0), MT_OK);
        record('c');
    }
    mt_task_exit();
}

static void producer(void *arg)
{
    (void)arg;
    for (int i = 0; i < 3; i++) {
        record('p');
        CHECK_EQ(mt_sem_give(&sem), MT_OK);
    }
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    CHECK_EQ(mt_sem_init(&sem, "sem", 0, 4), MT_OK);
    mt_tid_t c, p;
    /* Consumer is higher priority, so it blocks first and every give
     * hands the token directly to it. */
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "cons",
                                                 .entry = consumer,
                                                 .priority = 2 },
                            &c), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "prod",
                                                 .entry = producer,
                                                 .priority = 1 },
                            &p), MT_OK);
    mt_kernel_start();
    CHECK_STR(order, "pcpcpc");
    CHECK_EQ(mt_sem_value(&sem), 0);
    CHECK_EQ(mt_task_state(c), MT_TASK_TERMINATED);

    /* Timeout while no token arrives. */
    mt_sim_reset();
    CHECK_EQ(mt_sem_init(&sem, "sem", 0, 4), MT_OK);
    mt_sim_set_checkpoint_cost(1000);
    mt_tid_t taker;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "taker",
                                                 .entry = consumer,
                                                 .priority = 2 },
                            &taker), MT_OK);
    mt_kernel_start();
    /* consumer waits forever: the simulator quiesces with it blocked */
    CHECK_EQ(mt_task_state(taker), MT_TASK_BLOCKED);
}

TEST_MAIN()
