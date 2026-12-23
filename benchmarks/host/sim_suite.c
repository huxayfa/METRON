/*
 * METRON host-simulation benchmark suite.
 *
 * Every scenario runs the real kernel (scheduler, timers, sync) on the
 * deterministic host simulator and prints machine-readable lines:
 *
 *     RESULT <name> <value>
 *
 * These are SIMULATION results: virtual time advances in modeled
 * checkpoint units, not wall-clock time. They characterize scheduler
 * behavior (ordering, response times, deadline misses, inversion),
 * not CPU speed. tools/run_experiments.py parses the output.
 */
#include "metron/metron.h"
#include "sim.h"

static void result(const char *name, long long value)
{
    mt_printf("RESULT %s %lld\n", name, value);
}

static void result_str(const char *name, const char *value)
{
    mt_printf("RESULT %s %s\n", name, value);
}

/* ---- scenario 1: fixed-priority scaling ---------------------------------- */

#define SCALE_TASKS 8
#define SCALE_JOBS 5

static mt_time_t scale_max_resp;
static uint32_t scale_jobs;

static void scale_worker(void *arg)
{
    int idx = (int)(uintptr_t)arg;
    int work = 1 + (idx % 2);
    for (int j = 0; j < SCALE_JOBS; j++) {
        mt_time_t start = mt_clock_now();
        for (int w = 0; w < work; w++) {
            mt_sim_checkpoint();
        }
        mt_time_t resp = mt_clock_now() - start;
        if (resp > scale_max_resp) {
            scale_max_resp = resp;
        }
        scale_jobs++;
        mt_task_job_complete();
        if (j < SCALE_JOBS - 1) {
            mt_task_wait_period();
        }
    }
    mt_task_exit();
}

static void scenario_scaling(int n)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    scale_max_resp = 0;
    scale_jobs = 0;
    mt_tid_t tids[SCALE_TASKS];
    for (int i = 0; i < n; i++) {
        mt_time_t T = 5000 * (mt_time_t)(i + 2);
        mt_task_params_t p = { .name = "scale",
                               .entry = scale_worker,
                               .arg = (void *)(uintptr_t)i,
                               .priority = (mt_prio_t)(n - i),
                               .period = T,
                               .deadline = T };
        if (mt_task_create(&p, &tids[i]) != MT_OK) {
            result("sched_create_error", 1);
            return;
        }
    }
    mt_kernel_start();
    uint64_t misses = 0;
    for (int i = 0; i < n; i++) {
        mt_task_stats_t st;
        if (mt_task_get_stats(tids[i], &st) == MT_OK) {
            misses += st.deadline_misses;
        }
    }
    char name[48];
    mt_printf("RESULT sched_n%d_switches %llu\n", n,
              (unsigned long long)mt_kernel_switch_count());
    mt_printf("RESULT sched_n%d_misses %llu\n", n, (unsigned long long)misses);
    mt_printf("RESULT sched_n%d_jobs %u\n", n, (unsigned)scale_jobs);
    mt_printf("RESULT sched_n%d_max_resp_ns %llu\n", n,
              (unsigned long long)scale_max_resp);
    (void)name;
}

/* ---- scenario 2: equal-priority ordering --------------------------------- */

static char eq_order[64];
static int eq_len;

static void eq_task(void *arg)
{
    char c = (char)('A' + (char)(uintptr_t)arg);
    for (int i = 0; i < 4; i++) {
        if (eq_len < (int)sizeof(eq_order) - 1) {
            eq_order[eq_len++] = c;
            eq_order[eq_len] = '\0';
        }
        mt_sim_checkpoint();
    }
    mt_task_exit();
}

static void scenario_equal_priority(bool rr)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    mt_sched_set_round_robin(rr);
    mt_sched_set_quantum(1000);
    eq_len = 0;
    eq_order[0] = '\0';
    for (int i = 0; i < 3; i++) {
        mt_tid_t t;
        mt_task_create(&(mt_task_params_t){ .name = "eq",
                                            .entry = eq_task,
                                            .arg = (void *)(uintptr_t)i,
                                            .priority = 2 },
                       &t);
    }
    mt_kernel_start();
    result_str(rr ? "eq_rr_on_order" : "eq_rr_off_order", eq_order);
}

