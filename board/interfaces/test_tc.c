/* Synthetic raw spans only. This test never supplies a security provider,
 * registers a cache or creates an authorization token. */
#include <TrustCache/API.h>

#define CHECK(expr) do { if (!(expr)) return 1 + (__LINE__ % 251); } while (0)

#ifndef __cplusplus
typedef void (*init_signature)(TrustCacheRuntime_t *, TrustCacheMutableRuntime_t *,
                               bool, bool, bool, const struct _img4_runtime *);
_Static_assert(_Generic(&trustCacheInitializeRuntime, init_signature: 1, default: 0),
               "caller and initializer must agree");
#define EMPTY {0}
#else
#define EMPTY {}
#endif

static bool cleared(const TrustCache_t *v)
{
    if (v->payload || v->length || v->type != kTCTypeInvalid ||
        v->capabilities != kTCCapabilityNone || v->version || v->entries) return false;
    for (size_t i = 0; i < kUUIDSize; ++i) if (v->uuid[i]) return false;
    return true;
}

int main(void)
{
    TrustCacheRuntime_t rt = EMPTY;
    TrustCacheMutableRuntime_t state = EMPTY;
    TrustCache_t view;
    uint8_t storage[74] = EMPTY;
    uint8_t id[kTCEntryHashSize] = EMPTY;
    uint8_t *p = storage + 1;
    id[0] = 1;

    CHECK(!sweet_tc_runtime_prepare(NULL, &state, false, false, false, NULL));
    CHECK(!sweet_tc_runtime_prepare(&rt, NULL, false, false, false, NULL));
    for (unsigned flags = 0; flags < 8; ++flags) {
        CHECK(!sweet_tc_runtime_prepare(&rt, &state, (flags & 1u) != 0,
              (flags & 2u) != 0, (flags & 4u) != 0, NULL));
        CHECK(!rt.image4RT && !rt.mutableRT && !rt.primary && !rt.secondary &&
              !rt.allowEngineeringTC && !rt.allowSecondStaticTC && !rt.allowLegacyTC);
        CHECK(!state.modules && !state.count);
    }
    CHECK(sweet_tc_view_open(NULL, p, 0) == SWEET_TC_NULL);
    CHECK(sweet_tc_view_open(&view, NULL, 0) == SWEET_TC_NULL && cleared(&view));
    CHECK(sweet_tc_view_query(NULL, id, sizeof(id)) == SWEET_TC_MALFORMED);

    for (uint32_t version = 1; version <= 2; ++version) {
        const size_t stride = version == 1u ? 22u : 24u;
        const size_t length = 24u + 2 * stride;
        for (size_t i = 0; i < sizeof(storage); ++i) storage[i] = 0;
        p[0] = (uint8_t)version;
        for (size_t i = 0; i < kUUIDSize; ++i) p[4 + i] = (uint8_t)(i + 1);
        p[20] = 2;
        p[24] = 1;
        p[24 + stride] = 3;
        p[44] = 2;
        p[44 + stride] = 2;
        CHECK(sweet_tc_view_open(&view, p, length) == SWEET_TC_STRUCTURAL_ONLY);
        CHECK(view.type == kTCTypeInvalid && view.capabilities == kTCCapabilityNone);
        CHECK(view.payload == p && view.length == length);
        CHECK(view.version == version && view.entries == 2);
        for (size_t i = 0; i < kUUIDSize; ++i) CHECK(view.uuid[i] == p[4 + i]);

        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_PRESENT);
        id[0] = 2;
        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_ABSENT);
        id[0] = 3;
        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_PRESENT);
        id[0] = 1;
        CHECK(sweet_tc_view_query(&view, NULL, sizeof(id)) == SWEET_TC_MALFORMED);
        CHECK(sweet_tc_view_query(&view, id, sizeof(id) - 1) == SWEET_TC_MALFORMED);
        CHECK(sweet_tc_view_query(&view, id, SIZE_MAX) == SWEET_TC_MALFORMED);

        /* Header mismatches and malformed records after the match. */
        for (size_t i = 0; i < kUUIDSize; ++i) {
            view.uuid[i] ^= 1;
            CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_MALFORMED);
            view.uuid[i] ^= 1;
        }
        p[20] = 1;
        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_MALFORMED);
        p[20] = 2;
        p[0] = 3;
        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_MALFORMED);
        p[0] = (uint8_t)version;
        p[44 + stride] = 0;
        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_MALFORMED);
        p[44 + stride] = 2;
        view.length = SIZE_MAX;
        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_MALFORMED);
        view.length = length;
        view.type = kTCTypeStatic;
        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_MALFORMED);

        for (size_t n = 0; n < length; ++n) {
            CHECK(sweet_tc_view_open(&view, p, length) == SWEET_TC_STRUCTURAL_ONLY);
            CHECK(sweet_tc_view_open(&view, p, n) != SWEET_TC_STRUCTURAL_ONLY);
            CHECK(cleared(&view));
        }
        CHECK(sweet_tc_view_open(&view, p, length + 1) == SWEET_TC_BAD_SIZE);
        CHECK(sweet_tc_view_open(&view, p, SIZE_MAX) == SWEET_TC_BAD_SIZE);
        CHECK(cleared(&view));
        CHECK(sweet_tc_view_query(&view, id, sizeof(id)) == SWEET_TC_MALFORMED);
    }
    return 0;
}
