/* SWEET source-built contract. All consumers must use this header together.
 * The project owns the layouts. No Apple AMFI binary ABI is claimed.
 * A raw cache view and a membership result never confer execution rights.
 */
#ifndef SWEET_TRUST_CACHE_API_H
#define SWEET_TRUST_CACHE_API_H
#if !defined(SWEET_SOURCE_CONTRACT) || SWEET_SOURCE_CONTRACT != 1
#error "TrustCache requires the SWEET source contract"
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <TrustCache/SweetPolicy.h>
#include <sweet_tc.h>

/* Apple declares this tag in EXTERNAL_HEADERS/img4/firmware.h. */
struct _img4_runtime;

#ifdef __cplusplus
static_assert(kUUIDSize == 16 && kTCEntryHashSize == 20, "unsupported wire sizes");
extern "C" {
#else
_Static_assert(kUUIDSize == 16 && kTCEntryHashSize == 20, "unsupported wire sizes");
#endif

/* The payload owner guarantees an immutable, readable span for the entire
 * lifetime of the view. It must outlive any reference or token. */
typedef struct sweet_tc_module {
    const uint8_t *payload;
    size_t length;
    uint8_t uuid[kUUIDSize];
    uint32_t version;
    uint32_t entries;
    TCType_t type;
    TCCapabilities_t capabilities;
} TrustCache_t;

/* Only an independent protected provider may create or consume these.
 * The XNU monitor path transmits two references. No raw reader issues one. */
typedef struct sweet_tc_token {
    const TrustCache_t *trustCache;
    const void *trustCacheEntry;
} TrustCacheQueryToken_t;

/* A future authenticated provider owns this vector and serializes updates
 * under the XNU runtime lock. The reader never populates it. */
typedef struct sweet_tc_mutable_runtime {
    const TrustCache_t *modules;
    size_t count;
} TrustCacheMutableRuntime_t;

/* Only the platform can supply read-only-late storage and enforce lockdown. */
typedef struct sweet_tc_runtime {
    const struct _img4_runtime *image4RT;
    TrustCacheMutableRuntime_t *mutableRT;
    const TrustCache_t *primary;
    const TrustCache_t *secondary;
    bool allowSecondStaticTC;
    bool allowEngineeringTC;
    bool allowLegacyTC;
} TrustCacheRuntime_t;

/* Single boot CPU. The caller must supply distinct, zero-initialized storage
 * and the platform's real Image4 runtime. Do not reset live policy on error.
 * Retaining its address does not authenticate any input or install AMFI. */
static inline bool
sweet_tc_runtime_prepare(TrustCacheRuntime_t *rt, TrustCacheMutableRuntime_t *state,
                         bool second, bool engineering, bool legacy,
                         const struct _img4_runtime *image4)
{
    if (!rt || !state || !image4 || engineering || legacy ||
        rt->image4RT || rt->mutableRT || rt->primary || rt->secondary ||
        rt->allowSecondStaticTC || rt->allowEngineeringTC || rt->allowLegacyTC ||
        state->modules || state->count) return false;

    state->modules = NULL;
    state->count = 0;
    rt->primary = NULL;
    rt->secondary = NULL;
    rt->allowSecondStaticTC = second;
    rt->allowEngineeringTC = false;
    rt->allowLegacyTC = false;
    rt->mutableRT = state;
    rt->image4RT = image4;
    return true;
}

/* XNU's bootstrap call has no status channel. Invalid initial state must
 * stop here. There is no fallback to an unprotected or legacy runtime. */
static inline void
trustCacheInitializeRuntime(TrustCacheRuntime_t *rt, TrustCacheMutableRuntime_t *state,
                            bool second, bool engineering, bool legacy,
                            const struct _img4_runtime *image4)
{
    if (!sweet_tc_runtime_prepare(rt, state, second, engineering, legacy, image4))
        __builtin_trap();
}

static inline uint32_t
sweet_tc_read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Open an exact raw span in independent caller-owned scratch space. The
 * destination must not alias the span or a provider's registered module.
 * Failed opens erase any previous view. The wire schema is 4 + 16 + 4. */
static inline enum sweet_tc_status
sweet_tc_view_open(TrustCache_t *out, const uint8_t *raw, size_t length)
{
    enum sweet_tc_status status;
    if (!out) return SWEET_TC_NULL;
    out->payload = NULL;
    out->length = 0;
    out->type = kTCTypeInvalid;
    out->capabilities = kTCCapabilityNone;
    out->version = 0;
    out->entries = 0;
    for (size_t i = 0; i < kUUIDSize; ++i) out->uuid[i] = 0;

    status = sweet_tc_validate(raw, length);
    if (status != SWEET_TC_STRUCTURAL_ONLY) return status;
    out->payload = raw;
    out->length = length;
    out->version = sweet_tc_read_le32(raw);
    out->entries = sweet_tc_read_le32(raw + 20);
    for (size_t i = 0; i < kUUIDSize; ++i) out->uuid[i] = raw[4 + i];
    return SWEET_TC_STRUCTURAL_ONLY;
}

/* Reject stale metadata and any view promoted to an authoritative type.
 * Compare the result explicitly with SWEET_TC_PRESENT. The parser checks
 * every record, even after finding a matching identifier. */
static inline enum sweet_tc_match
sweet_tc_view_query(const TrustCache_t *view, const uint8_t *identifier,
                    size_t identifier_length)
{
    const uint8_t *raw;
    size_t stride;
    if (!view || !view->payload || !identifier || identifier_length != kTCEntryHashSize ||
        view->type != kTCTypeInvalid || view->capabilities != kTCCapabilityNone ||
        (view->version != 1u && view->version != 2u) ||
        !view->entries || view->entries > SWEET_TC_MAX_ENTRIES) return SWEET_TC_MALFORMED;
    raw = view->payload;
    stride = view->version == 1u ? 22u : 24u;
    if (view->length < 24u || (view->length - 24u) % stride ||
        (view->length - 24u) / stride != view->entries ||
        sweet_tc_read_le32(raw) != view->version ||
        sweet_tc_read_le32(raw + 20) != view->entries) return SWEET_TC_MALFORMED;
    for (size_t i = 0; i < kUUIDSize; ++i)
        if (view->uuid[i] != raw[4 + i]) return SWEET_TC_MALFORMED;
    return sweet_tc_contains(raw, view->length, identifier, identifier_length);
}

#ifdef __cplusplus
}
#endif
#endif
