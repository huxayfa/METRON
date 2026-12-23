/*
 * Integration: periodic releases, deadline tracking and overrun
 * accounting.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static int jobs_done;

static void periodic_ok(void *arg)
{
    (void)arg;
    for (int i = 0; i < 3; i++) {
        mt_sim_checkpoint(); /* one unit of work */
        CHECK_EQ(mt_task_job_complete(), MT_OK);
        jobs_done++;
        CHECK_EQ(mt_task_wait_period(), MT_OK);
    }
    mt_task_exit();
}

static void periodic_overrun(void *arg)
{
    (void)arg;
    /* Two checkpoints (2000 ns) exceed the 1000 ns deadline. */
    mt_sim_checkpoint();
    mt_sim_checkpoint();
    CHECK_EQ(mt_task_job_complete(), MT_OK);
    jobs_done++;
    CHECK_EQ(mt_task_wait_period(), MT_OK);
    mt_sim_checkpoint();
    mt_task_job_complete();
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    jobs_done = 0;
    mt_tid_t t;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "per",
                                                 .entry = periodic_ok,
                                                 .priority = 2,
                                                 .period = 5000,
                                                 .deadline = 4000 },
                            &t), MT_OK);
    mt_kernel_start();
    mt_task_stats_t st;
    CHECK_EQ(mt_task_get_stats(t, &st), MT_OK);
    CHECK_EQ(jobs_done, 3);
    CHECK_EQ(st.deadline_misses, 0);
    CHECK(st.releases >= 2);
    CHECK(st.switches_in >= 3);

    /* Deadline miss: work exceeds the relative deadline. */
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    jobs_done = 0;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "over",
                                                 .entry = periodic_overrun,
                                                 .priority = 2,
                                                 .period = 3000,
                                                 .deadline = 1000 },
                            &t), MT_OK);
    mt_kernel_start();
    CHECK_EQ(mt_task_get_stats(t, &st), MT_OK);
    CHECK(st.deadline_misses >= 1);

    /* Invalid configuration: deadline later than period. */
    mt_sim_reset();
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "bad",
                                                 .entry = periodic_ok,
                                                 .priority = 2,
                                                 .period = 1000,
                                                 .deadline = 2000 },
                            &t), MT_ERR_INVAL);
}

TEST_MAIN()
