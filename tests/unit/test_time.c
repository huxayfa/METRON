/*
 * Unit tests: wrap-safe monotonic time arithmetic.
 */
#include "metron/types.h"
#include "test.h"

static void run_tests(void)
{
    CHECK(!mt_time_reached(100, 200));
    CHECK(mt_time_reached(200, 200));
    CHECK(mt_time_reached(201, 200));
    CHECK(mt_time_before(100, 200));
    CHECK(!mt_time_before(200, 200));
    CHECK(!mt_time_before(201, 200));
    CHECK_EQ(mt_time_min(5, 9), 5);
    CHECK_EQ(mt_time_min(9, 5), 5);

    /* Counter wrap: now is just past 2^64, deadline is just before it. */
    mt_time_t near_max = UINT64_MAX - 10;
    mt_time_t wrapped = 5;
    CHECK(mt_time_reached(wrapped, near_max));
    CHECK(!mt_time_reached(near_max, wrapped));
    CHECK(mt_time_before(near_max, wrapped));
    CHECK(!mt_time_before(wrapped, near_max));

    /* A full-range difference is ambiguous by design; the timer API
     * rejects delays beyond METRON_MAX_SLEEP_NS. */
    CHECK(mt_time_before(0, METRON_MAX_SLEEP_NS));
    CHECK(!mt_time_before(METRON_MAX_SLEEP_NS, 0));
}

TEST_MAIN()
