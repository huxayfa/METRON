/*
 * Integration: priority inheritance.
 *
 * Scenario (each iteration of run_case):
 *   low    (prio 1) holds a mutex, then sleeps 1000 ns while holding it
 *   high   (prio 3) wakes after 10 ns and blocks on the mutex
 *   medium (prio 2) busy-loops for 5 x 1000 ns
 *
 * Without PI, medium preempts low, so low cannot release the mutex until
 * medium finishes. With PI, low inherits priority 3 and releases the
 * mutex before medium completes. The test asserts the *ordering*:
 *   with PI:    low's release before medium's end marker
 *   without PI: low's release after medium's end marker
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static mt_mutex_t mtx;
static char order[64];
static int olen;
static mt_prio_t observed_low_prio;
static mt_tid_t low_tid;

static void record(char c)
{
    if (olen < (int)sizeof(order) - 1) {
        order[olen++] = c;
        order[olen] = '\0';
    }
}

static int position(char c)
{
    for (int i = 0; i < olen; i++) {
        if (order[i] == c) {
            return i;
        }
    }
    return -1;
}

static void low_task(void *arg)
{
    (void)arg;
    CHECK_EQ(mt_mutex_lock(&mtx, 0), MT_OK);
    record('L');
    mt_delay(1000);
    record('l'); /* release point */
    CHECK_EQ(mt_mutex_unlock(&mtx), MT_OK);
    mt_task_exit();
}

static void high_task(void *arg)
{
    (void)arg;
    mt_delay(10);
    CHECK_EQ(mt_mutex_lock(&mtx, 0), MT_OK);
    record('H');
    CHECK_EQ(mt_mutex_unlock(&mtx), MT_OK);
    mt_task_exit();
}

static void medium_task(void *arg)
{
    (void)arg;
    /* Start after the low task has taken the mutex and the high task
     * has blocked on it. */
    mt_delay(20);
    for (int i = 0; i < 5; i++) {
        if (i == 0) {
            observed_low_prio = mt_task_priority(low_tid);
        }
        record('m');
        mt_sim_checkpoint();
    }
    record('M');
    mt_task_exit();
}

static void run_case(bool pi, bool *release_before_medium_end)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    olen = 0;
    order[0] = '\0';
    observed_low_prio = 0;
    CHECK_EQ(mt_mutex_init(&mtx, "m", pi), MT_OK);
    mt_tid_t tid;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "low",
                                                 .entry = low_task,
                                                 .priority = 1 },
                            &low_tid), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "med",
                                                 .entry = medium_task,
                                                 .priority = 2 },
                            &tid), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "high",
                                                 .entry = high_task,
                                                 .priority = 3 },
                            &tid), MT_OK);
    mt_kernel_start();
    *release_before_medium_end = position('l') >= 0 &&
                                 position('M') >= 0 &&
                                 position('l') < position('M');
}

static void run_tests(void)
{
    bool before;
    run_case(true, &before);
    CHECK(before); /* PI: low inherits 3 and releases before medium ends */
    CHECK_EQ(observed_low_prio, 3); /* boosted while high waits */

    run_case(false, &before);
    CHECK(!before); /* no PI: medium starves low */
    CHECK_EQ(observed_low_prio, 1); /* unboosted */
}

TEST_MAIN()