/* ---- scenario 3: higher-priority interference ---------------------------- */

static mt_time_t interference_resp;

static void interference_low(void *arg)
{
    (void)arg;
    for (int j = 0; j < 5; j++) {
        mt_time_t start = mt_clock_now();
        mt_sim_checkpoint();
        mt_sim_checkpoint();
        mt_time_t r = mt_clock_now() - start;
        if (r > interference_resp) {
            interference_resp = r;
        }
        mt_task_job_complete();
        if (j < 4) {
            mt_task_wait_period();
        }
    }
    mt_task_exit();
}

static void interference_hp(void *arg)
{
    int jobs = (int)(uintptr_t)arg;
    for (int j = 0; j < jobs; j++) {
        mt_sim_checkpoint();
        mt_delay(5000);
    }
    mt_task_exit();
}

static void scenario_interference(int hp_count)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    interference_resp = 0;
    mt_tid_t t;
    mt_task_create(&(mt_task_params_t){ .name = "low",
                                        .entry = interference_low,
                                        .priority = 1,
                                        .period = 20000,
                                        .deadline = 20000 },
                   &t);
    for (int i = 0; i < hp_count; i++) {
        mt_task_create(&(mt_task_params_t){ .name = "hp",
                                            .entry = interference_hp,
                                            .arg = (void *)(uintptr_t)20,
                                            .priority = (mt_prio_t)(2 + i) },
                       &t);
    }
    mt_kernel_start();
    char name[48];
    mt_printf("RESULT interference_hp%d_low_max_resp_ns %llu\n", hp_count,
              (unsigned long long)interference_resp);
    (void)name;
}

/* ---- scenario 4: priority inversion with and without PI ------------------ */

static mt_mutex_t pi_mutex;
static mt_time_t pi_high_wait;

static void pi_low(void *arg)
{
    (void)arg;
    mt_mutex_lock(&pi_mutex, 0);
    mt_delay(5000);
    mt_mutex_unlock(&pi_mutex);
    mt_task_exit();
}

static void pi_medium(void *arg)
{
    (void)arg;
    mt_delay(100);
    while (mt_time_before(mt_clock_now(), 20000)) {
        mt_sim_checkpoint();
    }
    mt_task_exit();
}

static void pi_high(void *arg)
{
    (void)arg;
    mt_delay(500);
    mt_time_t t0 = mt_clock_now();
    mt_mutex_lock(&pi_mutex, 0);
    pi_high_wait = mt_clock_now() - t0;
    mt_mutex_unlock(&pi_mutex);
    mt_task_exit();
}

static void scenario_inversion(bool pi)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    pi_high_wait = 0;
    mt_mutex_init(&pi_mutex, "pi", pi);
    mt_tid_t t;
    mt_task_create(&(mt_task_params_t){ .name = "low",
                                        .entry = pi_low,
                                        .priority = 1 },
                   &t);
    mt_task_create(&(mt_task_params_t){ .name = "med",
                                        .entry = pi_medium,
                                        .priority = 2 },
                   &t);
    mt_task_create(&(mt_task_params_t){ .name = "high",
                                        .entry = pi_high,
                                        .priority = 3 },
                   &t);
    mt_kernel_start();
    char name[48];
    mt_printf("RESULT inversion_%s_high_wait_ns %llu\n", pi ? "pi_on" : "pi_off",
              (unsigned long long)pi_high_wait);
    (void)name;
}

/* ---- scenario 5: deadline misses vs utilization --------------------------- */

static int miss_work[8];
static int miss_jobs[8];

static void miss_worker(void *arg)
{
    int idx = (int)(uintptr_t)arg;
    for (int j = 0; j < miss_jobs[idx]; j++) {
        for (int w = 0; w < miss_work[idx]; w++) {
            mt_sim_checkpoint();
        }
        mt_task_job_complete();
        if (j < miss_jobs[idx] - 1) {
            mt_task_wait_period();
        }
    }
    mt_task_exit();
}

