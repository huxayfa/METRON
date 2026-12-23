/*
 * METRON memory management.
 *
 * Two mechanisms:
 *   1. Static pools: task control blocks and one stack slot per task,
 *      sized at compile time. No fragmentation, O(1).
 *   2. A small bounded first-fit heap over a fixed arena for optional
 *      dynamic objects. Allocation may fail; callers must handle NULL.
 * There is no virtual memory, no page protection and no swap.
 * See docs/memory-model.md.
 */
#ifndef METRON_MEMORY_H
#define METRON_MEMORY_H

#include "metron/config.h"
#include "metron/types.h"

void mt_mem_init(void);

/* Bounded heap. Returns NULL when the arena is exhausted or the size
 * is invalid. Zero-size allocations return NULL. */
void *mt_kalloc(size_t size);
void mt_kfree(void *ptr);

typedef struct mt_mem_stats {
    size_t arena_size;
    size_t used;
    size_t peak;
    uint32_t alloc_failures;
    uint32_t live_blocks;
} mt_mem_stats_t;

void mt_mem_get_stats(mt_mem_stats_t *out);

/* ---- stack slots ---------------------------------------------------- */

/* Static stack slot for task `slot` (0..METRON_MAX_TASKS-1).
 * The slot is METRON_TASK_STACK_SIZE bytes. */
void *mt_stack_slot(size_t slot);
size_t mt_stack_slot_size(void);

/* Fill a stack region with the high-water pattern and place the
 * canary at the lowest address. */
void mt_stack_prepare(void *base, size_t size);

/* Bytes of the fill pattern still intact at the bottom of the stack,
 * i.e. an upper bound on stack usage. */
size_t mt_stack_high_water(const void *base, size_t size);

/* Verify the canary; MT_ERR_OVERFLOW when the stack grew past its
 * lower bound. */
mt_status_t mt_stack_check_canary(const void *base, size_t size);

#endif /* METRON_MEMORY_H */
