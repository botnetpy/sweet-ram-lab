/* Synthetic host tests. No real addresses, boot data or randomness. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "prepare.h"
#include "../platform/adt/sweet_early.h"

int sweet_loader_tests(const unsigned char *, size_t, size_t, size_t, size_t);
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"metadata failure at %d\n",__LINE__); return 1; } } while (0)
#define PLAN_REJECT(change) do { struct sweet_loader_input bad=in; change; \
    CHECK(!sweet_loader_plan(&bad,n,&badplan)); CHECK(!badplan.top_pa); } while (0)
#define BANK UINT64_C(0x300000000)
#define SIZE UINT64_C(0x10000000)
#define PAGE UINT64_C(16384)

struct supply {
    unsigned calls;
    size_t returned;
    int constant;
};

static size_t supply_fixture(void *cookie, unsigned char *p, size_t n)
{
    struct supply *s = cookie;
    s->calls++;
    if (n != 256) return 0;
    for (size_t i=0; i<n; ++i) p[i]=s->constant ? 0x5a : (unsigned char)(i^0x63);
    return s->returned;
}

static int empty(const void *p, size_t n)
{
    const unsigned char *bytes=p;
    for (size_t i=0; i<n; ++i) if (bytes[i]) return 0;
    return 1;
}

int sweet_loader_tests(const unsigned char *t, size_t n, size_t dram, size_t ram, size_t model)
{
    unsigned checks=0;
    struct sweet_loader_pages *pages=aligned_alloc(PAGE,sizeof(*pages));
    CHECK(pages && n<16384-292 && ram+16<n && dram<n && model<n);
    unsigned char original[16384];
    memcpy(original,t,n);
    const uint64_t view=(uintptr_t)pages;
    const uint64_t virt=(view & ~UINT64_C(0x1ffffff))-(UINT64_C(1)<<25);
    const uint64_t tree=BANK+(view-virt);
    const uint64_t disk=tree-SWEET_LAB_DISK_BYTES;
    const uint64_t top=tree+2*PAGE;
    struct sweet_loader_input in={
        .phys=BANK,.virt=virt,.bytes=SIZE,.image_end_pa=disk-31,
        .usable_end_pa=top,.command="rd=md0"
    };
    struct sweet_boot_input plan,badplan;
    CHECK(sweet_loader_plan(&in,n,&plan));
    CHECK(plan.disk_pa==disk && plan.top_pa==top && plan.tree_bytes==n+292);
    CHECK(plan.tree_va==view && plan.args_pa==tree+PAGE);
    CHECK(!sweet_loader_plan(NULL,n,&badplan));
    CHECK(!sweet_loader_plan(&in,n,NULL));
    CHECK(!sweet_loader_plan(&in,16384-291,&badplan));
    CHECK(!sweet_loader_plan(&in,n+1,&badplan));
    PLAN_REJECT(bad.phys+=PAGE);
    PLAN_REJECT(bad.virt+=PAGE);
    PLAN_REJECT(bad.image_end_pa=BANK);
    PLAN_REJECT(bad.image_end_pa=disk+1);
    PLAN_REJECT(bad.usable_end_pa=top-1);
    PLAN_REJECT(bad.usable_end_pa=BANK+SIZE+1);
    PLAN_REJECT(bad.virt=UINT64_C(0xfffffffffe000000));
    PLAN_REJECT(bad.bytes=UINT64_MAX);
    PLAN_REJECT(bad.command[5]='1');
    PLAN_REJECT(bad.command[607]='x');
    struct supply s={0,256,0};
    struct sweet_loader_source provider={&s,supply_fixture,0};
    memset(pages,0xcc,sizeof(*pages));
    CHECK(!sweet_loader_prepare(&in,t,n,tree+PAGE,pages,&provider));
    CHECK(pages->tree[0]==0xcc && !provider.used && !s.calls);
    CHECK(!sweet_loader_prepare(&in,pages->tree,n,tree,pages,&provider));
    CHECK(pages->tree[0]==0xcc);
    CHECK(!sweet_loader_prepare(&in,t,n,tree,pages,NULL));
    CHECK(empty(pages,sizeof(*pages)));
    original[dram+3]^=2;
    CHECK(!sweet_loader_prepare(&in,original,n,tree,pages,&provider));
    original[dram+3]^=2;
    original[model]=0;
    CHECK(!sweet_loader_prepare(&in,original,n,tree,pages,&provider));
    original[model]=t[model];
    CHECK(!provider.used && !s.calls && empty(pages,sizeof(*pages)));
    const size_t counts[]={0,255,257,256};
    for (unsigned i=0; i<4; ++i) {
        struct supply f={0,counts[i],i==3};
        struct sweet_loader_source attempted={&f,supply_fixture,0};
        CHECK(!sweet_loader_prepare(&in,t,n,tree,pages,&attempted));
        CHECK(attempted.used && f.calls==1 && empty(pages,sizeof(*pages)));
        CHECK(!sweet_loader_prepare(&in,t,n,tree,pages,&attempted));
        CHECK(f.calls==1 && empty(pages,sizeof(*pages)));
    }
    CHECK(sweet_loader_prepare(&in,t,n,tree,pages,&provider));
    CHECK(s.calls==1 && provider.used && memcmp(t,original,n)==0);
    const boot_args *b=&pages->second.args;
    CHECK(b->deviceTreeP==pages->tree && b->deviceTreeLength==n+292);
    CHECK(lab_xnu_cmd(b->CommandLine,sizeof(b->CommandLine)));
    CHECK(sweet_early_tree_ok(b,(uintptr_t)b));
    CHECK(!sweet_adt_check(pages->tree,n+292));
    uint64_t descriptor[2];
    memcpy(descriptor,pages->tree+ram+292,sizeof(descriptor));
    CHECK(descriptor[0]==disk && descriptor[1]==SWEET_LAB_DISK_BYTES);
    CHECK(empty(pages->tree+n+292,16384-n-292));
    CHECK(empty(pages->second.raw+sizeof(*b),16384-sizeof(*b)));
    CHECK(!sweet_loader_prepare(&in,t,n,tree,pages,&provider));
    CHECK(s.calls==1 && sweet_early_tree_ok(b,(uintptr_t)b));
    sweet_loader_erase(pages);
    CHECK(empty(pages,sizeof(*pages)));
    free(pages);
    printf("%u loader metadata checks passed with synthetic inputs\n",checks);
    return 0;
}
