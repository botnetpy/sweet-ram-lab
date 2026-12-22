#include <stdio.h>
#include "storage.h"

int main(void)
{
    unsigned taken = 0, a = 123, b = 123, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "gate %d\n", __LINE__); return 1; } } while (0)
    CHECK(sweet_block_allowed(-1, &a, &a));
    CHECK(!sweet_block_allowed(-1, &a, &b));
    CHECK(!sweet_block_allowed(-1, NULL, NULL));
    CHECK(!sweet_block_allowed(1, &a, &a));
    CHECK(sweet_char_allowed(-1, &a, &a, 1));
    CHECK(!sweet_char_allowed(3, &a, &a, 1));
    CHECK(!sweet_char_allowed(-1, &b, &a, 1));
    CHECK(!sweet_char_allowed(-1, NULL, &a, 0));
    CHECK(sweet_char_allowed(2, &b, &a, 0));
    CHECK(!sweet_take_slot(NULL,-1,4,4096,0));
    CHECK(!sweet_take_slot(&taken,0,4,4096,0));
    CHECK(!sweet_take_slot(&taken,-1,4,4096,1));
    CHECK(!sweet_take_slot(&taken,-1,0,4096,0));
    CHECK(!sweet_take_slot(&taken,-1,3,4096,0));
    CHECK(!sweet_take_slot(&taken,-1,4,4095,0));
    CHECK(!sweet_take_slot(&taken,-1,4,4097,0));
    CHECK(!sweet_take_slot(&taken,-1,(UINT64_MAX >> 12)-3,4096,0));
    CHECK(taken == 0);
    CHECK(sweet_take_slot(&taken,-1,4,4096,0));
    CHECK(!sweet_take_slot(&taken,-1,4,4096,0));
    CHECK(!sweet_take_slot(&taken,-1,8192,4096,0));
    for (int unit=-1; unit<3; ++unit) {
        for (unsigned flags=0; flags<16; ++flags)
            CHECK(sweet_md_readable(unit,flags&1,flags&2,flags&4,flags&8)
                  == (unit==0 && flags==11));
    }
    for (unsigned sector=512; sector<=4096; sector*=8) {
        uint64_t end=SWEET_LAB_DISK_BYTES/sector;
        CHECK(sweet_md_block_in_range(0,sector));
        CHECK(sweet_md_block_in_range(end-1,sector));
        CHECK(sweet_md_block_in_range(end,sector));
        CHECK(!sweet_md_block_in_range(end+1,sector));
        CHECK(!sweet_md_block_in_range(UINT64_MAX,sector));
    }
    CHECK(!sweet_md_block_in_range(0,0));
    CHECK(!sweet_md_block_in_range(0,1024));
    printf("%u storage policy cases passed\n", checks);
    return 0;
}
