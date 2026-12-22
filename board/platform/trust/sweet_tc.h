/* Structural checks and raw membership only. No authorization. */
#ifndef SWEET_TC_H
#define SWEET_TC_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Explicit lab resource limit. Not an assertion about Apple's loader. */
#define SWEET_TC_MAX_ENTRIES 65536u

enum sweet_tc_status {
    SWEET_TC_STRUCTURAL_ONLY = 0,
    SWEET_TC_NULL,
    SWEET_TC_BAD_SIZE,
    SWEET_TC_UNSUPPORTED_VERSION,
    SWEET_TC_BAD_COUNT,
    SWEET_TC_EMPTY_UUID,
    SWEET_TC_EMPTY_ID,
    SWEET_TC_UNKNOWN_TYPE,
    SWEET_TC_UNKNOWN_FLAGS,
    SWEET_TC_UNSUPPORTED_CATEGORY,
    SWEET_TC_RESERVED_BYTE,
    SWEET_TC_DUPLICATE_ID,
    SWEET_TC_DESCENDING_ID
};

/*
 * Supply one stable, readable, immutable byte span of exactly size bytes.
 * The result describes format only. No return value proves authenticity,
 * trusted origin, signing validity, identity, provenance or eligibility.
 * A separate authenticated consumer would need independent verification.
 */
enum sweet_tc_status sweet_tc_validate(const void *raw, size_t size);

enum sweet_tc_match {
    SWEET_TC_MALFORMED = -1,
    SWEET_TC_ABSENT = 0,
    SWEET_TC_PRESENT = 1
};

/* Revalidates the entire module. The immutable 20-byte identifier is
 * matched byte-for-byte, without interpreting metadata. Presence alone
 * grants nothing. Compare explicitly, as MALFORMED is also nonzero. */
enum sweet_tc_match sweet_tc_contains(const void *raw, size_t size,
                                      const void *identifier, size_t id_size);

#ifdef __cplusplus
}
#endif
#endif
