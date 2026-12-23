/*
 * Integration: deferred work runs at interrupt exit, never inside the
 * handler, and in FIFO order.
 */
#include "metron/metron.h"
#include "sim.h"
#include "test.h"

static char log_buf[32];
static int log_len;
static int handler_runs;
static int defer_runs;

static void log_char(char c)
{
    if (log_len < (int)sizeof(log_buf) - 1) {
        log_buf[log_len++] = c;
        log_buf[log_len] = '\0';
    }
}

static void deferred_work(void *arg)
{
    (void)arg;
    defer_runs++;
    log_char('d');
}

static void irq_handler(void *arg)
{
    (void)arg;
    handler_runs++;
    log_char('i');
    CHECK_EQ(mt_defer(deferred_work, NULL), MT_OK);
}

static void worker(void *arg)
{
    (void)arg;
    for (int i = 0; i < 3; i++) {
        mt_sim_checkpoint();
    }
    mt_task_exit();
}

static void run_tests(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    CHECK_EQ(mt_irq_register(5, irq_handler, NULL), MT_OK);
    CHECK_EQ(mt_sim_inject_irq_at(1500, 5), MT_OK);
    CHECK_EQ(mt_sim_inject_irq_at(2500, 5), MT_OK);
    mt_tid_t t;
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "worker",
                                                 .entry = worker,
                                                 .priority = 1 },
                            &t), MT_OK);
    mt_kernel_start();
    CHECK_EQ(handler_runs, 2);
    CHECK_EQ(defer_runs, 2);
    /* Interrupt first, then deferred work at exit, per event. */
    CHECK_STR(log_buf, "idid");
    CHECK_EQ(mt_sim_delivered_ext_irqs(), 2);
    CHECK_EQ(mt_defer_pending(), 0);
    CHECK_EQ(mt_defer_dropped(), 0);
}

TEST_MAIN()
