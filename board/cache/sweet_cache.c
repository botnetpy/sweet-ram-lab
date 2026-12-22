/* XNU calls this with preemption already disabled and a mapped kernel VA.
 * No scheduler, heap, platform callback, HID register or MMIO dependency.
 */
#include "cache_span.h"

#if !defined(__arm64e__) || !__has_feature(ptrauth_calls)
#error The SWEET kernel archive requires the ARM64e ABI
#endif

/* osfmk/mach/arm/vm_types.h defines vm_offset_t as uintptr_t on LP64. */
void CleanPoC_DcacheRegion_Force_nopreempt_nohid(uintptr_t va, size_t length);

void
CleanPoC_DcacheRegion_Force_nopreempt_nohid(uintptr_t va, size_t length)
{
    if (length == 0) return;
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr) :: "memory");

    struct sweet_cache_span span;
    if (sweet_cache_plan(va, length, ctr, &span) != SWEET_READY)
        __builtin_trap(); /* The void ABI cannot return a partial clean. */

    /* Clean to the Point of Coherency, preserving adjacent data. */
    __asm__ volatile("dsb sy" ::: "memory");
    do {
        __asm__ volatile("dc cvac, %0" :: "r"(span.current) : "memory");
    } while (sweet_cache_next(&span));
    __asm__ volatile("dsb sy" ::: "memory");
}
