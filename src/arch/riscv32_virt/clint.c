/*
 * CLINT/ACLINT timer and software-interrupt access for QEMU virt.
 *
 * mtime is a 64-bit counter; on RV32 it must be read with the
 * high-word retry sequence to avoid tearing while the low word wraps.
 */
#include "internal.h"
#include "platform.h"

static inline volatile uint32_t *clint32(uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(MT_CLINT_BASE + offset);
}

uint64_t mt_clint_time_ticks(void)
{
    volatile uint32_t *mtime = clint32(MT_CLINT_MTIME);
    uint32_t hi, lo, hi2;
    do {
        hi = mtime[1];
        lo = mtime[0];
        hi2 = mtime[1];
    } while (hi != hi2);
    return ((uint64_t)hi << 32) | lo;
}

uint64_t mt_clint_time_ns(void)
{
    return mt_clint_time_ticks() * MT_NS_PER_TICK;
}

void mt_clint_set_mtimecmp(uint64_t ticks)
{
    /* RV32: write the high word to all-ones first so a stale low word
     * cannot generate a spurious match while updating. */
    volatile uint32_t *cmp = clint32(MT_CLINT_MTIMECMP);
    cmp[1] = 0xFFFFFFFFu;
    cmp[0] = (uint32_t)ticks;
    cmp[1] = (uint32_t)(ticks >> 32);
}

void mt_clint_trigger_soft_irq(void)
{
    *clint32(MT_CLINT_MSIP) = 1;
}

void mt_clint_clear_soft_irq(void)
{
    *clint32(MT_CLINT_MSIP) = 0;
}
