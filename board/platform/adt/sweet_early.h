#ifndef SWEET_EARLY_H
#define SWEET_EARLY_H
#include <stdint.h>
#include <pexpert/arm64/boot.h>
#include "sweet_adt.h"
#include "ram_guard.h"

/* Use before handing the tree to PE. Compare the proposed mapping against
 * the observed incoming argument address without dereferencing the tree.
 * A trusted loader must separately guarantee the bank and readable pages. */
static inline int
sweet_early_layout_ok(const boot_args *b, uint64_t args_va)
{
    const uint64_t page = UINT64_C(16384);
    const uint64_t block = UINT64_C(1) << 25;
    const uint64_t suffix = (UINT64_C(16) << 20) + 2 * page;
    if (!b || b->Revision != kBootArgsRevision2 || b->Version != kBootArgsVersion2 ||
        !lab_xnu_cmd(b->CommandLine, sizeof(b->CommandLine)) ||
        b->machineType || b->bootFlags || !b->physBase || !b->virtBase ||
        ((b->physBase | b->virtBase) & (block - 1)) ||
        b->memSize != b->memSizeActual || b->memSize <= suffix ||
        ((b->memSize | b->topOfKernelData) & (page - 1)) ||
        b->memSize > UINT64_MAX - b->physBase ||
        b->memSize > UINT64_MAX - b->virtBase ||
        b->topOfKernelData <= b->physBase ||
        b->deviceTreeLength < 8 || b->deviceTreeLength > page ||
        (b->deviceTreeLength & 3u)) return 0;
    const uint64_t end = b->topOfKernelData - b->physBase;
    if (end <= suffix || end > b->memSize) return 0;
    const uint64_t top_va = b->virtBase + end;
    return args_va == top_va - page &&
           (uintptr_t)b->deviceTreeP == top_va - 2 * page;
}

static inline int
sweet_early_tree_ok(const boot_args *b, uint64_t args_va)
{
    if (!sweet_early_layout_ok(b, args_va)) return 0;
#if defined(CONFIG_SPTM) && CONFIG_SPTM
    /* In this configuration PE requires separate authenticated monitor
     * arguments. A device-tree field cannot replace them. */
    return sweet_adt_check_bank(b->deviceTreeP, b->deviceTreeLength,
                                b->physBase, b->memSize, b->topOfKernelData);
#else
    return sweet_adt_check_seeded_bank(b->deviceTreeP, b->deviceTreeLength,
                                       b->physBase, b->memSize, b->topOfKernelData);
#endif
}
#endif
