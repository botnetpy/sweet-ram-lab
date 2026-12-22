/* Arithmetic validation of a single SWEET RAM-root handoff. No memory
 * mappings, MMIO or physical-address dereferences occur in this module. */
#ifndef SWEET_BOOT_H
#define SWEET_BOOT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct sweet_boot_input {
    uint64_t phys_base, virt_base, mem_size;
    uint64_t image_end_pa; /* trusted exclusive kernel end, before disk */
    uint64_t top_pa;       /* boot_args.topOfKernelData, exclusive */
    uint64_t tree_va, tree_bytes;
    uint64_t args_pa;      /* independently observed address of boot_args */
    uint64_t disk_pa, disk_bytes, property_bytes;
};

struct sweet_boot_span {
    uint64_t reserved_start, reserved_end; /* physical, end exclusive */
};

/* Return 1 for a consistent layout and 0 otherwise. Rejection clears out
 * if supplied. Input and output must be distinct, stable C objects.
 *
 * The platform must first establish an independently allowed RAM bank,
 * mapped kernel image extent and true boot argument address. Never infer
 * image_end_pa from the disk, tree, top or their relative positions.
 * This function cannot establish physical ownership, the validity of ADT
 * contents, the absence of alternate boot selectors, or kernel trust.
 */
int sweet_boot_validate(const struct sweet_boot_input *in,
                        struct sweet_boot_span *out);

#ifdef __cplusplus
}
#endif
#endif
