/* Local test transport with synthetic evidence only. */
#ifndef SWEET_HOST_TEST
#error Never link test providers to a production build
#endif
#include "gate.h"
#include "seal.h"
#include <stdio.h>
#include <stdlib.h>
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
static unsigned fault, reads, plans;
static struct sweet_seal_plan delivered;
int sweet_vendor_boot_plan(struct sweet_seal_plan *);
int sweet_vendor_read_protected(uint64_t, struct sweet_seal_proof *);

int sweet_vendor_boot_plan(struct sweet_seal_plan *p)
{
    ++plans;
    if (fault==1) return -1;
    if (fault==2) return 0; /* no data */
    delivered=plan;
    /* Both responses agree, but they no longer describe the same boot. */
    if (fault==10) ++delivered.map.boot_epoch;
    if (fault==11) delivered.rodata.end+=PAGE;
    if (fault==12) delivered.map.page_tables.end+=PAGE;
    if (fault==13) delivered.map.text.end-=PAGE;
    if (fault==14) delivered.map.reset_data.end+=PAGE;
    if (fault==15) delivered.map.pa_bits=36;
    if (fault==16) delivered.map.vectors.end-=4;
    *p=delivered;
    return 0;
}
int sweet_vendor_read_protected(uint64_t n,struct sweet_seal_proof *p)
{
    ++reads;
    if (fault==3) return -1;
    if (fault==4) return 0; /* empty success */
    p->plan=delivered;
    p->reset_entry=plan.map.vectors.start;
    p->serial=n;
    p->guards=n==1 ? SWEET_RESET_FIXED : SWEET_ALL_GUARDS;
    if (fault==5) p->plan.map.boot_epoch++;
    if (fault==6) p->guards^=SWEET_DMA_EXCLUDED;
    if (fault==7) p->serial++;
    if (fault==8) p->plan.rodata.end+=PAGE;
    if (fault==9) p->reset_entry+=4096;
    if (fault==17) (void)sweet_gate_lock(); /* re-entry must invalidate outer call */
    return 0;
}
static int phase(unsigned n, unsigned issue)
{
    const uint64_t vec=plan.map.vectors.start, root=plan.map.root.start;
    const uint64_t limit=plan.map.root.end, span=plan.map.bank.end-B;
    if (issue==18) return phase(n==1 ? 2 : 1,0);
    if (issue==19) return phase(n==3 ? 2 : 3,0);
    if (n==1) return sweet_gate_entry(issue==20 ? vec+4096 :
                                      issue==21 ? (uint32_t)vec : vec);
    if (n==2) return sweet_gate_lock();
    return sweet_gate_root(B+(issue==20 ? PAGE : 0),span-(issue==21 ? PAGE : 0),
                           root+(issue==22 ? PAGE : 0),limit+(issue==23 ? PAGE : 0));
}

/* One fresh process per case. There is no session reset hook. */
int main(int argc, char **argv)
{
    if (argc!=3) return 1;
    unsigned at=(unsigned)atoi(argv[1]), issue=(unsigned)atoi(argv[2]);
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"gate case %u/%u line %d\n",at,issue,__LINE__); return 1; } } while (0)
    for (unsigned n=1; n<at; ++n) CHECK(phase(n,0));
    CHECK(reads==at-1 && plans==at-1);
    fault=issue;
    CHECK(phase(at,issue)==(issue==0));
    if (issue>=10 && issue<=16) {
        CHECK(sweet_seal_plan_valid(&delivered));
        CHECK(!sweet_seal_same(&plan,&delivered));
        CHECK(reads==at-1);
    }
    if (issue==18 || issue==19) CHECK(plans==at-1 && reads==at-1);
    if (issue>=20) CHECK(reads==at-1);
    if (!issue) CHECK(at==3 && reads==3 && plans==3);
    unsigned old_reads=reads, old_plans=plans;
    fault=0;
    for (unsigned n=1; n<=3; ++n) CHECK(!phase(n,0));
    CHECK(reads==old_reads && plans==old_plans);
    return 0;
}
