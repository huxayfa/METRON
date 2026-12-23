/*
 * Failure test: monotonic clock wraparound.
 *
 * The virtual clock starts just below 2^64 ns. A 2000 ns sleep crosses
 * the wrap. Deadline comparisons use signed-difference arithmetic, so
 * the timer must still fire exactly 2000 ns later (at the wrapped
 * value), not immediately and not 2^64 ns later.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static mt_time_t woke_at;
static mt_time_t start;

static void sleeper(void *arg)
{
    (void)arg;
    start = mt_clock_now();
    mt_delay(2000);
    woke_at = mt_clock_now();
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_now(UINT64_MAX - 1000); /* 2000 ns later wraps to 999 */
    mt_tid_t t;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "wrap",
                                                 .entry = sleeper,
                                                 .priority = 1 },
                            &t), MT_OK);
    mt_kernel_start();
    CHECK_EQ(start, UINT64_MAX - 1000);
    CHECK_EQ(woke_at, 999);
    CHECK(mt_time_before(start, woke_at));
    CHECK(mt_time_reached(woke_at, start));
    CHECK_EQ(mt_task_state(t), MT_TASK_TERMINATED);

    /* A delay longer than the time range is rejected. */
    mt_sim_reset();
    mt_timer_t timer = { 0 };
    CHECK_EQ(mt_timer_start(&timer, METRON_MAX_SLEEP_NS + 1, 0, NULL, NULL),
             MT_ERR_INVAL);
}

TEST_MAIN()
