/* Read-only checks for the SweetTest volume. No result proves authenticity. */
#ifndef SWEET_HFSX_H
#define SWEET_HFSX_H
#include <stddef.h>

enum sweet_hfsx_state {
    SWEET_HFSX_INVALID = 0,
    SWEET_HFSX_DIAGNOSTIC = 1, /* ad hoc only, reject for the protected trial */
    SWEET_HFSX_CANDIDATE = 2   /* still requires external trust and a VFS */
};

/* Exclusive immutable mapping of the complete root must already be verified.
 * Caller must compare the result explicitly with SWEET_HFSX_CANDIDATE. */
enum sweet_hfsx_state sweet_hfsx_preflight(const void *image, size_t bytes);
#endif
