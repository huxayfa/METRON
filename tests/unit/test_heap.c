/*
 * Unit tests: bounded kernel heap.
 */
#include <string.h>

#include "metron/memory.h"
#include "test.h"

static void run_tests(void)
{
    mt_mem_init();

    unsigned char *a = mt_kalloc(100);
    CHECK(a != NULL);
    int nonzero = 0;
    for (int i = 0; i < 100; i++) {
        nonzero += a[i] != 0;
    }
    CHECK_EQ(nonzero, 0); /* allocations are zeroed */
    memset(a, 0xAA, 100);

    void *b = mt_kalloc(200);
    CHECK(b != NULL);
    mt_kfree(a);

    void *c = mt_kalloc(100);
    CHECK(c == a); /* first fit reuses the freed block */

    mt_kfree(b);
    mt_kfree(c);

    /* Exhaustion: allocation fails, is counted, and does not corrupt. */
    void *blocks[1024];
    size_t n = 0;
    while (n < 1024) {
        void *x = mt_kalloc(512);
        if (!x) {
            break;
        }
        blocks[n++] = x;
    }
    CHECK(n > 0);
    CHECK(mt_kalloc(512) == NULL);
    mt_mem_stats_t st;
    mt_mem_get_stats(&st);
    CHECK(st.alloc_failures >= 1);
    CHECK_EQ(st.live_blocks, n);
    for (size_t i = 0; i < n; i++) {
        mt_kfree(blocks[i]);
    }

    /* Everything freed and coalesced: one near-arena allocation fits. */
    void *big = mt_kalloc(METRON_HEAP_SIZE - 64);
    CHECK(big != NULL);
    mt_kfree(big);
    mt_mem_get_stats(&st);
    CHECK_EQ(st.used, 0);
    CHECK_EQ(st.live_blocks, 0);

    /* Invalid sizes. */
    CHECK(mt_kalloc(0) == NULL);
    mt_kfree(NULL); /* no-op */
}

TEST_MAIN()
