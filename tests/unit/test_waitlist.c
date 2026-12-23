/*
 * Unit tests: priority-ordered wait lists.
 */
#include "internal.h"
#include "test.h"

static void run_tests(void)
{
    struct mt_task a = { 0 };
    struct mt_task b = { 0 };
    struct mt_task c = { 0 };
    struct mt_task d = { 0 };
    a.priority = 3;
    b.priority = 5;
    c.priority = 3;
    d.priority = 1;

    struct mt_task *head = NULL;
    struct mt_task *tail = NULL;

    mt_wl_insert(&head, &tail, &a);
    mt_wl_insert(&head, &tail, &b);
    mt_wl_insert(&head, &tail, &c);
    mt_wl_insert(&head, &tail, &d);

    /* Highest priority first, FIFO within equal priority. */
    CHECK(head == &b);
    CHECK(b.wl_next == &a);
    CHECK(a.wl_next == &c);
    CHECK(c.wl_next == &d);
    CHECK(tail == &d);
    CHECK(d.wl_prev == &c);

    CHECK(mt_wl_pop(&head, &tail) == &b);
    CHECK(mt_wl_pop(&head, &tail) == &a);

    mt_wl_remove(&head, &tail, &d);
    CHECK(head == &c);
    CHECK(tail == &c);

    mt_wl_remove(&head, &tail, &c);
    CHECK(head == NULL);
    CHECK(tail == NULL);

    /* Removal is idempotent on a task that is not a member. */
    mt_wl_remove(&head, &tail, &c);

    /* Reprioritizing a waiting task: remove, change, reinsert. */
    mt_wl_insert(&head, &tail, &a);
    mt_wl_insert(&head, &tail, &b);
    mt_wl_remove(&head, &tail, &a);
    a.priority = 9;
    mt_wl_insert(&head, &tail, &a);
    CHECK(head == &a);
    CHECK(tail == &b);
}

TEST_MAIN()
