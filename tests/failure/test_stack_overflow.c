/*
 * Failure tests: stack overflow detection.
 *
 * (a) canary/high-water utilities on a plain buffer;
 * (b) a task deliberately destroys its canary; the scheduler must detect
 *     it at the next scheduling point and raise a controlled panic,
 *     intercepted here with longjmp.
 */
#include <setjmp.h>

#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static jmp_buf panic_jb;
static int panics;

static void vandal_task(void *arg)
{
    (void)arg;
    void *base = NULL;
    size_t size = 0;
    mt_tid_t self = mt_task_id(mt_task_self());
    CHECK_EQ(mt_task_stack_bounds(self, &base, &size), MT_OK);
    CHECK(base != NULL && size > 0);
    CHECK_EQ(mt_task_check_stack(self), MT_OK);
    ((volatile uint32_t *)base)[0] = 0; /* destroy the canary */
    mt_sched_yield();                  /* next scheduling point must panic */
    /* Not reached. */
    mt_task_exit();
}

static void run_tests(void)
{
    /* (a) utilities */
    static uint32_t buf[64];
    mt_stack_prepare(buf, sizeof(buf));
    CHECK_EQ(mt_stack_check_canary(buf, sizeof(buf)), MT_OK);
    CHECK_EQ(mt_stack_high_water(buf, sizeof(buf)), 0);
    buf[10] = 0x12345678; /* simulate use near the top? (word 10 of 64) */
    CHECK(mt_stack_high_water(buf, sizeof(buf)) > 0);
    buf[0] = 0;
    CHECK_EQ(mt_stack_check_canary(buf, sizeof(buf)), MT_ERR_OVERFLOW);

    /* (b) controlled kernel panic */
    mt_sim_reset();
    mt_sim_set_panic_jmp(&panic_jb);
    panics = 0;
    if (setjmp(panic_jb) == 0) {
        mt_tid_t t;
        CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "vandal",
                                                     .entry = vandal_task,
                                                     .priority = 2 },
                                &t), MT_OK);
        mt_kernel_start();
    } else {
        panics++;
    }
    CHECK_EQ(panics, 1);
    CHECK_EQ(mt_sim_panic_status(), -1);
}

TEST_MAIN()
