/*
 * Integration: event flags with ANY/ALL and clear semantics.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static mt_event_t ev;
static uint32_t seen;
static int wakes;

static void waiter_all(void *arg)
{
    (void)arg;
    uint32_t observed = 0;
    CHECK_EQ(mt_event_wait(&ev, 0x3, MT_EVENT_WAIT_ALL | MT_EVENT_CLEAR, 0,
                           &observed), MT_OK);
    seen = observed;
    wakes++;
    mt_task_exit();
}

static void setter(void *arg)
{
    (void)arg;
    mt_delay(500);
    mt_event_set(&ev, 0x1);
    mt_delay(500);
    mt_event_set(&ev, 0x2);
    mt_task_exit();
}

static mt_status_t timeout_result;
static mt_time_t timeout_wake;

static void waiter_timeout(void *arg)
{
    (void)arg;
    uint32_t observed = 0;
    timeout_result = mt_event_wait(&ev, 0x8, 0, 1000, &observed);
    timeout_wake = mt_clock_now();
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    CHECK_EQ(mt_event_init(&ev, "ev", 0), MT_OK);
    mt_tid_t w, s;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "wait",
                                                 .entry = waiter_all,
                                                 .priority = 2 },
                            &w), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "set",
                                                 .entry = setter,
                                                 .priority = 1 },
                            &s), MT_OK);
    mt_kernel_start();
    CHECK_EQ(wakes, 1);
    CHECK_EQ(seen & 0x3, 0x3);
    CHECK_EQ(mt_event_flags(&ev), 0); /* cleared by the waiter */

    /* Timeout with ANY on a flag that never arrives. */
    mt_sim_reset();
    CHECK_EQ(mt_event_init(&ev, "ev", 0), MT_OK);
    mt_tid_t t;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "wait",
                                                 .entry = waiter_timeout,
                                                 .priority = 2 },
                            &t), MT_OK);
    mt_kernel_start();
    CHECK_EQ(timeout_result, MT_ERR_TIMEOUT);
    CHECK_EQ(timeout_wake, 1000);
    CHECK_EQ(mt_task_state(t), MT_TASK_TERMINATED);
}

TEST_MAIN()
