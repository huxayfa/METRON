/*
 * METRON bounded kernel heap.
 *
 * A first-fit allocator over a fixed arena with block splitting and
 * coalescing on free. There is no growth: allocation fails with NULL
 * when the arena is exhausted. Allocated memory is zeroed, so no stale
 * data crosses allocations. A corrupted block header is a fatal kernel
 * error (mt_panic), not silent memory corruption.
 *
 * The heap is intended for small, optional kernel objects and test
 * scaffolding, not for the task/stack pools, which are fully static.
 * See docs/memory-model.md.
 */
#include <string.h>

#include "internal.h"

#define MT_BLOCK_MAGIC 0x4D54424Bu /* "MTBK" */
#define MT_ALIGN 8u

typedef struct mt_block {
    struct mt_block *next; /* next block in address order */
    size_t size;           /* payload bytes */
    uint32_t magic;
    bool free;
} mt_block_t;

static _Alignas(MT_ALIGN) unsigned char heap_arena[METRON_HEAP_SIZE];
static mt_block_t *heap_first;
static mt_mem_stats_t mem_stats;

void mt_mem_init(void)
{
    memset(heap_arena, 0, sizeof(heap_arena));
    heap_first = (mt_block_t *)heap_arena;
    heap_first->next = NULL;
    heap_first->size = METRON_HEAP_SIZE - sizeof(mt_block_t);
    heap_first->magic = MT_BLOCK_MAGIC;
    heap_first->free = true;
    memset(&mem_stats, 0, sizeof(mem_stats));
    mem_stats.arena_size = METRON_HEAP_SIZE;
}

static void *payload_of(mt_block_t *b)
{
    return (unsigned char *)b + sizeof(mt_block_t);
}

void *mt_kalloc(size_t size)
{
    uintptr_t key = mt_arch_irq_save();
    if (size == 0) {
        mt_arch_irq_restore(key);
        return NULL;
    }
    size = (size + (MT_ALIGN - 1)) & ~(size_t)(MT_ALIGN - 1);
    for (mt_block_t *b = heap_first; b; b = b->next) {
        if (b->magic != MT_BLOCK_MAGIC) {
            mt_panic("heap header corruption at %p", (void *)b);
        }
        if (!b->free || b->size < size) {
            continue;
        }
        if (b->size >= size + sizeof(mt_block_t) + MT_ALIGN) {
            /* split */
            mt_block_t *rest = (mt_block_t *)((unsigned char *)payload_of(b) + size);
            rest->next = b->next;
            rest->size = b->size - size - sizeof(mt_block_t);
            rest->magic = MT_BLOCK_MAGIC;
            rest->free = true;
            b->next = rest;
            b->size = size;
        }
        b->free = false;
        mem_stats.used += b->size;
        mem_stats.live_blocks++;
        if (mem_stats.used > mem_stats.peak) {
            mem_stats.peak = mem_stats.used;
        }
        void *p = payload_of(b);
        mt_arch_irq_restore(key);
        memset(p, 0, size);
        return p;
    }
    mem_stats.alloc_failures++;
    mt_arch_irq_restore(key);
    return NULL;
}

void mt_kfree(void *ptr)
{
    if (!ptr) {
        return;
    }
    uintptr_t key = mt_arch_irq_save();
    mt_block_t *b = (mt_block_t *)((unsigned char *)ptr - sizeof(mt_block_t));
    if (b->magic != MT_BLOCK_MAGIC || b->free) {
        mt_panic("invalid free of %p", ptr);
    }
    b->free = true;
    mem_stats.used -= b->size;
    mem_stats.live_blocks--;

    /* Coalesce with the previous block when adjacent and free. */
    mt_block_t *prev = NULL;
    for (mt_block_t *x = heap_first; x && x != b; x = x->next) {
        prev = x;
    }
    if (prev && prev->free &&
        (unsigned char *)prev + sizeof(mt_block_t) + prev->size ==
            (unsigned char *)b) {
        prev->size += sizeof(mt_block_t) + b->size;
        prev->next = b->next;
        b->magic = 0;
        b = prev;
    }

    /* Coalesce with the following block when adjacent and free. */
    if (b->next && b->next->free &&
        (unsigned char *)b->next == (unsigned char *)payload_of(b) + b->size) {
        mt_block_t *next = b->next;
        b->size += sizeof(mt_block_t) + next->size;
        b->next = next->next;
        next->magic = 0;
    }
    mt_arch_irq_restore(key);
}

void mt_mem_get_stats(mt_mem_stats_t *out)
{
    if (!out) {
        return;
    }
    uintptr_t key = mt_arch_irq_save();
    *out = mem_stats;
    mt_arch_irq_restore(key);
}
