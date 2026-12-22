/* End-to-end synthetic tests against the pinned boot_args structure. */
#include <stdio.h>
#include <string.h>
#include "handoff.h"
#include "platform/adt/sweet_early.h"
#include "md_api.h"

#define P UINT64_C(0x20000000)
#define V UINT64_C(0x100000000)
#define SLIDE UINT64_C(0x400000000)
#define OFFSET UINT64_C(0x400000)
#define DISK (P + OFFSET)
#define TREE (DISK + SWEET_LAB_DISK_BYTES)
#define ARGS (TREE + SWEET_LAB_PAGE_BYTES)
#define TOP (ARGS + SWEET_LAB_PAGE_BYTES)

static int fault, adds;
static uint64_t forward(uint64_t p)
{
    uint64_t v = p - P + V + SLIDE;
    if (fault == 1 && p == DISK + 4096) v += 4096;
    if (fault == 2 && p == TREE - 1) v++;
    return v;
}

static uint64_t reverse(uint64_t v)
{
    uint64_t p = v - V + P - (v >= V + SLIDE ? SLIDE : 0);
    if (fault == 3 && p == DISK + 8192) p++;
    if (fault == 4 && p == DISK - 1) p--;
    return p;
}

dev_t mdevlookup(int unit) { return unit == 0 && adds ? 20 : -1; }
dev_t sweet_md0_add(int unit, uint64_t addr, unsigned int n, int phys)
{
    ++adds;
    return unit == -1 && addr == (forward(DISK) >> 12) && n == 4096 && !phys ? 20 : -1;
}

int mdevgetrange(int unit, uint64_t *start, uint64_t *size)
{
    *start = forward(DISK);
    *size = SWEET_LAB_DISK_BYTES;
    return unit != 0;
}

int main(void)
{
    const uint64_t pair[2] = {DISK, SWEET_LAB_DISK_BYTES};
    uint8_t raw[17];
    memcpy(raw+1, pair, 16);
    const boot_args good = {
        .Revision=2, .Version=2, .physBase=P, .virtBase=V,
        .memSize=0x8000000, .memSizeActual=0x8000000, .topOfKernelData=TOP,
        .deviceTreeP=(void *)(TREE-P+V), .deviceTreeLength=1024, .CommandLine="rd=md0"
    };
    const struct sweet_mapping valid = {V+OFFSET, ARGS-P+V, forward(TREE), forward, reverse};
    unsigned early = 0;
#define EARLY(ok, change) do { \
    boot_args b = good; uint64_t va = valid.original_args_va; change; \
    if (sweet_early_layout_ok(&b, va) != (ok)) { \
        fprintf(stderr, "failed early layout check at %d\n", __LINE__); return 1; \
    } ++early; } while (0)
    EARLY(1, (void)0);
    EARLY(1, b.deviceTreeLength=16384);
    EARLY(0, b.deviceTreeLength=16388);
    EARLY(0, b.deviceTreeLength=3);
    EARLY(0, b.deviceTreeLength=1025);
    EARLY(0, b.deviceTreeP=NULL);
    EARLY(0, b.deviceTreeP=(void *)va);
    EARLY(0, va+=16384);
    EARLY(0, b.topOfKernelData=P-16384);
    EARLY(0, b.topOfKernelData=TOP-1);
    EARLY(0, b.topOfKernelData=P+b.memSize+16384);
    EARLY(0, b.memSizeActual+=16384);
    EARLY(0, b.virtBase=UINT64_C(0xfffffffffe000000));
    EARLY(0, b.physBase=UINT64_C(0xfffffffffe000000));
    EARLY(0, b.memSize=b.memSizeActual=0x1008000);
    EARLY(0, b.bootFlags=1);
    printf("%u early layout cases passed before tree access\n", early);
#undef EARLY
    unsigned count = 0;
#define CASE(ok, change) do { \
    boot_args b = good; struct sweet_mapping m = valid; \
    dev_t id = 7; size_t len = 16; fault = 0; adds = 0; change; \
    if (sweet_register_root(&b, &m, raw+1, len, &id) != (ok) || \
        id != ((ok) ? 20 : -1) || adds != (ok)) { \
        fprintf(stderr, "failed handoff at %d\n", __LINE__); return 1; \
    } ++count; } while (0)
    CASE(1, (void)0);
    CASE(0, b.Revision=1);
    CASE(0, b.Version=1);
    CASE(0, b.machineType=1);
    CASE(0, b.bootFlags=1);
    CASE(0, b.memSizeActual++);
    CASE(0, b.CommandLine[sizeof(b.CommandLine)-1]='x');
    CASE(0, b.CommandLine[5]='1');
    CASE(0, b.topOfKernelData++);
    CASE(0, b.virtBase=UINT64_MAX);
    CASE(0, b.physBase=UINT64_MAX);
    CASE(0, b.deviceTreeP=NULL);
    CASE(0, m.live_tree_va++);
    CASE(0, m.kernel_end_va+=16384);
    CASE(0, m.original_args_va-=16384);
    CASE(0, m.to_virtual=NULL);
    CASE(0, m.to_physical=NULL);
    CASE(0, len=15);
    CASE(0, fault=1);
    CASE(0, fault=2);
    CASE(0, fault=3);
    CASE(0, fault=4);
    CASE(0, raw[1]^=1);
    printf("%u handoff cases passed with synthetic memory and memory-device calls\n", count);
    return 0;
}
