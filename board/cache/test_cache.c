#if !defined(SWEET_HOST_TEST) || !defined(__x86_64__)
#error Run only in the Intel macOS host test job
#endif
#include "cache_span.h"
#include <stdio.h>
#include <stdlib.h>

#define CTR_64 (UINT64_C(4) << 16)
#define HIGH UINT64_C(0xffff800002000000)
static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { \
    fprintf(stderr, "SWEET cache test failed at %d\n", __LINE__); abort(); \
} } while (0)

static void check_range(uintptr_t base, size_t bytes)
{
    struct sweet_cache_span region;
    if (bytes == 0) {
        CHECK(sweet_cache_plan(base,bytes,CTR_64,&region) == SWEET_EMPTY);
        return;
    }
    CHECK(sweet_cache_plan(base,bytes,CTR_64,&region) == SWEET_READY);
    /* Independent reference by quotient and remainder. Bounded fixtures. */
    const size_t lines = ((base % 64) + bytes + 63) / 64;
    for (size_t i = 0; i < lines; ++i) {
        CHECK(region.current == (base / 64 + i) * 64);
        CHECK(sweet_cache_next(&region) == (i + 1 < lines));
    }
    CHECK(region.last == region.current);
    CHECK(!sweet_cache_next(&region));
}

int main(void)
{
    for (unsigned off = 0; off < 64; ++off) {
        for (unsigned n = 0; n <= 193; ++n) check_range(HIGH + off,n);
        check_range(HIGH + off,16384);
        check_range(UINTPTR_MAX - off,off + 1);
        struct sweet_cache_span s;
        CHECK(sweet_cache_plan(UINTPTR_MAX - off,off + 2,CTR_64,&s) == SWEET_INVALID);
    }
    check_range(0,1);
    check_range(UINTPTR_MAX,0);
    check_range(UINTPTR_MAX - 16383,16384);
    check_range(UINT64_C(0xffffffff),2);
    struct sweet_cache_span s;
    CHECK(sweet_cache_plan(0,1,CTR_64,NULL) == SWEET_INVALID);
    CHECK(sweet_cache_plan(2,SIZE_MAX,CTR_64,&s) == SWEET_INVALID);
    CHECK(sweet_cache_plan(1,SIZE_MAX,CTR_64,&s) == SWEET_READY);
    CHECK(s.current == 0 && s.last == UINTPTR_MAX - 63);
    for (unsigned enc = 0; enc != 16; ++enc) {
        const uint64_t ctr = (UINT64_MAX ^ (UINT64_C(15) << 16)) | ((uint64_t)enc << 16);
        CHECK(sweet_cache_plan(HIGH,128,ctr,&s) == (enc == 4 ? SWEET_READY : SWEET_INVALID));
    }
    printf("SWEET cache range checks passed %u assertions, synthetic only\n",checks);
    return 0;
}
