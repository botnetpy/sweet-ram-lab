/* Planning helper shared by the host tests and the no-preemption driver. */
#ifndef SWEET_CACHE_SPAN_H
#define SWEET_CACHE_SPAN_H

#include <stddef.h>
#include <stdint.h>

_Static_assert(sizeof(uintptr_t) == 8 && sizeof(size_t) == 8, "LP64 required");

/* The SWEET profile also uses this stride in XNU's ARM64 cache routines. */
enum { SWEET_LINE_BYTES = 64 };
enum sweet_span_status { SWEET_INVALID = -1, SWEET_EMPTY = 0, SWEET_READY = 1 };

struct sweet_cache_span {
    uintptr_t current;
    uintptr_t last;
};

static inline enum sweet_span_status
sweet_cache_plan(uintptr_t va, size_t length, uint64_t ctr, struct sweet_cache_span *span)
{
    if (!span) return SWEET_INVALID;
    if (length == 0) return SWEET_EMPTY;

    /* CTR_EL0.DminLine is log2(words). A mismatch invalidates the profile. */
    const unsigned dmin = (unsigned)((ctr >> 16) & 15);
    if ((4u << dmin) != SWEET_LINE_BYTES) return SWEET_INVALID;
    if (length - 1 > UINTPTR_MAX - va) return SWEET_INVALID;

    const uintptr_t mask = ~(uintptr_t)(SWEET_LINE_BYTES - 1);
    span->current = va & mask;
    span->last = (va + (length - 1)) & mask;
    return SWEET_READY;
}

static inline int
sweet_cache_next(struct sweet_cache_span *span)
{
    /* The final valid line may be at the very top of the address space. */
    if (span->current == span->last) return 0;
    span->current += SWEET_LINE_BYTES;
    return 1;
}

#endif
