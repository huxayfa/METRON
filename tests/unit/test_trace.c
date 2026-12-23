/*
 * Unit tests: trace ring buffer encoding, overflow accounting and CSV
 * export.
 */
#include <string.h>

#include "metron/trace.h"
#include "test.h"

static char csv_first[256];
static int csv_lines;

static void csv_sink(const char *line, void *ctx)
{
    (void)ctx;
    csv_lines++;
    if (csv_lines == 1) {
        strncpy(csv_first, line, sizeof(csv_first) - 1);
        csv_first[sizeof(csv_first) - 1] = '\0';
    }
}

static void run_tests(void)
{
    mt_trace_init();
    mt_trace_enable(true);

    for (int i = 0; i < 10; i++) {
        mt_trace_event_at(MT_TRACE_SWITCH, i % 3, (uint16_t)i, 1000 + (mt_time_t)i);
    }
    mt_trace_event_t ev[32];
    size_t n = mt_trace_read(ev, 32);
    CHECK_EQ(n, 10);
    for (int i = 0; i < 10; i++) {
        CHECK_EQ(ev[i].timestamp, 1000 + i);
        CHECK_EQ(ev[i].type, MT_TRACE_SWITCH);
        CHECK_EQ(ev[i].task, i % 3);
        CHECK_EQ(ev[i].arg, i);
    }

    /* Overflow: oldest entries are overwritten and counted. */
    for (int i = 0; i < METRON_TRACE_SIZE + 5; i++) {
        mt_trace_event_at(MT_TRACE_IRQ_ENTER, 1, (uint16_t)i, (mt_time_t)i);
    }
    /* 10 earlier events + 5 beyond capacity were overwritten. */
    CHECK_EQ(mt_trace_dropped(), 10 + 5);
    CHECK_EQ(mt_trace_count(), 10 + METRON_TRACE_SIZE + 5);
    n = mt_trace_read(ev, 32);
    CHECK_EQ(n, 32);
    CHECK_EQ(ev[0].arg, 5); /* oldest retained event */

    /* CSV export contains a header and one line per retained event. */
    csv_lines = 0;
    csv_first[0] = '\0';
    mt_trace_dump_csv(csv_sink, NULL);
    CHECK_STR(csv_first, "timestamp_ns,type,task,arg");
    CHECK_EQ(csv_lines, 1 + METRON_TRACE_SIZE);

    /* Disabled tracing records nothing. */
    mt_trace_enable(false);
    uint64_t before = mt_trace_count();
    mt_trace_event_at(MT_TRACE_SWITCH, 0, 0, 0);
    CHECK_EQ(mt_trace_count(), before);
    mt_trace_enable(true);

    /* Type names are stable. */
    CHECK_STR(mt_trace_type_name(MT_TRACE_SWITCH), "switch");
    CHECK_STR(mt_trace_type_name(MT_TRACE_MAX), "unknown");
}

TEST_MAIN()
