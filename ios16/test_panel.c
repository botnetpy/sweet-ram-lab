#include "panel.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(q) do { if (!(q)) { fprintf(stderr,"Panel test failed at %d\n",__LINE__); exit(1); } } while (0)

static void trial(unsigned extra)
{
    size_t a=1125+extra,b=1080+extra,n=a*2436,m=b*2400;
    uint32_t *src=calloc(n,sizeof(*src)), *dst=calloc(m,sizeof(*dst));
    CHECK(src && dst);
    for (size_t i=0; i<n; ++i) src[i]=(uint32_t)(i+1);
    for (size_t i=0; i<m; ++i) dst[i]=UINT32_MAX;
    CHECK(!sweet16_frame(NULL,n,a,dst,m,b));
    CHECK(!sweet16_frame(src,n,a,NULL,m,b));
    CHECK(!sweet16_frame(src,n,a,src+1,m,b));
    CHECK(!sweet16_frame(src+1,n-1,a,src,m,b));
    CHECK(!sweet16_frame(src,n,a,dst,m-1,b));
    CHECK(!sweet16_frame(src,n-1,a,dst,m,b));
    CHECK(!sweet16_frame(src,n,1124,dst,m,b));
    CHECK(!sweet16_frame(src,n,a,dst,m,1079));
    CHECK(!sweet16_frame(src,SIZE_MAX,a,dst,m,b));
    CHECK(!sweet16_frame(src,n,a,dst,SIZE_MAX,SIZE_MAX));
    for (size_t i=0; i<m; ++i) CHECK(dst[i]==UINT32_MAX);
    CHECK(sweet16_frame(src,n,a,dst,m,b));
    for (unsigned y=0; y<2400; ++y) {
        for (unsigned x=0; x<1080; ++x) {
            struct sweet16_point pt={9000,9000};
            int hit=sweet16_contact(x,y,&pt);
            if (y<30 || y>=2369) {
                CHECK(!hit && pt.x==9000 && pt.y==9000 && !dst[y*b+x]);
                continue;
            }
            CHECK(hit && pt.x<1125 && pt.y<2436);
            CHECK(pt.x==(unsigned)((x+0.5)*1125.0/1080.0));
            CHECK(pt.y==(unsigned)((y-30+0.5)*2436.0/2339.0));
            CHECK(dst[y*b+x]==pt.y*a+pt.x+1);
        }
        for (size_t x=1080; x<b; x++) CHECK(dst[y*b+x]==UINT32_MAX);
    }
    for (size_t i=0; i<n; ++i) CHECK(src[i]==i+1);
    free(src);
    free(dst);
}

int main(void)
{
    struct sweet16_point pt;
    CHECK(!sweet16_contact(0,30,NULL));
    CHECK(!sweet16_contact(1080,30,&pt));
    CHECK(!sweet16_contact(0,UINT32_MAX,&pt));
    CHECK(sweet16_contact(0,30,&pt) && !pt.x && !pt.y);
    CHECK(sweet16_contact(1079,2368,&pt) && pt.x==1124 && pt.y==2435);
    trial(0);
    trial(19);
    puts("SWEET16 checked all 2592000 panel positions with two synthetic strides, no hardware I/O");
    return 0;
}
