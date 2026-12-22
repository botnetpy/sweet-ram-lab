/* Extra SWEET-only gates. Pointer identity matters, copied operation
 * tables and unrelated disk drivers are not accepted. */
#ifndef SWEET_STORAGE_H
#define SWEET_STORAGE_H
#include "ram_guard.h"

/* Accept exactly the protected virtual md0 and a read direction. */
static inline int sweet_md_readable(int unit, int initialized, int readonly,
                                    int physical, int reading)
{
    return unit == 0 && initialized && readonly && !physical && reading;
}

static inline int sweet_md_block_in_range(uint64_t blk, unsigned sector)
{
    /* Permit an EOF read at the exclusive end. Check before multiplying. */
    return (sector == 512 || sector == 4096) && blk <= SWEET_LAB_DISK_BYTES / sector;
}

static inline int sweet_block_allowed(int index, const void *ops, const void *memory)
{
    return index == -1 && memory && ops == memory;
}

static inline int sweet_char_allowed(int index, const void *ops, const void *memory, int disk)
{
    if (!ops || !memory) return 0;
    return ops == memory ? index == -1 : !disk;
}

static inline int sweet_take_slot(unsigned *taken, int unit, uint64_t page,
                                  unsigned pages, int physical)
{
    if (!taken || unit != -1 || physical || !page || (page & 3u) ||
        pages != (SWEET_LAB_DISK_BYTES >> 12) ||
        page > ((UINT64_MAX - SWEET_LAB_DISK_BYTES) >> 12)) return 0;
    return __atomic_exchange_n(taken, 1u, __ATOMIC_ACQ_REL) == 0;
}
#endif
