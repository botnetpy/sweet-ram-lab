/* Kernel-side validation. The external monitor must verify ownership,
 * replay state and mappings itself. The receipt is an opaque handle to a
 * protected transaction. Neither its value nor this code proves trust. */
#ifndef SWEET_PAGES_H
#define SWEET_PAGES_H
#include <stdint.h>

enum sweet_page_op {
    SWEET_PIN = 1, SWEET_UNPIN, SWEET_CS_PROTECT, SWEET_CS_RELEASE
};
extern int sweet_vendor_change_pages(enum sweet_page_op op, uint64_t first,
    uint64_t length, unsigned writable, uint64_t *receipt);
extern int sweet_vendor_check_pages(enum sweet_page_op op, uint64_t first,
    uint64_t length, unsigned writable, uint64_t receipt);

static inline int
sweet_page_valid(enum sweet_page_op op, uint64_t first, uint64_t length,
                    unsigned writable)
{
    if (!first || !length || length > UINT64_MAX - first || writable > 1) return 0;
    switch (op) {
    case SWEET_PIN:
    case SWEET_UNPIN:
        if (writable) return 0;
        break;
    case SWEET_CS_PROTECT:
    case SWEET_CS_RELEASE:
        if ((first | length) & UINT64_C(0x3fff)) return 0;
        break;
    default:
        return 0;
    }
    return 1;
}

static inline int
sweet_checked_pages(enum sweet_page_op op, uint64_t first, uint64_t length,
                    unsigned writable)
{
    if (!sweet_page_valid(op, first, length, writable)) return 0;
    uint64_t receipt = 0;
    if (sweet_vendor_change_pages(op, first, length, writable, &receipt) || !receipt)
        return 0;
    return sweet_vendor_check_pages(op, first, length, writable, receipt) == 0;
}
#endif
