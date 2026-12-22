/* Unsigned synthetic byte patterns only. No real binaries, hashes or UUIDs. */
#include "sweet_tc.h"
#include <stdint.h>
#if __STDC_HOSTED__
#include <stdio.h>
#endif

#define CHECK(expr) do { ++checks; if (!(expr)) return 1 + (__LINE__ % 255); } while (0)

static void fill(unsigned char *p, size_t n, unsigned char value)
{
    for (size_t i = 0; i < n; ++i) {
        p[i] = value;
    }
}

int main(void)
{
    unsigned checks = 0;
    /* Deliberately unaligned, with a sentinel beyond the reported span. */
    unsigned char storage[104];
    unsigned char *p = storage + 1;
    unsigned char key[21];
    fill(storage, sizeof(storage), 0);
    fill(key, sizeof(key), 0);
    CHECK(sweet_tc_validate(NULL, 0) == SWEET_TC_NULL);
    CHECK(sweet_tc_validate(NULL, 24) == SWEET_TC_NULL);
    CHECK(sweet_tc_validate(p, SIZE_MAX) == SWEET_TC_BAD_SIZE);
    CHECK(sweet_tc_validate(p, 24) == SWEET_TC_UNSUPPORTED_VERSION);
    CHECK(sweet_tc_contains(NULL, 0, key, 20) == SWEET_TC_MALFORMED);

    for (unsigned version = 1; version <= 2; ++version) {
        const size_t stride = version == 1 ? 22u : 24u;
        const size_t total = 24u + 3u * stride;
        fill(storage, sizeof(storage), 0);
        storage[0] = 0xa5;
        p[total] = 0xee;
        p[0] = (unsigned char)version;
        p[19] = 1;
        p[20] = 3;
        unsigned char *a = p + 24;
        unsigned char *b = a + stride;
        unsigned char *c = b + stride;
        a[0] = 1;
        b[0] = 0x80;
        c[0] = 0xfe;
        a[20] = b[20] = c[20] = 2;
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_STRUCTURAL_ONLY);
        CHECK(sweet_tc_contains(p, total, a, 20) == SWEET_TC_PRESENT);
        CHECK(sweet_tc_contains(p, total, b, 20) == SWEET_TC_PRESENT);
        CHECK(sweet_tc_contains(p, total, c, 20) == SWEET_TC_PRESENT);
        CHECK(sweet_tc_contains(p, total, NULL, 20) == SWEET_TC_MALFORMED);
        fill(key, sizeof(key), 0);
        CHECK(sweet_tc_contains(p, total, key, 20) == SWEET_TC_MALFORMED);
        key[19] = 1;
        CHECK(sweet_tc_contains(p, total, key, 20) == SWEET_TC_ABSENT);
        key[19] = 0;
        key[0] = 0xff;
        CHECK(sweet_tc_contains(p, total, key, 20) == SWEET_TC_ABSENT);
        key[0] = 0x81;
        CHECK(sweet_tc_contains(p, total, key, 20) == SWEET_TC_ABSENT);
        key[0] = b[0];
        CHECK(sweet_tc_contains(p, total, key, 20) == SWEET_TC_PRESENT);
        CHECK(sweet_tc_contains(p, total, key, 19) == SWEET_TC_MALFORMED);
        CHECK(sweet_tc_contains(p, total, key, 21) == SWEET_TC_MALFORMED);
        CHECK(sweet_tc_contains(p, total, key, SIZE_MAX) == SWEET_TC_MALFORMED);
        for (size_t i = 0; i < total; ++i) {
            CHECK(sweet_tc_validate(p, i) != SWEET_TC_STRUCTURAL_ONLY);
            CHECK(sweet_tc_contains(p, i, a, 20) == SWEET_TC_MALFORMED);
        }
        CHECK(sweet_tc_validate(p, total + 1) == SWEET_TC_BAD_SIZE);
        CHECK(sweet_tc_contains(p, total + 1, a, 20) == SWEET_TC_MALFORMED);

        /* Every byte must participate in unsigned lexicographic order. */
        for (size_t i = 0; i < 20; ++i) {
            fill(a, 20, 0);
            fill(b, 20, 0);
            a[i] = 0x7f;
            b[i] = 0x80;
            CHECK(sweet_tc_validate(p, total) == SWEET_TC_STRUCTURAL_ONLY);
            CHECK(sweet_tc_contains(p, total, b, 20) == SWEET_TC_PRESENT);
            a[i] = 0x81;
            CHECK(sweet_tc_validate(p, total) == SWEET_TC_DESCENDING_ID);
            a[i] = b[i];
            a[20] = 1;
            CHECK(sweet_tc_validate(p, total) == SWEET_TC_DUPLICATE_ID);
            a[20] = 2;
        }
        fill(a, 20, 0);
        fill(b, 20, 0);
        a[0] = 1;
        b[0] = 0x80;
        c[0] = b[0];
        c[21] = 1;
        CHECK(sweet_tc_contains(p, total, a, 20) == SWEET_TC_MALFORMED);
        c[0] = 0x40;
        CHECK(sweet_tc_contains(p, total, a, 20) == SWEET_TC_MALFORMED);
        c[0] = 0;
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_EMPTY_ID);
        c[0] = 0xfe;
        c[21] = 0;
        for (unsigned t = 0; t < 256; ++t) {
            c[20] = (unsigned char)t;
            CHECK(sweet_tc_validate(p, total) ==
                  (t >= 1 && t <= 4 ? SWEET_TC_STRUCTURAL_ONLY : SWEET_TC_UNKNOWN_TYPE));
            c[20] = 2;
            c[21] = (unsigned char)t;
            unsigned ok = version == 1 ? t <= 1 : t <= 3;
            CHECK(sweet_tc_validate(p, total) ==
                  (ok ? SWEET_TC_STRUCTURAL_ONLY : SWEET_TC_UNKNOWN_FLAGS));
            CHECK(sweet_tc_contains(p, total, a, 20) ==
                  (ok ? SWEET_TC_PRESENT : SWEET_TC_MALFORMED));
            c[21] = 0;
            if (version == 2 && t > 0) {
                c[22] = (unsigned char)t;
                CHECK(sweet_tc_validate(p, total) == SWEET_TC_UNSUPPORTED_CATEGORY);
                c[22] = 0;
                c[23] = (unsigned char)t;
                CHECK(sweet_tc_validate(p, total) == SWEET_TC_RESERVED_BYTE);
                CHECK(sweet_tc_contains(p, total, a, 20) == SWEET_TC_MALFORMED);
                c[23] = 0;
            }
        }
        p[19] = 0;
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_EMPTY_UUID);
        p[19] = 1;
        p[0] = 3;
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_UNSUPPORTED_VERSION);
        p[0] = 0;
        p[3] = (unsigned char)version;
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_UNSUPPORTED_VERSION);
        p[3] = 0;
        p[0] = (unsigned char)version;
        p[20] = 0;
        CHECK(sweet_tc_validate(p, 24) == SWEET_TC_BAD_COUNT);
        p[23] = 3;
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_BAD_COUNT);
        p[23] = 0;
        p[20] = 1;
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_BAD_SIZE);
        CHECK(sweet_tc_validate(p, 24 + stride) == SWEET_TC_STRUCTURAL_ONLY);
        CHECK(sweet_tc_contains(p, 24 + stride, a, 20) == SWEET_TC_PRESENT);
        CHECK(sweet_tc_contains(p, 24 + stride, b, 20) == SWEET_TC_ABSENT);
        p[22] = 1;
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_BAD_COUNT);
        fill(p + 20, 4, 0xff);
        CHECK(sweet_tc_validate(p, total) == SWEET_TC_BAD_COUNT);
        CHECK(storage[0] == 0xa5 && p[total] == 0xee);
    }
#if __STDC_HOSTED__
    printf("%u trust-cache structural checks passed\n", checks);
#endif
    return checks > 0 ? 0 : 1;
}
