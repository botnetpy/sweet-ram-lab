#include "sweet_boot.h"
#include "ram_guard.h"

/* SWEET uses 16 KiB pages and maps its kernel from a 32 MiB block base.
 * This diagnostic reserves one page each for the ADT and boot arguments.
 * An ADT with even just device-tree/chosen/memory-map needs three node
 * headers, four property headers, three padded names and the descriptor. */
#define SWEET_BLOCK_BYTES (UINT64_C(32) << 20)
#define SWEET_TREE_MIN_BYTES (3u * 8u + 4u * 36u + 12u + 8u + 12u + 16u)

_Static_assert(SWEET_LAB_PAGE_BYTES == UINT64_C(16384), "SWEET page size");
_Static_assert(SWEET_LAB_DISK_BYTES == (UINT64_C(16) << 20), "SWEET disk size");

int
sweet_boot_validate(const struct sweet_boot_input *in, struct sweet_boot_span *out)
{
    const uint64_t page = SWEET_LAB_PAGE_BYTES;
    const uint64_t mask = page - 1;
    const uint64_t suffix = SWEET_LAB_DISK_BYTES + 2 * page;

    if (!out) return 0;
    out->reserved_start = 0;
    out->reserved_end = 0;
    if (!in || !in->phys_base || !in->virt_base ||
        ((in->phys_base | in->virt_base) & (SWEET_BLOCK_BYTES - 1)) ||
        (in->mem_size & mask) || in->mem_size <= suffix ||
        in->mem_size > UINT64_MAX - in->phys_base ||
        in->mem_size > UINT64_MAX - in->virt_base) return 0;

    /* Check extents in offset space. Both base + mem_size sums are now
     * safe. Keep the entire reservation bounded before forming addresses. */
    if (in->image_end_pa <= in->phys_base ||
        in->tree_bytes < SWEET_TREE_MIN_BYTES || in->tree_bytes > page ||
        (in->tree_bytes & 3u) || in->property_bytes != 16) return 0;

    const uint64_t image = in->image_end_pa - in->phys_base;
    const uint64_t limit = in->mem_size - suffix;
    if (image > limit) return 0;
    /* limit is page-aligned and strictly below UINT64_MAX - mask. */
    const uint64_t disk = (image + mask) & ~mask;
    if (disk > limit) return 0;
    const uint64_t tree = disk + SWEET_LAB_DISK_BYTES;
    const uint64_t args = tree + page;
    const uint64_t top = args + page;
    const uint64_t first = in->phys_base + disk;
    const uint64_t end = in->phys_base + tree;

    if (in->tree_va != in->virt_base + tree ||
        in->args_pa != in->phys_base + args ||
        in->top_pa != in->phys_base + top ||
        in->disk_pa != first || in->disk_bytes != end - first) return 0;

    out->reserved_start = first;
    out->reserved_end = end;
    return 1;
}
