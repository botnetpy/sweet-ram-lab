/* Host-only synthetic identification fields. No live readings. */
#include "facts.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { \
    fprintf(stderr, "CPU field check failed at line %d: %s\n", __LINE__, #x); \
    exit(EXIT_FAILURE); \
} } while (0)

static void missing(void)
{
    struct sweet_cpu_snapshot s = {
        .isar1 = UINT64_C(0x01000010), .isar2 = 0,
        .mmfr0 = UINT64_C(0x100002), .available = SWEET_ID_ALL
    };
    struct sweet_cpu_facts f;
    sweet_cpu_facts(NULL,0,NULL);
    sweet_cpu_facts(&s,1,NULL);
    sweet_cpu_facts(&s,1,&f);
    CHECK(f.address.state == SWEET_FACT_YES && f.generic.state == SWEET_FACT_YES);
    CHECK(f.end_fits_16k == SWEET_FACT_YES);
    sweet_cpu_facts(NULL,1,&f);
    CHECK(f.address.state == SWEET_FACT_UNKNOWN && f.generic.state == SWEET_FACT_UNKNOWN);
    CHECK(f.address.kind == SWEET_AUTH_UNSPECIFIED && f.generic.encoding == 0);
    CHECK(!f.pa_bits && !f.output16_bits && f.end_fits_16k == SWEET_FACT_UNKNOWN);
    sweet_cpu_facts(NULL,0,&f);
    CHECK(f.end_fits_pa == SWEET_FACT_INVALID && f.end_fits_16k == SWEET_FACT_INVALID);
    for (unsigned mask = 0; mask <= SWEET_ID_ALL; ++mask) {
        s.available = mask;
        const enum sweet_fact_state p = (mask & 3u) == 3u ? SWEET_FACT_YES : SWEET_FACT_UNKNOWN;
        const enum sweet_fact_state m = (mask & 4u) ? SWEET_FACT_YES : SWEET_FACT_UNKNOWN;
        sweet_cpu_facts(&s,1,&f);
        CHECK(f.address.state == p && f.generic.state == p);
        CHECK(f.granule16 == m && f.pa_range == m);
        CHECK(f.end_fits_pa == m && f.end_fits_16k == m);
        CHECK(f.pa_bits == ((mask & 4u) ? 40u : 0u));
    }
    s.available |= 8u;
    sweet_cpu_facts(&s,1,&f);
    CHECK(f.address.state == SWEET_FACT_INVALID && f.generic.state == SWEET_FACT_INVALID);
    CHECK(f.granule16 == SWEET_FACT_INVALID && f.pa_range == SWEET_FACT_INVALID);
    CHECK(f.end_fits_pa == SWEET_FACT_INVALID && f.end_fits_16k == SWEET_FACT_INVALID);
    CHECK(!f.pa_bits && !f.output16_bits);
    s = (struct sweet_cpu_snapshot){.available = SWEET_ID_ALL};
    sweet_cpu_facts(&s,1,&f);
    CHECK(f.address.state == SWEET_FACT_NO && f.generic.state == SWEET_FACT_NO);
    CHECK(f.granule16 == SWEET_FACT_NO && f.pa_bits == 32);
    CHECK(f.end_fits_pa == SWEET_FACT_YES && f.end_fits_16k == SWEET_FACT_NO);
}

/* Enumerate every possible triple in each group. Verify the other group
 * independently with unrelated register bits set as a mask check. */
