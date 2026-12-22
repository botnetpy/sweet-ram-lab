/* Host-only callback for board/platform/adt/test_adt.c. The loader and
 * registration path are real. No firmware, mounts, disk access or secrets. */
#if !defined(SWEET_TEST_LOADER) || !defined(SWEET_XNU_8796) || \
    !defined(ARM64_BOARD_CONFIG_SWEET) || defined(KERNEL) || !defined(__x86_64__)
#error Restricted to the Intel XNU 8796 synthetic loader test
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board/loader/prepare.h"
#include "board/platform/adt/sweet_early.h"
#include "board/handoff.h"
#include "md_api.h"

_Static_assert(sizeof(boot_args)==736 && offsetof(boot_args,CommandLine)==108,
               "XNU 8796 ARM64 boot_args layout");
_Static_assert(BOOT_LINE_LENGTH==608 && offsetof(boot_args,bootFlags)==720 &&
               offsetof(boot_args,memSizeActual)==728,"XNU 8796 tail");

#define BANK UINT64_C(0x300000000)
#define BANK_SIZE UINT64_C(0x10000000)
#define SLIDE UINT64_C(0x400000000)
#define PAGE_BYTES UINT64_C(16384)
#define EXTRA 292u
#define CHECK(c) do { ++checks; if (!(c)) { \
    fprintf(stderr,"XNU 8796 RAM round trip failed at line %d\n",__LINE__); \
    exit(EXIT_FAILURE); } } while (0)

enum issue { CLEAN, FORWARD_HOLE, REVERSE_HOLE, WRONG_LAST, OCCUPIED, ADD_FAILED,
             ID_CHANGED, RANGE_FAILED, BASE_CHANGED, SIZE_CHANGED };
static struct {
    uint64_t base, slide, disk;
    enum issue fault;
    unsigned lookups, adds, ranges;
} sim;
static unsigned checks, trials;

static uint64_t translate(uint64_t pa)
{
    const uint64_t va=sim.base+(pa-BANK)+sim.slide;
    if (sim.fault==FORWARD_HOLE && pa==sim.disk+4096) return va+4096;
    if (sim.fault==WRONG_LAST && pa==sim.disk+SWEET_LAB_DISK_BYTES-1) return va-1;
    return va;
}

static uint64_t physical(uint64_t va)
{
    /* Kernel end uses the original mapping. The live tree and md0 can
     * appear at different virtual addresses after kernel startup. */
    const uint64_t extra=va>=sim.base+sim.slide ? sim.slide : 0;
    const uint64_t pa=BANK+(va-sim.base-extra);
    return sim.fault==REVERSE_HOLE && pa==sim.disk+8192 ? pa+4096 : pa;
}

dev_t mdevlookup(int unit)
{
    CHECK(unit==0 && sim.lookups++==sim.adds);
    if (sim.fault==OCCUPIED) return 21;
    if (!sim.adds) return (dev_t)-1;
    return sim.fault==ID_CHANGED ? 22 : 20;
}

dev_t sweet_md0_add(int unit, uint64_t addr, unsigned int count, int phys)
{
    CHECK(!sim.adds && sim.lookups==1 && unit==-1 && !phys);
    /* XNU memdev uses 4 KiB virtual units even for this 16 KiB profile. */
    CHECK(addr==((sim.base+(sim.disk-BANK)+sim.slide)>>12) && count==4096);
    ++sim.adds;
    return sim.fault==ADD_FAILED ? (dev_t)-1 : 20;
}

int mdevgetrange(int unit, uint64_t *start, uint64_t *size)
{
    CHECK(unit==0 && sim.lookups==2 && sim.adds==1 && !sim.ranges && start && size);
    ++sim.ranges;
    *start=translate(sim.disk)+(sim.fault==BASE_CHANGED ? 4096 : 0);
    *size=SWEET_LAB_DISK_BYTES-(sim.fault==SIZE_CHANGED ? 4096 : 0);
    return sim.fault==RANGE_FAILED;
}

static void consume(const boot_args *args, const struct sweet_mapping *map,
                    const void *descriptor, size_t n, enum issue fault,
                    int ok, unsigned lookups, unsigned adds, unsigned ranges)
{
    ++trials;
    sim.fault=fault;
    sim.lookups=sim.adds=sim.ranges=0;
    dev_t out=99;
    CHECK(sweet_register_root(args,map,descriptor,n,&out)==ok);
    CHECK(out==(ok ? 20 : (dev_t)-1));
    CHECK(sim.lookups==lookups && sim.adds==adds && sim.ranges==ranges);
}

struct fixture { unsigned calls; size_t count; };
static size_t sample(void *context, unsigned char *p, size_t n)
{
    struct fixture *f=context;
    CHECK(n==256 && !f->calls);
    ++f->calls;
    for (size_t j=0; j<n; ++j) p[j]=(unsigned char)(j^0x6d);
    return f->count;
}

static int cleared(const void *p, size_t n)
{
    const unsigned char *data=p;
    for (size_t i=0; i<n; ++i) if (data[i]) return 0;
    return 1;
}

