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
    printf("%u storage policy cases passed\n", checks);
    return 0;
}
