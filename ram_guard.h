/* Local safety predicates for a dedicated ARM64 RAM-root diagnostic.
 * Callers must stop on rejection. These functions perform no I/O. */
#ifndef SWEET_LAB_RAM_GUARD_H
#define SWEET_LAB_RAM_GUARD_H

#include <stdint.h>
#include <stddef.h>

#define SWEET_LAB_DISK_BYTES (UINT64_C(16) << 20)
#define SWEET_LAB_PAGE_BYTES UINT64_C(16384)
#define SWEET_LAB_INPUT_BYTES 608u
#if defined(SWEET_XNU_8796)
#define SWEET_LAB_XNU_BYTES 608u
#define SWEET_LAB_BOOT_BYTES 736u
#define SWEET_LAB_FLAGS_OFFSET 720u
#else
#define SWEET_LAB_XNU_BYTES 1024u
#define SWEET_LAB_BOOT_BYTES 1152u
#define SWEET_LAB_FLAGS_OFFSET 1136u
#endif

static inline int lab_exact_cmd(const char *buf, size_t len, size_t field_size)
{
    if (!buf || len != field_size ||
        (field_size != SWEET_LAB_INPUT_BYTES && field_size != SWEET_LAB_XNU_BYTES) ||
        buf[0]!='r' || buf[1]!='d' || buf[2]!='=' || buf[3]!='m' ||
        buf[4]!='d' || buf[5]!='0') return 0;
    for (size_t i=6; i<len; ++i) if (buf[i]) return 0;
    return 1;
}

static inline int lab_loader_cmd(const char *buf, size_t size)
{
    return lab_exact_cmd(buf, size, SWEET_LAB_INPUT_BYTES);
}

static inline int lab_xnu_cmd(const char *buf, size_t size)
{
    return lab_exact_cmd(buf, size, SWEET_LAB_XNU_BYTES);
}

/* The dedicated reservation must come from the validated bootloader map,
 * never from the descriptor being checked. End addresses are exclusive. */
static inline int lab_can_register(uint64_t descriptor_pa, uint64_t disk_len,
                                   size_t field_len, uint64_t reserved_start,
                                   uint64_t reserved_end, int prior_md0,
                                   int other_selector)
{
    return field_len == 16 && !other_selector && prior_md0 == -1 &&
        disk_len == SWEET_LAB_DISK_BYTES && descriptor_pa != 0 &&
        descriptor_pa == reserved_start && reserved_end > reserved_start &&
        reserved_end-reserved_start == disk_len &&
        !(reserved_start & (SWEET_LAB_PAGE_BYTES-1));
}

/* Account for the mapping used by the memory-disk driver. The expected
 * base is the kernel's translation of the checked physical reservation.
 * The device added, unit zero lookup and selected root must all agree. */
struct lab_md_result {
    int added_dev, lookup_dev, selected_dev, lookup_error, range_error;
    unsigned root_flags;
    uint64_t expected_va, actual_va, actual_len;
};
static inline int lab_bound_md0(const struct lab_md_result *r,
                                 const char *name, size_t capacity)
{
    return r && name && capacity >= 4 && !r->lookup_error && !r->range_error &&
        !r->root_flags && r->added_dev >= 0 && r->added_dev == r->lookup_dev &&
        r->added_dev == r->selected_dev && name[0]=='m' && name[1]=='d' &&
        name[2]=='0' && name[3]==0 && r->expected_va != 0 &&
        !(r->expected_va & (SWEET_LAB_PAGE_BYTES-1)) &&
        r->expected_va == r->actual_va && r->actual_len == SWEET_LAB_DISK_BYTES &&
        r->actual_len <= UINT64_MAX - r->actual_va;
}

static inline int lab_mount_passed(int err, unsigned attempt)
{
    return attempt == 1 && err == 0;
}
#endif
