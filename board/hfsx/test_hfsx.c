#if !defined(SWEET_HOST_TEST) || !defined(__x86_64__)
#error Intel host-only synthetic HFSX test harness
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sweet_hfsx.h"

enum { BLOCK=4096, SIZE=16<<20, LEAF=7*BLOCK, DATA=10*BLOCK, SIG=DATA+16384 };
static unsigned checks;
#define CHECK(test) do { ++checks; if (!(test)) { \
    fprintf(stderr,"HFSX test failed at line %d\n",__LINE__); abort(); \
} } while (0)

static unsigned offset(const unsigned char *v, unsigned index)
{
    const unsigned char *p=v+LEAF+BLOCK-2*(1+index);
    return LEAF+256*p[0]+p[1];
}

static void reject_change(unsigned char *v, unsigned at)
{
    v[at] ^= 1;
    if (sweet_hfsx_preflight(v,SIZE)!=SWEET_HFSX_INVALID) {
        fprintf(stderr,"HFSX accepted invalid field at byte %u\n",at);
        abort();
    }
    ++checks;
    v[at] ^= 1;
}

static void test(unsigned char *v, enum sweet_hfsx_state expected)
{
    unsigned char *copy=malloc(SIZE);
    CHECK(copy && fread(v,1,SIZE,stdin)==SIZE);
    memcpy(copy,v,SIZE);
    CHECK(sweet_hfsx_preflight(v,SIZE)==expected);
    CHECK(sweet_hfsx_preflight(NULL,SIZE)==SWEET_HFSX_INVALID);
    CHECK(sweet_hfsx_preflight(v,0)==SWEET_HFSX_INVALID);
    CHECK(sweet_hfsx_preflight(v,SIZE-1)==SWEET_HFSX_INVALID);
    CHECK(sweet_hfsx_preflight(v,SIZE+1)==SWEET_HFSX_INVALID);

    const unsigned header[]={0,3,6,7,8,15,19,28,35,39,43,47,51,55,59,63,67,68,77,
        80,112,127,131,135,137,192,211,215,272,291,295,302,352,511};
    for (unsigned i=0; i<sizeof(header)/sizeof(header[0]); i++) {
        unsigned pos=header[i];
        reject_change(v,1024+pos);
        /* Ensure consistent changes to BOTH headers are also rejected. */
        v[SIZE-1024+pos] ^= 1;
        reject_change(v,1024+pos);
        v[SIZE-1024+pos] ^= 1;
    }
    const unsigned fixed[]={0,4095,BLOCK,BLOCK+1,BLOCK+511,BLOCK+512,
        2*BLOCK+15,2*BLOCK+248,4*BLOCK,6*BLOCK+8,6*BLOCK+19,6*BLOCK+23,
        6*BLOCK+51,6*BLOCK+248,6*BLOCK+4088,LEAF,LEAF+8,LEAF+11,
        8*BLOCK,DATA+16644+100,18*BLOCK,SIZE-4096,SIZE-1};
    for (unsigned i=0; i<sizeof(fixed)/sizeof(fixed[0]); i++) reject_change(v,fixed[i]);
    for (unsigned i=0; i<18; i++) reject_change(v,LEAF+4095-i);
    for (unsigned i=0; i<8; i++) {
        unsigned rec=offset(v,i);
        reject_change(v,rec+1);
        reject_change(v,rec+5);
        reject_change(v,rec+7);
        reject_change(v,rec+9);
        reject_change(v,offset(v,i+1)-1);
    }
    unsigned file=offset(v,6)+22;
    const unsigned fields[]={1,3,7,11,15,31,37,43,47,87,88,95,103,107,111,119,168};
    for (unsigned i=0; i<sizeof(fields)/sizeof(fields[0]); i++) reject_change(v,file+fields[i]);

    const unsigned macho[]={0,4,8,12,16,20,24,28,32,36,40,64,104,136,160,176,208,
        223,224,240,256,296,304,328,332,336,340,600,616,620,624,628,632};
    for (unsigned i=0; i<sizeof(macho)/sizeof(macho[0]); i++) reject_change(v,DATA+macho[i]);
#if defined(SWEET_XNU_8796)
    v[DATA+8]=2;
    CHECK(sweet_hfsx_preflight(v,SIZE)==SWEET_HFSX_INVALID);
    v[DATA+8]=0;
#endif
    for (unsigned i=0; i<20; i++) reject_change(v,SIG+i);
    const unsigned cd=SIG+(expected==SWEET_HFSX_DIAGNOSTIC ? 20 : 28);
    const unsigned codes[]={0,4,7,11,19,23,27,31,35,39};
    for (unsigned i=0; i<sizeof(codes)/sizeof(codes[0]); i++) reject_change(v,cd+codes[i]);
    if (expected==SWEET_HFSX_CANDIDATE) {
        reject_change(v,SIG+23);
        reject_change(v,SIG+27);
        reject_change(v,SIG+268);
        reject_change(v,SIG+275);
    }
    memset(v+DATA+1024,0,4);
    CHECK(sweet_hfsx_preflight(v,SIZE)==SWEET_HFSX_INVALID);
    memcpy(v+DATA+1024,copy+DATA+1024,4);
    /* Structural parsing cannot validate a signature or code bytes. */
    v[DATA+1024] ^= 1;
    CHECK(sweet_hfsx_preflight(v,SIZE)==expected);
    v[DATA+1024] ^= 1;
    CHECK(memcmp(copy,v,SIZE)==0);
    free(copy);
}

int main(void)
{
    unsigned char *storage=malloc(SIZE+1);
    CHECK(storage);
    test(storage+1,SWEET_HFSX_DIAGNOSTIC);
    test(storage+1,SWEET_HFSX_CANDIDATE);
    CHECK(getchar()==EOF && !ferror(stdin));
    free(storage);
    printf("SWEET HFSX preflight passed %u synthetic checks. No mount, execution or trust decision.\n",checks);
    return 0;
}
