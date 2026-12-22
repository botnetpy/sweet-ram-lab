#ifndef SWEET_ADT_H
#define SWEET_ADT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The caller owns an immutable, readable n-byte buffer for this call.
 * A return of 1 checks the lab profile only. It confers no trust. */
int sweet_adt_check(const void *tree, size_t n);
int sweet_adt_check_bank(const void *tree, size_t n, uint64_t expected_base,
                         uint64_t expected_size, uint64_t expected_top);
/* Before PE initialization on the non-SPTM ARM64 path only. */
int sweet_adt_check_seeded_bank(const void *tree, size_t n, uint64_t expected_base,
                                uint64_t expected_size, uint64_t expected_top);

#ifdef __cplusplus
}
#endif

#endif
