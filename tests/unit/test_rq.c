/*
 * Unit tests: ready queues and bitmap.
 */
#include <string.h>

#include "internal.h"
#include "test.h"

static void run_tests(void)
{
    memset(&mt_k, 0, sizeof(mt_k));
    mt_sched_init();

    struct mt_task a = { 0 };
    struct mt_task b = { 0 };
    struct mt_task c = { 0 };
    struct mt_task d = { 0 };
    a.priority = 2;
    b.priority = 7;
    c.priority = 2;
    d.priority = 0;

    CHECK(mt_rq_empty());
    mt_rq_insert(&a);
    mt_rq_insert(&b);
    mt_rq_insert(&c);
    CHECK(!mt_rq_empty());
    CHECK(mt_rq_peek() == &b);
    CHECK_EQ(mt_rq_highest_priority(), 7);
    CHECK_EQ(mt_rq_total(), 3);

    mt_rq_remove(&b);
    CHECK(mt_rq_peek() == &a); /* FIFO within priority 2 */

    mt_rq_insert(&d);
    CHECK(mt_rq_peek() == &a);

    mt_rq_remove(&a);
    CHECK(mt_rq_peek() == &c);

    /* Push-front models a preempted task that must resume first. */
    mt_rq_push_front(&a);
    CHECK(mt_rq_peek() == &a);

    mt_rq_remove(&a);
    mt_rq_remove(&c);
    mt_rq_remove(&d);
    CHECK(mt_rq_empty());
    CHECK(mt_rq_peek() == NULL);
}

TEST_MAIN()
