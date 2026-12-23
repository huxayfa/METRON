/*
 * Integration: task lifecycle -- suspend/resume gating, termination,
 * and the refusal to terminate a task that holds a mutex.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static char order[64];
static int olen;
static mt_tid_t worker_id;
static mt_tid_t holder_id;
static mt_mutex_t mtx;
static mt_status_t busy_terminate_result;

static void record(char c)
{
    if (olen < (int)sizeof(order) - 1) {
        order[olen++] = c;
        order[olen] = '\0';
    }
}

static bool contains_between(char c, int from, int to)
{
    for (int i = from; i >= 0 && i < to && i < olen; i++) {
        if (order[i] == c) {
            return true;
        }
    }
    return false;
}

static void worker(void *arg)
{
    char c = (char)('A' + (char)(uintptr_t)arg);
    for (;;) {
        record(c);
        mt_sim_checkpoint();
    }
}

static void holder(void *arg)
{
    (void)arg;
    mt_mutex_lock(&mtx, 0);
    mt_delay(3000);
    mt_mutex_unlock(&mtx);
    mt_task_exit();
}

static void controller(void *arg)
{
    (void)arg;
    record('S');
    CHECK_EQ(mt_task_suspend(worker_id), MT_OK);
    mt_delay(1000); /* worker must not run while suspended */
    record('R');
    CHECK_EQ(mt_task_resume(worker_id), MT_OK);
    mt_delay(1000); /* worker runs now */
    record('T');
    CHECK_EQ(mt_task_terminate(worker_id), MT_OK);

    /* A task holding a mutex cannot be terminated. */
    busy_terminate_result = mt_task_terminate(holder_id);
    order[olen] = '\0';
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    olen = 0;
    order[0] = '\0';
    CHECK_EQ(mt_mutex_init(&mtx, "m", false), MT_OK);

    /* holder first so it runs before the controller's busy-terminate. */
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "holder",
                                                 .entry = holder,
                                                 .priority = 3 },
                            &holder_id), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "worker",
                                                 .entry = worker,
                                                 .arg = (void *)(uintptr_t)0,
                                                 .priority = 1 },
                            &worker_id), MT_OK);
    mt_tid_t ctrl_id;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "ctrl",
                                                 .entry = controller,
                                                 .priority = 2 },
                            &ctrl_id), MT_OK);

    mt_kernel_start();

    int pos_s = -1;
    int pos_r = -1;
    int pos_t = -1;
    int pos_a = -1;
    for (int i = 0; i < olen; i++) {
        switch (order[i]) {
        case 'S': pos_s = i; break;
        case 'R': pos_r = i; break;
        case 'T': pos_t = i; break;
        case 'A': pos_a = pos_a < 0 ? i : pos_a; break;
        default: break;
        }
    }
    CHECK(pos_s >= 0 && pos_r > pos_s && pos_t > pos_r);
    CHECK(!contains_between('A', pos_s, pos_r)); /* never ran while suspended */
    CHECK(pos_a > pos_r);                       /* ran after resume */
    CHECK_EQ(busy_terminate_result, MT_ERR_BUSY);
}

TEST_MAIN()
