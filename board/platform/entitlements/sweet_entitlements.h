/* Read-only syntax checks and typed queries. No authorization or trust. */
#ifndef SWEET_ENTITLEMENTS_H
#define SWEET_ENTITLEMENTS_H

#include <stddef.h>
#include <stdint.h>

enum sweet_ce_status {
    SWEET_CE_REJECTED = -1,
    SWEET_CE_STRUCTURE_ONLY = 0,
    SWEET_CE_BOOL_ABSENT = 1,
    SWEET_CE_BOOL_FALSE = 2,
    SWEET_CE_BOOL_TRUE = 3
};

/* Pass exactly one complete, immutable DER entitlement CS_GenericBlob.
 * The caller owns the memory and must establish its readable extent.
 * A structural pass does not establish that the blob belongs to an image.
 * Compare the result to the named enum. Never use it as a permission bit.
 */
int sweet_entitlements_check(const uint8_t *blob, size_t bytes);
int sweet_entitlements_check_empty(const uint8_t *blob, size_t bytes);

/* Report only the declared value of a Boolean key. Pass its exact byte
 * span, excluding any C string terminator. Wrong type or malformed key,
 * dictionary or trailing data yields SWEET_CE_REJECTED. This is a typed
 * syntax result, never a policy decision. */
int sweet_entitlements_read_boolean(const uint8_t *blob, size_t bytes,
                                    const uint8_t *key, size_t key_bytes);

#endif
