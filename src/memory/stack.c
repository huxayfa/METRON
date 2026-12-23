/*
 * METRON stack preparation, high-water measurement and overflow
 * detection.
 *
 * The RV32 target has no MMU, so a hardware guard page is impossible;
 * detection is by canary word at the lowest stack address, checked on
 * every context switch and on demand. The rest of the stack is filled
 * with a pattern so high-water usage can be measured by scanning.
 */
#include <string.h>

#include "internal.h"

#define MT_STACK_CANARY 0xDEADBEEFu

void mt_stack_prepare(void *base, size_t size)
{
    if (!base || size < 64) {
        return;
    }
    uint32_t *words = (uint32_t *)base;
    size_t n = size / sizeof(uint32_t);
    for (size_t i = 0; i < n; i++) {
        words[i] = METRON_STACK_FILL;
    }
    words[0] = MT_STACK_CANARY;
}

size_t mt_stack_high_water(const void *base, size_t size)
{
    if (!base || size < 8) {
        return 0;
    }
    const uint32_t *words = (const uint32_t *)base;
    size_t n = size / sizeof(uint32_t);
    size_t i = 1; /* word 0 is the canary */
    while (i < n && words[i] == METRON_STACK_FILL) {
        i++;
    }
    /* Words [i, n) are untouched; the used region extends from the top
     * down to word i. */
    return size - i * sizeof(uint32_t);
}

mt_status_t mt_stack_check_canary(const void *base, size_t size)
{
    if (!base || size < 8) {
        return MT_ERR_INVAL;
    }
    const uint32_t *words = (const uint32_t *)base;
    return words[0] == MT_STACK_CANARY ? MT_OK : MT_ERR_OVERFLOW;
}