static void scenario_utilization(int u_percent)
{
    mt_sim_reset();
    /* Fine-grained checkpoints keep C_i close to its exact value, so the
     * achieved utilization really is ~u_percent. */
    mt_sim_set_checkpoint_cost(100);
    const int n = 5;
    const mt_time_t horizon = 500000;
    mt_tid_t tids[5];
    for (int i = 0; i < n; i++) {
        mt_time_t T = 5000 * (mt_time_t)(i + 2);
        mt_time_t C = (mt_time_t)u_percent * T / (100u * (unsigned)n);
        C = (C / 100) * 100;
        if (C < 100) {
            C = 100;
        }
        miss_work[i] = (int)(C / 100);
        miss_jobs[i] = (int)(horizon / T);
        mt_task_params_t p = { .name = "u",
                               .entry = miss_worker,
                               .arg = (void *)(uintptr_t)i,
                               .priority = (mt_prio_t)(n - i),
                               .period = T,
                               .deadline = T };
        mt_task_create(&p, &tids[i]);
    }
    mt_kernel_start();
    uint64_t misses = 0;
    for (int i = 0; i < n; i++) {
        mt_task_stats_t st;
        if (mt_task_get_stats(tids[i], &st) == MT_OK) {
            misses += st.deadline_misses;
        }
    }
    mt_printf("RESULT miss_u%03d %llu\n", u_percent, (unsigned long long)misses);
}

/* ---- scenario 6: deferred-work saturation -------------------------------- */

static int defer_executed_bench;
static int defer_accepted_bench;
static int defer_refused_bench;

static void defer_bench_fn(void *arg)
{
    (void)arg;
    defer_executed_bench++;
}

static void defer_flood_handler(void *arg)
{
    (void)arg;
    for (int i = 0; i < METRON_DEFER_QUEUE_SIZE + 10; i++) {
        if (mt_defer(defer_bench_fn, NULL) == MT_OK) {
            defer_accepted_bench++;
        } else {
            defer_refused_bench++;
        }
    }
}

static void defer_bench_worker(void *arg)
{
    (void)arg;
    mt_sim_checkpoint();
    mt_task_exit();
}

static void scenario_defer(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    defer_executed_bench = defer_accepted_bench = defer_refused_bench = 0;
    mt_irq_register(7, defer_flood_handler, NULL);
    mt_sim_inject_irq_at(1000, 7);
    mt_tid_t t;
    mt_task_create(&(mt_task_params_t){ .name = "dwork",
                                        .entry = defer_bench_worker,
                                        .priority = 1 },
                   &t);
    mt_kernel_start();
    uintptr_t key = mt_irq_save();
    mt_defer_drain(1000);
    mt_irq_restore(key);
    result("defer_accepted", defer_accepted_bench);
    result("defer_refused", defer_refused_bench);
    result("defer_executed", defer_executed_bench);
    result("defer_dropped_counter", (long long)mt_defer_dropped());
}

/* ---- driver --------------------------------------------------------------- */

int main(void)
{
    mt_printf("# METRON simulation benchmark suite\n");
    mt_printf("# time advances in modeled checkpoint units (1000 ns each)\n");

    for (int n = 2; n <= SCALE_TASKS; n += 2) {
        scenario_scaling(n);
    }
    scenario_equal_priority(true);
    scenario_equal_priority(false);
    for (int hp = 0; hp <= 3; hp++) {
        scenario_interference(hp);
    }
    scenario_inversion(true);
    scenario_inversion(false);
    const int util_points[] = { 30, 40, 50, 60, 70, 80, 85, 90, 95 };
    for (size_t i = 0; i < sizeof(util_points) / sizeof(util_points[0]); i++) {
        scenario_utilization(util_points[i]);
    }
    scenario_defer();
    mt_printf("# done\n");
    return 0;
}
