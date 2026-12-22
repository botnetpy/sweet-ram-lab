/* Local test transport with synthetic evidence only. */
#ifndef SWEET_HOST_TEST
#error Never link test providers to a production build
#endif
#include "gate.h"
#include "seal.h"
#include <stdio.h>
#define PAGE UINT64_C(0x4000)
#define B UINT64_C(0x200000000)
static const struct sweet_seal_plan plan = {
    .map = {
        .bank={B,B+0x8000000}, .text={B,B+0x200000},
        .vectors={B+0x1000,B+0x1800}, .reset_data={B+0x400000,B+0x404000},
        .page_tables={B+0x500000,B+0x580000}, .root={B+0x800000,B+0x1800000},
        .boot_epoch=UINT64_C(0x100000011), .pa_bits=40
    },
    .rodata={B+0x200000,B+0x300000}
};
static unsigned fault, reads;
int sweet_vendor_boot_plan(struct sweet_seal_plan *);
int sweet_vendor_read_protected(uint64_t, struct sweet_seal_proof *);

int sweet_vendor_boot_plan(struct sweet_seal_plan *p)
{
    if (fault==1) return -1;
    if (fault==2) return 0; /* no data */
    *p=plan;
    return 0;
}
int sweet_vendor_read_protected(uint64_t n,struct sweet_seal_proof *p)
{
    ++reads;
    if (fault==3) return -1;
    if (fault==4) return 0; /* empty success */
    p->plan=plan;
    p->reset_entry=plan.map.vectors.start;
    p->serial=n;
    p->guards=n==1 ? SWEET_RESET_FIXED : SWEET_ALL_GUARDS;
    if (fault==5) p->plan.map.boot_epoch++;
    if (fault==6) p->guards^=SWEET_DMA_EXCLUDED;
    if (fault==7) p->serial++;
    if (fault==8) p->plan.rodata.end+=PAGE;
    if (fault==9) p->reset_entry+=4096;
    return 0;
}
int main(void)
{
    unsigned count=0;
    const uint64_t vec=plan.map.vectors.start, root=plan.map.root.start;
    const uint64_t limit=plan.map.root.end, span=plan.map.bank.end-B;
#define CHECK(x) do { ++count; if (!(x)) { fprintf(stderr,"gate at %d\n",__LINE__); return 1; } } while (0)
    CHECK(!sweet_gate_entry(vec+4096));
    CHECK(!sweet_gate_entry((uint32_t)vec));
    CHECK(!sweet_gate_root(B+PAGE,span,root,limit));
    CHECK(!sweet_gate_root(B,span-PAGE,root,limit));
    CHECK(!sweet_gate_root(B,span,root+PAGE,limit));
    CHECK(!sweet_gate_root(B,span,root,limit+PAGE));
    CHECK(reads==0);
    for (fault=0; fault<=9; ++fault) {
        CHECK(sweet_gate_entry(vec)==(fault==0));
        CHECK(sweet_gate_lock()==(fault==0));
        CHECK(sweet_gate_root(B,span,root,limit)==(fault==0));
    }
    printf("%u kernel readback checks passed with synthetic hardware observations\n",count);
    return 0;
}
