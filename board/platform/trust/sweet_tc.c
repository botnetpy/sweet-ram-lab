/* Original bounded reader for a narrow subset of Apple's published raw
 * module layouts. It has no trust state, allocation, I/O or side effects. */
#include "sweet_tc.h"
#include <stdint.h>

enum {
    HEADER_SIZE = 24,
    UUID_SIZE = 16,
    ID_SIZE = 20,
    V1_STRIDE = 22,
    V2_STRIDE = 24
};

_Static_assert(SWEET_TC_MAX_ENTRIES <= (SIZE_MAX - HEADER_SIZE) / V2_STRIDE,
               "entry budget cannot fit in size_t");

static uint32_t little_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int empty_bytes(const unsigned char *p, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (p[i] != 0) {
            return 0;
        }
    }
    return 1;
}

static int order_ids(const unsigned char *earlier, const unsigned char *later)
{
    /* Identifiers are opaque unsigned byte strings. Metadata cannot break ties. */
    for (size_t i = 0; i < ID_SIZE; ++i) {
        if (earlier[i] != later[i]) {
            return (int)earlier[i] - (int)later[i];
        }
    }
    return 0;
}

enum sweet_tc_status sweet_tc_validate(const void *raw, size_t size)
{
    if (!raw) {
        return SWEET_TC_NULL;
    }
    if (size < HEADER_SIZE || size > HEADER_SIZE + SWEET_TC_MAX_ENTRIES * V2_STRIDE) {
        return SWEET_TC_BAD_SIZE;
    }

    const unsigned char *p = raw;
    const uint32_t version = little_u32(p);
    if (version != 1u && version != 2u) {
        return SWEET_TC_UNSUPPORTED_VERSION;
    }
    const size_t stride = version == 1u ? V1_STRIDE : V2_STRIDE;
    const uint32_t count = little_u32(p + 20);
    const size_t body = size - HEADER_SIZE;
    if (count == 0 || count > SWEET_TC_MAX_ENTRIES) {
        return SWEET_TC_BAD_COUNT;
    }
    /* Bound the cursor before forming entry pointers. No unchecked product
     * of attacker-supplied lengths and no optional suffix bytes. */
    if (body % stride != 0 || body / stride != count) {
        return SWEET_TC_BAD_SIZE;
    }
    if (empty_bytes(p + 4, UUID_SIZE)) {
        return SWEET_TC_EMPTY_UUID;
    }

    const unsigned allowed_flags = version == 1u ? 1u : 3u;
    const unsigned char *entry = p + HEADER_SIZE;
    for (uint32_t i = 0; i < count; ++i, entry += stride) {
        if (empty_bytes(entry, ID_SIZE)) {
            return SWEET_TC_EMPTY_ID;
        }
        /* Recognize the four public type tags without evaluating a digest. */
        if (entry[20] < 1u || entry[20] > 4u) {
            return SWEET_TC_UNKNOWN_TYPE;
        }
        if (((unsigned)entry[21] & ~allowed_flags) != 0u) {
            return SWEET_TC_UNKNOWN_FLAGS;
        }
        if (version == 2u) {
            if (entry[22] != 0) {
                return SWEET_TC_UNSUPPORTED_CATEGORY;
            }
            if (entry[23] != 0) {
                return SWEET_TC_RESERVED_BYTE;
            }
        }
        if (i != 0u) {
            int order = order_ids(entry - stride, entry);
            if (order == 0) {
                return SWEET_TC_DUPLICATE_ID;
            }
            if (order > 0) {
                return SWEET_TC_DESCENDING_ID;
            }
        }
    }
    return SWEET_TC_STRUCTURAL_ONLY;
}

enum sweet_tc_match sweet_tc_contains(const void *raw, size_t size,
                                      const void *identifier, size_t id_size)
{
    if (sweet_tc_validate(raw, size) != SWEET_TC_STRUCTURAL_ONLY ||
        !identifier || id_size != ID_SIZE || empty_bytes(identifier, ID_SIZE)) {
        return SWEET_TC_MALFORMED;
    }
    const unsigned char *p = raw;
    const size_t stride = little_u32(p) == 1u ? V1_STRIDE : V2_STRIDE;
    /* The byte extent bounds every search offset, independently of count. */
    size_t lo = 0;
    size_t hi = (size - HEADER_SIZE) / stride;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        int order = order_ids(p + HEADER_SIZE + mid * stride, identifier);
        if (order < 0) {
            lo = mid + 1;
        } else if (order > 0) {
            hi = mid;
        } else {
            return SWEET_TC_PRESENT;
        }
    }
    return SWEET_TC_ABSENT;
}
