/*
 * Target smoke test: boot, console, timer interrupts, preemption,
 * context-switch preservation, mutex priority inheritance, then a
 * clean shutdown through the test finisher device.
 *
 * Runs on qemu-system-riscv32 -M virt. Exit code 0 = all checks passed.
 */
#include "metron/metron.h"

static int failures;
static volatile uint32_t ticker_count;
static volatile uint32_t lo_count;
static volatile uint32_t hi_count;
static mt_mutex_t pi_mutex;
static volatile int pi_order[8];
static volatile int pi_len;


#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            mt_printf("TARGET CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, \
                      #cond);                                                \
            failures++;                                                      \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        long long _a = (long long)(a);                                        \
        long long _b = (long long)(b);                                        \
        if (_a != _b) {                                                      \
            mt_printf("TARGET CHECK FAILED %s:%d: %s == %s (%lld != %lld)\n", \
                      __FILE__, __LINE__, #a, #b, _a, _b);                    \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static void trace_sink(const char *line, void *ctx);

static void record(int v)
{
    if (pi_len < 8) {
        pi_order[pi_len++] = v;
    }
}

static void ticker_task(void *arg)
{
    (void)arg;
    for (;;) {
        ticker_count++;
        mt_delay(1000000); /* 1 ms */
    }
}

static void lo_task(void *arg)
{
    (void)arg;
    for (int i = 0; i < 5; i++) {
        lo_count++;
        mt_arch_checkpoint();
    }
    /* Hold the mutex while sleeping, to give hi_task a reason to block. */
    if (mt_mutex_lock(&pi_mutex, 0) == MT_OK) {
        record(1);
        mt_delay(5000000); /* 5 ms */
        record(3);
        mt_mutex_unlock(&pi_mutex);
    }
    for (;;) {
        mt_delay(100000000);
    }
}

static void hi_task(void *arg)
{
    (void)arg;
    for (int i = 0; i < 5; i++) {
        hi_count++;
        mt_arch_checkpoint();
    }
    mt_delay(2000000); /* 2 ms */
    if (mt_mutex_lock(&pi_mutex, 0) == MT_OK) {
        record(4);
        mt_mutex_unlock(&pi_mutex);
    }
    for (;;) {
        mt_delay(100000000);
    }
}

static int soft_irq_runs;
static int soft_deferred_runs;

static void soft_deferred(void *arg)
{
    (void)arg;
    soft_deferred_runs++;
}

static void soft_handler(void *arg)
{
    (void)arg;
    soft_irq_runs++;
    CHECK_EQ(mt_defer(soft_deferred, NULL), MT_OK);
}

static void driver_task(void *arg)
{
    (void)arg;
    mt_tid_t t;

    mt_printf("METRON target smoke test\n");
    mt_printf("timebase: %u Hz\n", 10000000u);

    CHECK_EQ(mt_mutex_init(&pi_mutex, "pi", true), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "ticker",
                                                 .entry = ticker_task,
                                                 .priority = 1 },
                            &t), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "lo",
                                                 .entry = lo_task,
                                                 .priority = 2 },
                            &t), MT_OK);
    CHECK_EQ(mt_task_create(&(mt_task_params_t){ .name = "hi",
                                                 .entry = hi_task,
                                                 .priority = 3 },
                            &t), MT_OK);

    /* Let the workers run for 10 ms. */
    for (int i = 0; i < 10; i++) {
        mt_delay(1000000);
    }

    CHECK(ticker_count >= 5);
    CHECK(lo_count == 5);
    CHECK(hi_count == 5);

    /* Priority inheritance: lo holds the mutex and sleeps; hi blocks on
     * it and boosts lo; lo releases before hi acquires. */
    CHECK_EQ(pi_len, 3);
    CHECK_EQ(pi_order[0], 1);
    CHECK_EQ(pi_order[1], 3);
    CHECK_EQ(pi_order[2], 4);

    /* Software interrupt -> handler -> deferred work at IRQ exit. */
    CHECK_EQ(mt_irq_register(MT_IRQ_SOFT, soft_handler, NULL), MT_OK);
    mt_arch_raise_soft_irq();
    mt_delay(1000);
    CHECK_EQ(soft_irq_runs, 1);
    CHECK_EQ(soft_deferred_runs, 1);

    mt_timer_stats_t ts;
    mt_timer_get_stats(&ts);
    mt_printf("timer irqs=%llu max_lateness_ns=%llu\n",
              (unsigned long long)ts.irqs,
              (unsigned long long)ts.max_lateness);
    CHECK(ts.irqs > 0);

    mt_printf("switches=%llu\n", (unsigned long long)mt_kernel_switch_count());
    if (failures) {
        mt_trace_dump_csv(trace_sink, NULL);
    }
    mt_printf("TARGET SMOKE: %s\n", failures ? "FAIL" : "PASS");
    mt_arch_halt(failures ? 1 : 0);
}

static void trace_sink(const char *line, void *ctx)
{
    (void)ctx;
    mt_printf("TRACE %s\n", line);
}

void mt_app_main(void)
{
    mt_tid_t t;
    mt_task_create(&(mt_task_params_t){ .name = "driver",
                                        .entry = driver_task,
                                        .priority = 5 },
                   &t);
}
