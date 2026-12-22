#include "panel.h"
_Static_assert(SWEET16_ACTIVE==2339 && SWEET16_TOP==30, "portrait viewport");

static unsigned horizontal(unsigned x)
{
    return ((2*x+1)*SWEET16_SOURCE_WIDTH)/(2*SWEET16_WIDTH);
}

static unsigned vertical(unsigned local)
{
    return ((2*local+1)*SWEET16_SOURCE_HEIGHT)/(2*SWEET16_ACTIVE);
}

int sweet16_contact(unsigned x, unsigned y, struct sweet16_point *out)
{
    if (!out || x>=SWEET16_WIDTH || y<SWEET16_TOP ||
        y>=SWEET16_TOP+SWEET16_ACTIVE) return 0;
    *out = (struct sweet16_point){horizontal(x),vertical(y-SWEET16_TOP)};
    return 1;
}

static int extent(uintptr_t address, size_t capacity, size_t pitch,
                  unsigned cols, unsigned rows, uintptr_t *end)
{
    if (!address || address%sizeof(uint32_t) || pitch<cols ||
        pitch>SIZE_MAX/rows || capacity<pitch*rows ||
        capacity>(UINTPTR_MAX-address)/sizeof(uint32_t)) return 0;
    *end=address+capacity*sizeof(uint32_t);
    return 1;
}

int sweet16_frame(const uint32_t *source, size_t src_words, size_t src_pitch,
                  uint32_t *target, size_t dst_words, size_t dst_pitch)
{
    const uintptr_t s=(uintptr_t)source, d=(uintptr_t)target;
    uintptr_t source_end, target_end;
    if (!extent(s,src_words,src_pitch,SWEET16_SOURCE_WIDTH,SWEET16_SOURCE_HEIGHT,&source_end) ||
        !extent(d,dst_words,dst_pitch,SWEET16_WIDTH,SWEET16_HEIGHT,&target_end) ||
        (source_end>d && target_end>s)) return 0;
    for (unsigned y=0; y<SWEET16_HEIGHT; ++y) {
        uint32_t *row=target+y*dst_pitch;
        if (y<SWEET16_TOP || y>=SWEET16_TOP+SWEET16_ACTIVE) {
            for (unsigned x=0; x<SWEET16_WIDTH; ++x) row[x]=0;
        } else {
            const uint32_t *input=source+vertical(y-SWEET16_TOP)*src_pitch;
            for (unsigned x=0; x<SWEET16_WIDTH; ++x) row[x]=input[horizontal(x)];
        }
    }
    return 1;
}
