/*
 * METRON target benchmark: timing measurements on qemu-system-riscv32.
 *
 * IMPORTANT: these are QEMU emulation measurements, not silicon
 * measurements. The 10 MHz mtime gives 100 ns resolution, and QEMU's
 * timing does not model a real pipeline, cache or bus. Numbers here
 * characterize the kernel's *instruction path* and the emulator's
 * behavior; they must not be read as hardware WCET figures.
 *
 * Output lines: RESULT <name> <value> (parsed by tools/run_experiments.py)
 */
#include "metron/metron.h"

static int failures;
static uint64_t samples[1024];

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            mt_printf("TARGET CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, \
                      #cond);                                                \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static void sort_samples(uint64_t *s, int n)
{
    for (int i = 1; i < n; i++) {
        uint64_t v = s[i];
        int j = i - 1;
        while (j >= 0 && s[j] > v) {
            s[j + 1] = s[j];
            j--;
        }
        s[j + 1] = v;
    }
}

static uint64_t pct(const uint64_t *s, int n, int p)
{
    int rank = (p * n + 99) / 100;
    if (rank < 1) {
        rank = 1;
    }
    if (rank > n) {
        rank = n;
    }
    return s[rank - 1];
}

static void report_samples(const char *name, uint64_t *s, int n)
{
    sort_samples(s, n);
    mt_printf("RESULT %s_n %d\n", name, n);
    mt_printf("RESULT %s_min %llu\n", name, (unsigned long long)s[0]);
    mt_printf("RESULT %s_median %llu\n", name,
              (unsigned long long)pct(s, n, 50));
    mt_printf("RESULT %s_p95 %llu\n", name, (unsigned long long)pct(s, n, 95));
    mt_printf("RESULT %s_p99 %llu\n", name, (unsigned long long)pct(s, n, 99));
    mt_printf("RESULT %s_max %llu\n", name, (unsigned long long)s[n - 1]);
}

/* ---- 1. semaphore ping-pong (two context switches per round) ----------- */

static mt_sem_t ping_a;
static mt_sem_t ping_b;
static volatile int pingpong_done;

static void ping_task(void *arg)
{
    (void)arg;
    for (int i = 0; i < 200; i++) {
        mt_sem_give(&ping_a);
        mt_sem_take(&ping_b, 0);
    }
    pingpong_done = 1;
    mt_task_exit();
}

static void pong_task(void *arg)
{
    (void)arg;
    for (int i = 0; i < 200; i++) {
        mt_sem_take(&ping_a, 0);
        mt_sem_give(&ping_b);
    }
    mt_task_exit();
}

static void bench_pingpong(void)
{
    mt_sem_init(&ping_a, "a", 0, 1);
    mt_sem_init(&ping_b, "b", 0, 1);
    pingpong_done = 0;
    mt_tid_t t1, t2;
    mt_task_params_t p1 = { .name = "ping",
                            .entry = ping_task,
                            .priority = 2 };
    mt_task_params_t p2 = { .name = "pong",
                            .entry = pong_task,
                            .priority = 2 };
    mt_task_create(&p1, &t1);
    mt_task_create(&p2, &t2);
    /* Wait for the ping task to finish; then measure total round-trip
     * cost from the recorded samples is not available here, so report
     * the wall time of the whole exchange divided by switches. */
    mt_time_t t0 = mt_clock_now();
    while (!pingpong_done) {
        mt_delay(1000000); /* 1 ms: far above QEMU trap overhead */
    }
    mt_time_t total = mt_clock_now() - t0;
    mt_printf("RESULT pingpong_total_ns %llu\n", (unsigned long long)total);
    mt_printf("RESULT pingpong_switches 400\n");
    mt_printf("RESULT pingpong_per_switch_ns %llu\n",
              (unsigned long long)(total / 400));
}

/* ---- 2. timer jitter ----------------------------------------------------- */

static int jitter_samples;
static uint64_t jitter[128];
static mt_timer_t jitter_timer;

static void jitter_cb(mt_timer_t *timer, void *arg)
{
    (void)arg;
    mt_time_t now = mt_clock_now();
    int64_t late = (int64_t)(now - timer->deadline);
    if (jitter_samples < 128) {
        jitter[jitter_samples++] = late > 0 ? (uint64_t)late : 0;
    }
    if (jitter_samples < 128) {
        mt_timer_start(timer, 1000000, 0, jitter_cb, NULL); /* 1 ms */
    }
}

static void bench_jitter(void)
{
    jitter_samples = 0;
    mt_timer_start(&jitter_timer, 1000000, 0, jitter_cb, NULL);
    while (jitter_samples < 128) {
        mt_delay(1000000);
    }
    report_samples("timer_lateness_ns", jitter, 128);
}

/* ---- 3. dispatch latency (deadline -> woken task runs) ------------------- */

static void bench_dispatch(void)
{
    const int n = 64;
    for (int i = 0; i < n; i++) {
        mt_time_t deadline = mt_clock_now() + 1000000;
        mt_sleep_until(deadline);
        samples[i] = mt_clock_now() - deadline;
    }
    report_samples("dispatch_lateness_ns", samples, n);
}

/* ---- 4. tracing overhead ------------------------------------------------ */

static void bench_trace_overhead(void)
{
    const int n = 500;
    volatile uint32_t sink = 0;

    mt_time_t t0 = mt_clock_now();
    for (int i = 0; i < n; i++) {
        sink++;
    }
    mt_time_t bare = mt_clock_now() - t0;

    mt_trace_enable(true);
    t0 = mt_clock_now();
    for (int i = 0; i < n; i++) {
        mt_trace_event(MT_TRACE_SWITCH, 0, (uint16_t)i);
    }
    mt_time_t traced = mt_clock_now() - t0;

    mt_printf("RESULT trace_bare_loop_ns %llu\n", (unsigned long long)bare);
    mt_printf("RESULT trace_loop_ns %llu\n", (unsigned long long)traced);
    mt_printf("RESULT trace_overhead_per_event_ns %llu\n",
              (unsigned long long)((traced - bare) / n));
    (void)sink;
}

/* ---- driver -------------------------------------------------------------- */

static void bench_driver(void *arg)
{
    (void)arg;
    mt_printf("METRON target benchmark (QEMU RISC-V32, 10 MHz mtime)\n");
    mt_printf("# stage pingpong\n"); bench_pingpong();
    mt_printf("# stage jitter\n"); bench_jitter();
    mt_printf("# stage dispatch\n"); bench_dispatch();
    mt_printf("# stage trace\n"); bench_trace_overhead();
    mt_printf("TARGET BENCH: %s\n", failures ? "FAIL" : "PASS");
    mt_arch_halt(failures ? 1 : 0);
}

void mt_app_main(void)
{
    mt_tid_t t;
    mt_task_create(&(mt_task_params_t){ .name = "bench",
                                        .entry = bench_driver,
                                        .priority = 5 },
                   &t);
}
