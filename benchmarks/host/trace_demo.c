/*
 * Trace demonstration: runs a small preemptive workload and exports the
 * kernel trace as CSV to the file named by $METRON_TRACE_OUT (no output
 * when unset). Used by tools/run_experiments.py to produce a real trace
 * timeline plot.
 */
#include <stdio.h>
#include <stdlib.h>

#include "metron/metron.h"
#include "sim.h"

static void trace_file_sink(const char *line, void *ctx)
{
    FILE *f = ctx;
    fprintf(f, "%s\n", line);
}

static void worker_high(void *arg)
{
    (void)arg;
    for (int i = 0; i < 3; i++) {
        mt_sim_checkpoint();
    }
    mt_delay(4000);
    mt_sim_checkpoint();
    mt_task_exit();
}

static void worker_low(void *arg)
{
    (void)arg;
    for (int i = 0; i < 8; i++) {
        mt_sim_checkpoint();
    }
    mt_task_exit();
}

int main(void)
{
    mt_sim_reset();
    mt_sim_set_checkpoint_cost(1000);
    mt_tid_t t;
    mt_task_create(&(mt_task_params_t){ .name = "low",
                                        .entry = worker_low,
                                        .priority = 1 },
                   &t);
    mt_task_create(&(mt_task_params_t){ .name = "high",
                                       .entry = worker_high,
                                       .priority = 2 },
                   &t);

    /* Start the trace at the interesting part of the run. */
    mt_trace_init();
    mt_kernel_start();

    mt_printf("RESULT trace_demo_events %llu\n",
              (unsigned long long)mt_trace_count());
    mt_printf("RESULT trace_demo_dropped %llu\n",
              (unsigned long long)mt_trace_dropped());
    mt_printf("RESULT trace_demo_switches %llu\n",
              (unsigned long long)mt_kernel_switch_count());

    const char *path = getenv("METRON_TRACE_OUT");
    if (path) {
        FILE *f = fopen(path, "w");
        if (!f) {
            mt_printf("RESULT trace_demo_export_failed 1\n");
            return 1;
        }
        mt_trace_dump_csv(trace_file_sink, f);
        fclose(f);
    }
    return 0;
}