static void authentication(void)
{
    const enum sweet_auth_kind kinds[] = {
        SWEET_AUTH_QARMA5, SWEET_AUTH_IMPLEMENTATION_DEFINED, SWEET_AUTH_QARMA3
    };
    for (unsigned group = 0; group < 2; ++group) {
        for (unsigned bits = 0; bits < 4096; ++bits) {
            struct sweet_cpu_snapshot s = {
                .available = SWEET_ID_ALL,
                .isar1 = ~UINT64_C(0xff000ff0), .isar2 = ~UINT64_C(0xff00),
                .mmfr0 = UINT64_C(0x100001)
            };
            unsigned count = 0, bad = 0, value = 0, which = 0;
            for (unsigned i = 0; i < 3; ++i) {
                const unsigned v = (bits >> (4*i)) & 15u;
                if (v > (group ? 1u : 6u)) ++bad;
                if (v) { ++count; value = v; which = i; }
            }
            if (group == 0) {
                s.isar1 |= (uint64_t)(bits & 255u) << 4;
                s.isar2 |= (uint64_t)(bits >> 8) << 12;
                s.isar1 |= UINT64_C(1) << 28;
            } else {
                s.isar1 |= (uint64_t)(bits & 255u) << 24;
                s.isar2 |= (uint64_t)(bits >> 8) << 8;
                s.isar2 |= UINT64_C(3) << 12;
            }
            const struct sweet_cpu_snapshot original = s;
            struct sweet_cpu_facts f;
            sweet_cpu_facts(&s,1,&f);
            CHECK(s.isar1 == original.isar1 && s.isar2 == original.isar2 &&
                  s.mmfr0 == original.mmfr0 && s.available == original.available);
            const struct sweet_auth_fact a = group ? f.generic : f.address;
            const struct sweet_auth_fact b = group ? f.address : f.generic;
            CHECK(b.state == SWEET_FACT_YES && b.encoding == (group ? 3u : 1u));
            CHECK(b.kind == (group ? SWEET_AUTH_QARMA3 : SWEET_AUTH_IMPLEMENTATION_DEFINED));
            if (bad) CHECK(a.state == SWEET_FACT_RESERVED);
            else if (count > 1) CHECK(a.state == SWEET_FACT_CONFLICT);
            else if (!count) CHECK(a.state == SWEET_FACT_NO);
            else CHECK(a.state == SWEET_FACT_YES);
            if (count == 1 && !bad) {
                CHECK(a.kind == kinds[which] && a.encoding == value);
            } else {
                CHECK(a.kind == SWEET_AUTH_UNSPECIFIED && a.encoding == 0);
            }
        }
    }
}

static void bounds(void)
{
    static const unsigned width[16] = {32,36,40,42,44,48,52,56};
    struct sweet_cpu_facts f;
    for (unsigned p = 0; p < 16; ++p) {
        for (unsigned g = 0; g < 16; ++g) {
            struct sweet_cpu_snapshot s = {
                .available = SWEET_ID_MMFR0,
                .mmfr0 = ~UINT64_C(0x00f0000f) | ((uint64_t)g << 20) | p
            };
            sweet_cpu_facts(&s,0,&f);
            CHECK(f.end_fits_pa == SWEET_FACT_INVALID && f.end_fits_16k == SWEET_FACT_INVALID);
            CHECK(f.pa_bits == width[p]);
            CHECK(f.pa_range == (p < 8 ? SWEET_FACT_YES : SWEET_FACT_RESERVED));
            CHECK(f.granule16 == (!g ? SWEET_FACT_NO :
                                  g < 3 ? SWEET_FACT_YES : SWEET_FACT_RESERVED));
            if (!width[p]) {
                sweet_cpu_facts(&s,1,&f);
                CHECK(!f.output16_bits && f.end_fits_16k == SWEET_FACT_RESERVED);
                CHECK(f.end_fits_pa == SWEET_FACT_RESERVED);
                continue;
            }
            const uint64_t end = UINT64_C(1) << width[p];
            sweet_cpu_facts(&s,end,&f);
            CHECK(f.end_fits_pa == SWEET_FACT_YES);
            sweet_cpu_facts(&s,end+1,&f);
            CHECK(f.end_fits_pa == SWEET_FACT_NO);
            if (g != 1 && g != 2) {
                sweet_cpu_facts(&s,1,&f);
                CHECK(f.end_fits_16k == (g ? SWEET_FACT_RESERVED : SWEET_FACT_NO));
                CHECK(!f.output16_bits);
                continue;
            }
            unsigned bits = width[p];
            if (bits > 52) bits = 52;
            if (g == 1 && bits > 48) bits = 48;
            const uint64_t top = UINT64_C(1) << bits;
            sweet_cpu_facts(&s,top,&f);
            CHECK(f.output16_bits == bits && f.end_fits_16k == SWEET_FACT_YES);
            sweet_cpu_facts(&s,top+1,&f);
            CHECK(f.end_fits_16k == SWEET_FACT_NO);
            CHECK(f.end_fits_pa == (bits == width[p] ? SWEET_FACT_NO : SWEET_FACT_YES));
            sweet_cpu_facts(&s,UINT64_MAX,&f);
            CHECK(f.end_fits_pa == SWEET_FACT_NO && f.end_fits_16k == SWEET_FACT_NO);
        }
    }
}

int main(void)
{
    missing();
    authentication();
    bounds();
    printf("CPU snapshot checks passed: %u assertions, synthetic inputs only\n",checks);
    return 0;
}
