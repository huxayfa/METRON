/*
 * Integration: sleeping tasks wake at exact virtual deadlines, in
 * deadline order, with the monotonic clock never going backwards.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static mt_time_t woke_1000, woke_3000, woke_5000;
static mt_time_t last_seen;
static int monotonic_violations;

static void note_time(void)
{
    mt_time_t now = mt_clock_now();
    if (now < last_seen) {
        monotonic_violations++;
    }
    last_seen = now;
}

static void sleeper(void *arg)
{
    mt_time_t d = (mt_time_t)(uintptr_t)arg;
    mt_delay(d);
    note_time();
    if (d == 1000) {
        woke_1000 = mt_clock_now();
    } else if (d == 3000) {
        woke_3000 = mt_clock_now();
    } else {
        woke_5000 = mt_clock_now();
    }
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    mt_tid_t a, b, c;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "s5",
                                                 .entry = sleeper,
                                                 .arg = (void *)(uintptr_t)5000,
                                                 .priority = 1 },
                            &a), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "s3",
                                                 .entry = sleeper,
                                                 .arg = (void *)(uintptr_t)3000,
                                                 .priority = 2 },
                            &b), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "s1",
                                                 .entry = sleeper,
                                                 .arg = (void *)(uintptr_t)1000,
                                                 .priority = 3 },
                            &c), MT_OK);
    mt_kernel_start();
    CHECK_EQ(woke_1000, 1000);
    CHECK_EQ(woke_3000, 3000);
    CHECK_EQ(woke_5000, 5000);
    CHECK_EQ(monotonic_violations, 0);
}

TEST_MAIN()
