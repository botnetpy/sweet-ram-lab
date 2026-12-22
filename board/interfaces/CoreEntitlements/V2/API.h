/* SWEET source contract for restricted entitlement queries.
 * This representation is incompatible with prebuilt CoreEntitlements,
 * AMFI, monitor and Apple machine implementations. No Apple ABI, signature
 * validation, policy decisions or kernel provider registration are supplied.
 */
#ifndef SWEET_SOURCE_ENTITLEMENTS_V2_API_H
#define SWEET_SOURCE_ENTITLEMENTS_V2_API_H

#if !defined(SWEET_SOURCE_CONTRACT) || SWEET_SOURCE_CONTRACT != 1 || defined(KERNEL)
#error SWEET entitlement contexts require an explicit source contract build
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#if __has_include(<ptrcheck.h>)
#include <ptrcheck.h>
#endif
#include <CoreEntitlements/CoreEntitlements.h>

#ifdef __cplusplus
extern "C" {
#endif
#include <sweet_entitlements.h>

enum {
    SWEET_CE_SNAPSHOT_LIMIT = 256,
    SWEET_CE_EMPTY_DICTIONARY = 1,
    SWEET_CE_NONEMPTY_DICTIONARY = 2
};

/* Copy by value only between components built from this same definition.
 * There are no borrowed pointers or hidden allocations. The caller must
 * supply a unique nonzero subject and generation from its trusted state,
 * protect this entire object against mutation after successful construction,
 * and retire all copies when the binding changes. The numbers alone cannot
 * authenticate an image or detect replay of the caller's own state. */
typedef struct sweet_ce_context {
    uint64_t subject;
    uint64_t generation;
    uint32_t length;
    uint32_t shape;
    uint8_t snapshot[SWEET_CE_SNAPSHOT_LIMIT];
} CEContext_t;

static inline void
sweet_ce_clear(CEContext_t *ctx)
{
    if (!ctx) return;
    ctx->shape = 0;
    ctx->length = 0;
    ctx->subject = 0;
    ctx->generation = 0;
    for (size_t i = 0; i < sizeof(ctx->snapshot); ++i) ctx->snapshot[i] = 0;
}

/* The inputs must be readable and stable throughout the call. Initialize
 * fresh, writable storage disjoint from the input. A failed construction
 * leaves an invalid object. A successful result describes syntax only. */
static inline int
sweet_ce_create(CEContext_t *out, uint64_t subject, uint64_t generation,
                const uint8_t *blob, size_t bytes)
{
    if (!out) return SWEET_CE_REJECTED;
    sweet_ce_clear(out);
    if (!subject || !generation || !blob || bytes < 15 ||
        bytes > sizeof(out->snapshot)) return SWEET_CE_REJECTED;
    for (size_t i = 0; i < bytes; ++i) out->snapshot[i] = blob[i];
    if (sweet_entitlements_check(out->snapshot, bytes) != SWEET_CE_STRUCTURE_ONLY) {
        sweet_ce_clear(out);
        return SWEET_CE_REJECTED;
    }
    out->subject = subject;
    out->generation = generation;
    out->length = (uint32_t)bytes;
    out->shape = sweet_entitlements_check_empty(out->snapshot, bytes) == SWEET_CE_STRUCTURE_ONLY
        ? SWEET_CE_EMPTY_DICTIONARY : SWEET_CE_NONEMPTY_DICTIONARY;
    return SWEET_CE_STRUCTURE_ONLY;
}

/* Re-read the expected binding from the caller, including the entire
 * current DER slot. An equal length or a matching key alone is insufficient.
 * Never use the context's own snapshot as the independent current input. */
static inline int
sweet_ce_revalidate(const CEContext_t *ctx, uint64_t subject, uint64_t generation,
                    const uint8_t *current, size_t bytes)
{
    if (!ctx || !subject || !generation || !current || bytes < 15 ||
        bytes > sizeof(ctx->snapshot) || bytes != ctx->length ||
        ctx->subject != subject || ctx->generation != generation ||
        current == ctx->snapshot) return SWEET_CE_REJECTED;
    for (size_t i = 0; i < bytes; ++i) {
        if (current[i] != ctx->snapshot[i]) return SWEET_CE_REJECTED;
    }
    if (sweet_entitlements_check(ctx->snapshot, bytes) != SWEET_CE_STRUCTURE_ONLY)
        return SWEET_CE_REJECTED;
    const uint32_t shape =
        sweet_entitlements_check_empty(ctx->snapshot, bytes) == SWEET_CE_STRUCTURE_ONLY
        ? SWEET_CE_EMPTY_DICTIONARY : SWEET_CE_NONEMPTY_DICTIONARY;
    return ctx->shape == shape ? SWEET_CE_STRUCTURE_ONLY : SWEET_CE_REJECTED;
}

/* The only supported public query operation is one static dictionary-key
 * selection. Check the opcode before inspecting its tagged union. Reject
 * dynamic pointers, compound expressions and values of other types.
 * The result is a SWEET_CE_BOOL_* syntax observation or SWEET_CE_REJECTED.
 * None of these enum values may be treated as permission to execute. */
static inline int
sweet_ce_read_boolean(const CEContext_t *ctx, uint64_t subject, uint64_t generation,
                      const uint8_t *current, size_t bytes,
                      const CEQueryOperation_t *query, size_t count)
{
    if (!query || count != 1 || query->opcode != kCEOpSelectKey ||
        sweet_ce_revalidate(ctx, subject, generation, current, bytes) !=
            SWEET_CE_STRUCTURE_ONLY) return SWEET_CE_REJECTED;
    const CEStaticBuffer *key = &query->parameters.stringParameter;
    if (!key->length || key->length > sizeof(key->data)) return SWEET_CE_REJECTED;
    return sweet_entitlements_read_boolean(ctx->snapshot, bytes, key->data, key->length);
}

#ifdef __cplusplus
}
#endif
#endif
