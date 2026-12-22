/* The descriptor is untrusted. Bound the reservation using the linked
 * kernel extent and cross-check the live (possibly slid) mappings. */
#include "handoff.h"
#include "sweet_boot.h"

_Static_assert(sizeof(boot_args) == SWEET_LAB_BOOT_BYTES, "unexpected boot ABI");
_Static_assert(offsetof(boot_args, CommandLine) == 108, "unexpected boot line");
_Static_assert(BOOT_LINE_LENGTH == SWEET_LAB_XNU_BYTES, "boot field width");

int
sweet_register_root(const boot_args *ba, const struct sweet_mapping *map,
                    const void *descriptor, size_t n, dev_t *verified)
{
    if (!verified) return 0;
    *verified = (dev_t)-1;
    if (!ba || !map || !map->to_virtual || !map->to_physical ||
        !descriptor || n != 16 || ba->Revision != kBootArgsRevision2 ||
        ba->Version != kBootArgsVersion2 || ba->bootFlags || ba->machineType ||
        ba->memSize != ba->memSizeActual ||
        !lab_xnu_cmd(ba->CommandLine, sizeof(ba->CommandLine)) ||
        ba->memSize > UINT64_MAX - ba->physBase ||
        ba->memSize > UINT64_MAX - ba->virtBase ||
        map->kernel_end_va <= ba->virtBase ||
        map->kernel_end_va - ba->virtBase >= ba->memSize ||
        map->original_args_va < ba->virtBase ||
        map->original_args_va - ba->virtBase >= ba->memSize ||
        !map->live_tree_va) return 0;

    /* ARM64 LE. Registry properties need not have 64-bit alignment. */
    uint64_t pair[2];
    __builtin_memcpy(pair, descriptor, sizeof(pair));
    uint64_t image = ba->physBase + (map->kernel_end_va - ba->virtBase);
    struct sweet_boot_input input = {
        .phys_base = ba->physBase, .virt_base = ba->virtBase,
        .mem_size = ba->memSize, .image_end_pa = image,
        .top_pa = ba->topOfKernelData, .tree_va = (uintptr_t)ba->deviceTreeP,
        .tree_bytes = ba->deviceTreeLength,
        .args_pa = ba->physBase + (map->original_args_va - ba->virtBase),
        .disk_pa = pair[0], .disk_bytes = pair[1], .property_bytes = n
    };
    struct sweet_boot_span span;
    if (!sweet_boot_validate(&input, &span) ||
        map->to_physical(map->kernel_end_va - 1) != image - 1 ||
        map->to_virtual(span.reserved_end) != map->live_tree_va ||
        map->to_physical(map->live_tree_va) != span.reserved_end) return 0;

    const uint64_t va = map->to_virtual(span.reserved_start);
    if (!va || (va & (SWEET_LAB_PAGE_BYTES - 1)) ||
        SWEET_LAB_DISK_BYTES > UINT64_MAX - va) return 0;
    /* Check each 4 KiB unit used by memdev, including interior mappings. */
    for (uint64_t off = 0; off < SWEET_LAB_DISK_BYTES; off += 4096) {
        if (map->to_virtual(span.reserved_start + off) != va + off ||
            map->to_physical(va + off) != span.reserved_start + off) return 0;
    }
    struct lab_input request = {
        .command = ba->CommandLine, .command_size = sizeof(ba->CommandLine),
        .property_size = n, .pa = pair[0], .length = pair[1],
        .reserved_start = span.reserved_start, .reserved_end = span.reserved_end,
        .translated_start = va,
        .translated_last = map->to_virtual(span.reserved_end - 1),
        .has_alternate_root = 0 /* caller rejects conflicting selectors */
    };
    return lab_check_registration(&request, verified) == LAB_OK;
}
