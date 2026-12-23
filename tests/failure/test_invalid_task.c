/*
 * Failure tests: invalid task configurations are rejected without
 * entering the scheduler, and the pools enforce their bounds.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static void nop_task(void *arg)
{
    (void)arg;
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_tid_t tid = -1;

    CHECK_EQ(mt_task_create(NULL, &tid), MT_ERR_INVAL);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .entry = NULL,
                                                 .priority = 1 },
                            &tid), MT_ERR_INVAL);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .entry = nop_task,
                                                 .priority = 0 },
                            &tid), MT_ERR_INVAL);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .entry = nop_task,
                                                 .priority = METRON_MAX_PRIORITIES },
                            &tid), MT_ERR_INVAL);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .entry = nop_task,
                                                 .priority = 1,
                                                 .stack_size = 64 },
                            &tid), MT_ERR_INVAL);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){
                                .entry = nop_task,
                                .priority = 1,
                                .stack_size = METRON_TASK_STACK_SIZE + 16 },
                            &tid), MT_ERR_INVAL);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .entry = nop_task,
                                                 .priority = 1 },
                            NULL), MT_ERR_INVAL);
    /* Nothing entered the ready queues. */
    CHECK_EQ(mt_sched_ready_count(), 0);

    /* Pool exhaustion: MAX_TASKS includes the idle task. */
    int created = 0;
    for (int i = 0; i < METRON_MAX_TASKS; i++) {
        mt_status_t st = mt_task_create(&(mt_task_params_t){
                                            .name = "fill",
                                            .entry = nop_task,
                                            .priority = 1 },
                                        &tid);
        if (st == MT_OK) {
            created++;
        } else {
            CHECK_EQ(st, MT_ERR_NOMEM);
            break;
        }
    }
    CHECK_EQ(created, METRON_MAX_TASKS - 1);

    /* Invalid synchronization usage. */
    mt_mutex_t m;
    CHECK_EQ(mt_mutex_init(&m, "m", true), MT_OK);
    CHECK_EQ(mt_mutex_unlock(&m), MT_ERR_PERM); /* not owner */
    CHECK_EQ(mt_mutex_lock(&m, 0), MT_ERR_STATE); /* main context is idle */
    mt_mutex_t uninit;
    memset(&uninit, 0, sizeof(uninit));
    CHECK_EQ(mt_mutex_lock(&uninit, 0), MT_ERR_INVAL);
    mt_sem_t s;
    CHECK_EQ(mt_sem_init(&s, "s", 5, 2), MT_ERR_INVAL);
    CHECK_EQ(mt_sem_init(&s, "s", 0, 2), MT_OK);
    CHECK_EQ(mt_sem_give(&s), MT_OK);
    CHECK_EQ(mt_sem_give(&s), MT_OK);
    CHECK_EQ(mt_sem_give(&s), MT_ERR_FULL);
}

TEST_MAIN()