int sweet_loader_tests(const unsigned char *,size_t,size_t,size_t,size_t);
int sweet_loader_tests(const unsigned char *template, size_t n, size_t dram,
                       size_t ram, size_t model)
{
    CHECK(n<=PAGE_BYTES-EXTRA && n>=16 && ram<=n-16 && dram<n && model<n);
    CHECK(sweet_adt_check(template,n));
    struct sweet_loader_pages *pages=aligned_alloc(PAGE_BYTES,sizeof(*pages));
    CHECK(pages && (uintptr_t)pages>=(UINT64_C(1)<<26));
    const uint64_t view=(uintptr_t)pages;
    sim.base=(view & ~UINT64_C(0x1ffffff))-(UINT64_C(1)<<25);
    const uint64_t tree=BANK+(view-sim.base);
    sim.disk=tree-SWEET_LAB_DISK_BYTES;
    struct sweet_loader_input input={
        .phys=BANK,.virt=sim.base,.bytes=BANK_SIZE,.image_end_pa=sim.disk-31,
        .usable_end_pa=tree+2*PAGE_BYTES,.command="rd=md0"
    };
    struct fixture seed={0,256};
    struct sweet_loader_source source={&seed,sample,0};
    unsigned char copy[16384];
    memcpy(copy,template,n);
    copy[dram+3]^=1;
    CHECK(!sweet_loader_prepare(&input,copy,n,tree,pages,&source));
    CHECK(!source.used && !seed.calls && cleared(pages,sizeof(*pages)));
    input.command[607]='x';
    CHECK(!sweet_loader_prepare(&input,template,n,tree,pages,&source));
    CHECK(!source.used && !seed.calls);
    input.command[607]=0;
    struct fixture short_seed={0,255};
    struct sweet_loader_source short_source={&short_seed,sample,0};
    CHECK(!sweet_loader_prepare(&input,template,n,tree,pages,&short_source));
    CHECK(short_source.used && short_seed.calls==1 && cleared(pages,sizeof(*pages)));

    CHECK(sweet_loader_prepare(&input,template,n,tree,pages,&source));
    CHECK(source.used && seed.calls==1);
    const boot_args *args=&pages->second.args;
    CHECK(args->deviceTreeP==pages->tree && args->deviceTreeLength==n+EXTRA);
    CHECK(args->topOfKernelData==input.usable_end_pa && sweet_early_tree_ok(args,(uintptr_t)args));
    CHECK(!sweet_loader_prepare(&input,template,n,tree,pages,&source));
    CHECK(seed.calls==1 && sweet_early_tree_ok(args,(uintptr_t)args));
    const unsigned char *descriptor=pages->tree+ram+EXTRA;
    uint64_t pair[2];
    memcpy(pair,descriptor,sizeof(pair));
    CHECK(pair[0]==sim.disk && pair[1]==SWEET_LAB_DISK_BYTES);
    pages->tree[ram+EXTRA]^=1;
    CHECK(!sweet_early_tree_ok(args,(uintptr_t)args));
    pages->tree[ram+EXTRA]^=1;
    CHECK(sweet_early_tree_ok(args,(uintptr_t)args));

    struct sweet_mapping map={
        .kernel_end_va=sim.base+(input.image_end_pa-BANK),
        .original_args_va=(uintptr_t)args,.live_tree_va=view,
        .to_virtual=translate,.to_physical=physical
    };
    consume(args,&map,descriptor,16,CLEAN,1,2,1,1);
    sim.slide=SLIDE;
    map.live_tree_va=view+SLIDE;
    unsigned char raw[17];
    memcpy(raw+1,descriptor,16);
    consume(args,&map,raw+1,16,CLEAN,1,2,1,1);
    raw[1]^=1;
    consume(args,&map,raw+1,16,CLEAN,0,0,0,0);
    consume(args,&map,descriptor,15,CLEAN,0,0,0,0);
    consume(args,&map,template+ram,16,CLEAN,0,0,0,0);
#define REJECT(change) do { boot_args b=*args; struct sweet_mapping m=map; change; \
        consume(&b,&m,descriptor,16,CLEAN,0,0,0,0); } while (0)
    REJECT(b.CommandLine[5]='1');
    REJECT(b.CommandLine[607]='x');
    REJECT(b.bootFlags=1);
    REJECT(b.memSizeActual--);
    REJECT(b.topOfKernelData-=PAGE_BYTES);
    REJECT(m.original_args_va+=PAGE_BYTES);
    REJECT(m.live_tree_va-=SLIDE);
    REJECT(m.kernel_end_va+=PAGE_BYTES);
#undef REJECT
    consume(args,&map,descriptor,16,FORWARD_HOLE,0,0,0,0);
    consume(args,&map,descriptor,16,REVERSE_HOLE,0,0,0,0);
    consume(args,&map,descriptor,16,WRONG_LAST,0,0,0,0);
    consume(args,&map,descriptor,16,OCCUPIED,0,1,0,0);
    consume(args,&map,descriptor,16,ADD_FAILED,0,1,1,0);
    consume(args,&map,descriptor,16,ID_CHANGED,0,2,1,0);
    consume(args,&map,descriptor,16,RANGE_FAILED,0,2,1,1);
    consume(args,&map,descriptor,16,BASE_CHANGED,0,2,1,1);
    consume(args,&map,descriptor,16,SIZE_CHANGED,0,2,1,1);
    CHECK(trials==22);
    sweet_loader_erase(pages);
    CHECK(cleared(pages,sizeof(*pages)));
    free(pages);
    printf("SWEET 8796 loader to RAM registration passed %u cases and %u synthetic assertions\n",
           trials,checks);
    return 0;
}
