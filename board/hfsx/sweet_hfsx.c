/* Fixed-profile, read-only preflight. No filesystem registration, external
 * addresses, allocation, code execution, signature validation or media I/O.
 * All disk offsets below follow the original SweetTest single-leaf writer.
 * This accepts only that layout, never a general HFS or Mach-O image. */
#include "sweet_hfsx.h"
#include <stdint.h>

enum { BLOCK = 4096, BLOCKS = 4096, BYTES = BLOCK * BLOCKS, DATA = 10,
       PAGE = 16384, ENTRY = 1024 };
typedef const unsigned char *view;

static uint16_t be16(view p)
{
    return (uint16_t)((unsigned)p[0] << 8 | p[1]);
}

static uint32_t be32(view p)
{
    return (uint32_t)be16(p) << 16 | be16(p+2);
}

static uint64_t be64(view p)
{
    return (uint64_t)be32(p) << 32 | be32(p+4);
}

static uint32_t le32(view p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t le64(view p)
{
    return le32(p) | (uint64_t)le32(p+4) << 32;
}

static int clear(view p, size_t n)
{
    for (size_t i=0; i<n; i++) if (p[i]) return 0;
    return 1;
}

static int same(view a, view b, size_t n)
{
    for (size_t i=0; i<n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

/* One fixed non-overlapping contiguous extent per fork. All addresses are
 * derived from compile-time constants, never disk-supplied block numbers. */
static int extent(view p, unsigned block, unsigned size, unsigned clump)
{
    unsigned count = (size + BLOCK - 1) / BLOCK;
    return be64(p) == size && be32(p+8) == clump && be32(p+12) == count &&
        be32(p+16) == block && be32(p+20) == count && clear(p+24,56);
}

static int node(view p, unsigned kind, unsigned height, unsigned count)
{
    return clear(p,8) && p[8] == kind && p[9] == height &&
        be16(p+10) == count && !be16(p+12);
}

static int tree(view p, unsigned catalog)
{
    view h=p+14;
    return node(p,1,0,3) && be16(p+4094)==14 && be16(p+4092)==120 &&
        be16(p+4090)==248 && be16(p+4088)==4088 &&
        be16(h)==catalog && be32(h+2)==catalog && be32(h+6)==8*catalog &&
        be32(h+10)==catalog && be32(h+14)==catalog && be16(h+18)==BLOCK &&
        be16(h+20)==(catalog ? 516 : 10) && be32(h+22)==4 &&
        be32(h+26)==3-catalog && !be16(h+30) && be32(h+32)==4*BLOCK &&
        !h[36] && h[37]==(catalog ? 0xbc : 0) && be32(h+38)==(catalog ? 6 : 2) &&
        clear(h+42,64+128) && p[248]==(catalog ? 0xc0 : 0x80) &&
        clear(p+249,4088-249) && clear(p+(1+catalog)*BLOCK,(3-catalog)*BLOCK);
}

struct item {
    const char *name;
    unsigned length, parent, id, children, folders, file;
};

static int name_is(view p, const struct item *item)
{
    if (be16(p)!=item->length) return 0;
    for (unsigned i=0; i<item->length; i++)
        if (be16(p+2+2*i)!=(unsigned char)item->name[i]) return 0;
    return 1;
}

/* The offset table is read backwards. For every key and thread, require
 * the precise size, order, parent, CNID and backreference of this volume. */
static unsigned catalog_size(view leaf, uint32_t stamp)
{
    static const struct item items[] = {
        {"SweetTest",9,1,2,2,2,0}, {"dev",3,2,16,0,0,0},
        {"sbin",4,2,17,1,0,0}, {"launchd",7,17,18,0,0,1}
    };
    static const unsigned order[] = {0,0,1,2,1,2,3,3};
    static const unsigned thread[] = {0,1,0,0,1,1,0,1};
    unsigned pos=14, size=0;
    if (!node(leaf,255,1,8) || be16(leaf+4094)!=pos) return 0;
    for (unsigned i=0; i<8; i++) {
        const struct item *item=&items[order[i]];
        unsigned key=thread[i] ? 6 : 6+2*item->length;
        unsigned data=thread[i] ? 10+2*item->length : (item->file ? 248 : 88);
        unsigned end=be16(leaf+4092-2*i);
        if (end!=pos+2+key+data || end>BLOCK-18) return 0;
        view rec=leaf+pos, body=rec+2+key;
        pos=end;
        if (be16(rec)!=key) return 0;
        if (thread[i]) {
            if (be32(rec+2)!=item->id || be16(rec+6) ||
                be16(body)!=3+item->file || be16(body+2) ||
                be32(body+4)!=item->parent || !name_is(body+8,item)) return 0;
            continue;
        }
        if (be32(rec+2)!=item->parent || !name_is(rec+6,item) ||
            be16(body)!=1+item->file || be16(body+2)!=(item->file ? 2 : 16) ||
            be32(body+4)!=item->children || be32(body+8)!=item->id ||
            !clear(body+28,14) || be16(body+42)!=(item->file ? 0100755 : 040755) ||
            !clear(body+44,40) || be32(body+84)!=item->folders) return 0;
        for (unsigned off=12; off<28; off+=4)
            if (be32(body+off)!=stamp) return 0;
        if (item->file) {
            uint64_t n=be64(body+88);
            if (n<=PAGE || n>2*PAGE || !extent(body+88,DATA,(unsigned)n,0) ||
                !clear(body+168,80)) return 0;
            size=(unsigned)n;
        }
    }
    return clear(leaf+pos,BLOCK-18-pos) ? size : 0;
}

static int segment(view p, const char *name, size_t len, uint64_t address,
                   uint64_t size, unsigned offset, unsigned file, unsigned prot,
                   unsigned sections)
{
    return le32(p)==25 && le32(p+4)==72+80*sections &&
        same(p+8,(view)name,len) && clear(p+8+len,16-len) &&
        le64(p+24)==address && le64(p+32)==size && le64(p+40)==offset &&
        le64(p+48)==file && le32(p+56)==prot && le32(p+60)==prot &&
        le32(p+64)==sections && !le32(p+68);
}

/* Recognize the local diagnostic's ARM64 Mach-O command layout. A CMS
 * wrapper is merely a structural prerequisite. No content is authorized
 * by this check, and parsing never transfers control into the image. */
static enum sweet_hfsx_state process(view p, unsigned n)
{
    const uint64_t base=UINT64_C(1)<<32;
    unsigned sig=n-PAGE;
    view sec=p+176, initial=p+328, cmd=p+616, blob=p+PAGE;
#if defined(SWEET_XNU_8796)
    if (le32(p+8)!=0) return SWEET_HFSX_INVALID; /* plain ARM64 only */
#endif
    if (le32(p)!=0xfeedfacf || le32(p+4)!=0x0100000c ||
        (le32(p+8)!=0 && le32(p+8)!=2) || le32(p+12)!=2 ||
        le32(p+16)!=5 || le32(p+20)!=600 || le32(p+24)!=1 || le32(p+28) ||
        !segment(p+32,"__PAGEZERO",10,0,base,0,0,0,0) ||
        !segment(p+104,"__TEXT",6,base,PAGE,0,PAGE,5,1) ||
        !segment(p+256,"__LINKEDIT",10,base+PAGE,PAGE,PAGE,sig,1,0) ||
        !same(sec,(view)"__text",6) || !clear(sec+6,10) ||
        !same(sec+16,(view)"__TEXT",6) || !clear(sec+22,10) ||
        le64(sec+32)!=base+ENTRY || le32(sec+48)!=ENTRY ||
        le32(sec+52)!=2 || !clear(sec+56,8) || le32(sec+64)!=0x80000400 ||
        !clear(sec+68,12)) return SWEET_HFSX_INVALID;
    uint64_t code=le64(sec+40);
    if (code<4 || code>PAGE-ENTRY || (code&3u) || clear(p+ENTRY,(size_t)code) ||
        !clear(p+632,ENTRY-632) || !clear(p+ENTRY+code,PAGE-ENTRY-code) ||
        le32(initial)!=5 || le32(initial+4)!=288 || le32(initial+8)!=6 ||
        le32(initial+12)!=68 || !clear(initial+16,256) ||
        le64(initial+272)!=base+ENTRY || !clear(initial+280,8) ||
        le32(cmd)!=29 || le32(cmd+4)!=16 || le32(cmd+8)!=PAGE ||
        le32(cmd+12)!=sig || sig<260 || be32(blob)!=0xfade0cc0 ||
        be32(blob+4)!=sig || be32(blob+12)) return SWEET_HFSX_INVALID;
    unsigned count=be32(blob+8), first=be32(blob+16);
    if ((count!=1 && count!=2) || first!=12+8*count) return SWEET_HFSX_INVALID;
    view cd=blob+first;
    unsigned length=be32(cd+4);
    if (be32(cd)!=0xfade0c02 || length<218 || length>sig-first ||
        be32(cd+8)!=0x20400 || be32(cd+16)!=length-128 ||
        be32(cd+20)!=88 || be32(cd+24) || be32(cd+28)!=4 ||
        be32(cd+32)!=PAGE || be32(cd+36)!=0x2002000c ||
        !cd[88] || cd[length-129]) return SWEET_HFSX_INVALID;
    if (count==1 && first+length==sig && (be32(cd+12)&2))
        return SWEET_HFSX_DIAGNOSTIC;
    if (count!=2 || (be32(cd+12)&2) || be32(blob+20)!=0x10000 ||
        be32(blob+24)!=first+length || sig-first-length<=8)
        return SWEET_HFSX_INVALID;
    view cms=cd+length;
    return be32(cms)==0xfade0b01 && be32(cms+4)==sig-first-length ?
        SWEET_HFSX_CANDIDATE : SWEET_HFSX_INVALID;
}

enum sweet_hfsx_state sweet_hfsx_preflight(const void *image, size_t bytes)
{
    if (!image || bytes!=BYTES || (uintptr_t)image>UINTPTR_MAX-BYTES)
        return SWEET_HFSX_INVALID;
    view v=image, h=v+1024, bits=v+BLOCK;
    if (!same(h,v+BYTES-1024,512) || be32(h)!=0x48580005 || be32(h+4)!=256 ||
        be32(h+8)!=0x53775431 || be32(h+12) || be32(h+16)!=be32(h+20) ||
        !clear(h+24,8) || be32(h+32)!=1 || be32(h+36)!=2 ||
        be32(h+40)!=BLOCK || be32(h+44)!=BLOCKS ||
        be32(h+56)!=BLOCK || be32(h+60)!=BLOCK || be32(h+64)!=19 ||
        be32(h+68)!=1 || be64(h+72)!=1 || !clear(h+80,32) ||
        !extent(h+112,1,BLOCK,BLOCK) || !extent(h+192,2,4*BLOCK,4*BLOCK) ||
        !extent(h+272,6,4*BLOCK,4*BLOCK) || !clear(h+352,160) ||
        !clear(v,1024) || !clear(v+1536,BLOCK-1536) ||
        !clear(v+BYTES-BLOCK,BLOCK-1024) || !clear(v+BYTES-512,512) ||
        !tree(v+2*BLOCK,0) || !tree(v+6*BLOCK,1)) return SWEET_HFSX_INVALID;

    unsigned n=catalog_size(v+7*BLOCK,be32(h+16));
    if (!n) return SWEET_HFSX_INVALID;
    unsigned next=DATA+(n+BLOCK-1)/BLOCK;
    if (be32(h+48)!=BLOCKS-next-1 || be32(h+52)!=next ||
        !clear(bits+BLOCKS/8,BLOCK-BLOCKS/8)) return SWEET_HFSX_INVALID;
    for (unsigned i=0; i<BLOCKS; i++) {
        int owned=(bits[i/8] & (128u>>(i%8)))!=0;
        if (owned!=(i<next || i==BLOCKS-1)) return SWEET_HFSX_INVALID;
    }
    if (!clear(v+DATA*BLOCK+n,(BLOCKS-1-DATA)*BLOCK-n))
        return SWEET_HFSX_INVALID;
    return process(v+DATA*BLOCK,n);
}
