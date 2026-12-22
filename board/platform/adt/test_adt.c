/* Synthetic metadata. All writes go to the fixture byte array. */
#include "sweet_adt.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <mach/vm_types.h>
#include "sweet_early.h"
#ifdef SWEET_TEST_LOADER
int sweet_loader_tests(const unsigned char *, size_t, size_t, size_t, size_t);
#endif

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "tree check failed at %d\n", __LINE__); return 1; } } while (0)
#define BANK UINT64_C(0x300000000)
#define BUS UINT64_C(0x02000000)

static unsigned char storage[16384 + 8];
static unsigned char *const bytes = storage + 1; /* deliberately unaligned */
static size_t off;
static int overflow;

static void put(unsigned char value)
{
    if (off >= sizeof(storage) - 1) {
        overflow = 1;
        return;
    }
    bytes[off++] = value;
}

static void word(uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) put((unsigned char)(v >> (8u * i)));
}

static void wide(uint64_t v)
{
    word((uint32_t)v);
    word((uint32_t)(v >> 32));
}

static void tag(const char *key, uint32_t n)
{
    unsigned i = 0;
    while (i < 32 && key[i]) {
        put((unsigned char)key[i]);
        ++i;
    }
    for (; i < 32; ++i) put(0);
    word(n);
}

static void string_value(const char *key, const char *text, uint32_t len)
{
    tag(key,len);
    for (uint32_t i = 0; i < len; ++i) put((unsigned char)text[i]);
    while (off & 3u) put(0);
}
#define STR(k,v) string_value((k),(v),sizeof(v))

static void number(const char *key, uint32_t v)
{
    tag(key,4);
    word(v);
}

static void start(const char *name, uint32_t id, uint32_t count, uint32_t kids)
{
    word(count);
    word(kids);
    uint32_t len = 0;
    while (name[len]) ++len;
    string_value("name",name,len+1);
    number("AAPL,phandle",id);
}

static void cells(uint32_t a, uint32_t b)
{
    number("#address-cells",a);
    number("#size-cells",b);
}

static size_t model, dram, ram, ncpus, names[8], handles[8], states[8];
static size_t mpidr[8], ids[8], tbs[8], speeds[8], rates[8], io, ranges;
static size_t gic, regs, marker, timer, seed;

static void fixture(int with_seed)
{
    off = 0;
    start("device-tree",1,6,4);
    STR("compatible","xiaomi,sweet\0qcom,sm7150");
    model = off + 36;
    STR("model","TEST");
    cells(2,2);
    start("chosen",2,with_seed ? 5u : 4u,1);
    dram = off + 36;
    tag("dram-base",8);
    wide(BANK);
    tag("dram-size",8);
    wide(0x10000000);
    if (with_seed) {
        /* Host-only parser input. This fixture never enters a boot image. */
        tag("random-seed",256);
        seed = off;
        for (unsigned i = 0; i < 256; ++i) put((unsigned char)i);
    }
    start("memory-map",3,3,0);
    ram = off + 36;
    tag("RAMDisk",16);
    wide(BANK+0x400000);
    wide(0x1000000);
    start("defaults",4,2,0);
    ncpus = off + 4;
    start("cpus",5,4,8);
    cells(1,0);
    for (unsigned i = 0; i < 8; ++i) {
        char name[] = "cpu0";
        name[3] = (char)('0'+i);
        names[i] = off + 8 + 36;
        start(name,6+i,19,0);
        handles[i] = off - 4;
        STR("device_type","cpu");
        STR("compatible","qcom,kryo470\0ARM,v8");
        states[i] = off + 36;
        if (!i) STR("state","running");
        else STR("state","stopped");
        mpidr[i] = off + 36;
        number("reg",i * 256);
        ids[i] = off + 36;
        number("cpu-id",i);
        number("cluster-id",0);
        number("cluster-type",0);
        number("die-cluster-id",0);
        number("cluster-core-id",i);
        number("l2-cache-id",i);
        number("l3-cache-id",0);
        tbs[i] = off + 36;
        number("timebase-frequency",19200000);
        speeds[i] = off + 36;
        number("clock-frequency",i < 6 ? 1804800000u : 2304000000u);
        rates[i] = off + 36;
        number("bus-frequency",80000000);
        number("memory-frequency",1600000000);
        number("peripheral-frequency",19200000);
        number("fixed-frequency",19200000);
    }
    io = off;
    start("arm-io",14,7,1);
    STR("device_type","sweet-io");
    STR("compatible","sweet-io\0arm-io");
    ranges = off + 36;
    tag("ranges",24);
    wide(0);
    wide(BUS);
    wide((UINT64_C(1) << 32)-BUS);
    cells(2,2);
    gic = off;
    start("gic",15,6,0);
    STR("compatible","arm,gic-v3");
    regs = off + 36;
    tag("reg",32);
    wide(0x17a00000-BUS);
    wide(0x10000);
    wide(0x17a60000-BUS);
    wide(0x100000);
    marker = off;
    tag("interrupt-controller",0);
    timer = off + 36;
    number("virtual-timer-intid",19);
}

static int reject_mutation(size_t at, unsigned char mask)
{
    if (at >= off) return 0;
    bytes[at] ^= mask;
    int ok = sweet_adt_check(bytes,off) == 0;
    bytes[at] ^= mask;
    return ok;
}

static int reject_copy(size_t dst, size_t src, size_t n)
{
    unsigned char saved[32];
    if (dst > off || src > off || n > off-dst || n > off-src || n > sizeof(saved)) return 0;
    for (size_t i = 0; i < n; ++i) {
        saved[i] = bytes[dst+i];
        bytes[dst+i] = bytes[src+i];
    }
    int ok = sweet_adt_check(bytes,off) == 0;
    for (size_t i = 0; i < n; ++i) bytes[dst+i] = saved[i];
    return ok;
}

int main(void)
{
    fixture(0);
    CHECK(!overflow && off < 16384 && sweet_adt_check(bytes,off) == 1);
#ifdef SWEET_TEST_LOADER
    CHECK(sweet_loader_tests(bytes,off,dram,ram,model) == 0);
#endif
    const uint64_t top = BANK + 0x1408000;
    CHECK(sweet_adt_check_bank(bytes,off,BANK,0x10000000,top));
    CHECK(!sweet_adt_check_bank(bytes,off,(uint32_t)BANK,0x10000000,top));
    CHECK(!sweet_adt_check_bank(bytes,off,BANK,0x10004000,top));
    CHECK(!sweet_adt_check_bank(bytes,off,BANK,0x10000000,top-16384));
    CHECK(!sweet_adt_check_seeded_bank(bytes,off,BANK,0x10000000,top));
    fixture(1);
    CHECK(!overflow && off < 16384 && !sweet_adt_check(bytes,off));
    CHECK(!sweet_adt_check_bank(bytes,off,BANK,0x10000000,top));
    CHECK(sweet_adt_check_seeded_bank(bytes,off,BANK,0x10000000,top));
    CHECK(!sweet_adt_check_seeded_bank(bytes,off,BANK,0x10000000,top-16384));
    for (size_t i = 0; i < off; ++i)
        CHECK(!sweet_adt_check_seeded_bank(bytes,i,BANK,0x10000000,top));
    /* Exercise the exact early check with synthetic, adjacent pages. */
    struct test_pages {
        unsigned char tree[16384];
        boot_args b;
    };
    _Static_assert(offsetof(struct test_pages, b) == 16384, "adjacent test pages");
    _Static_assert(sizeof(struct test_pages) <= 32768, "two pages");
    /* Intel Mach-O caps section alignment at 4 KiB. Request the full
     * target page alignment from the host allocator for this fixture. */
    struct test_pages *pages = aligned_alloc(16384, 32768);
    CHECK(pages != NULL);
    const uint64_t page_va = (uintptr_t)pages->tree;
    const uint64_t args_va = (uintptr_t)&pages->b;
    const uint64_t base = (page_va & ~UINT64_C(0x1ffffff)) - (UINT64_C(1) << 25);
    const uint64_t disk = BANK + (page_va - base) - (UINT64_C(16) << 20);
    for (size_t i = 0; i < off; ++i) pages->tree[i] = bytes[i];
    for (unsigned i = 0; i < 8; ++i) pages->tree[ram+i] = (unsigned char)(disk >> (8u*i));
    pages->b = (boot_args){
        .Revision=2, .Version=2, .physBase=BANK, .virtBase=base, .CommandLine="rd=md0",
        .memSize=0x10000000, .memSizeActual=0x10000000,
        .topOfKernelData=BANK+(page_va-base)+32768,
        .deviceTreeP=pages->tree, .deviceTreeLength=(uint32_t)off
    };
    CHECK(sweet_early_tree_ok(&pages->b,args_va));
    CHECK(!sweet_early_tree_ok(&pages->b,args_va-16384));
    pages->b.CommandLine[5]='1';
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    pages->b.CommandLine[5]='0';
    pages->b.CommandLine[sizeof(pages->b.CommandLine)-1]='x';
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    pages->b.CommandLine[sizeof(pages->b.CommandLine)-1]=0;
    CHECK(sweet_early_tree_ok(&pages->b,args_va));
    puts("Early RAM selector and complete padding checked before PE.");
    for (unsigned i = 0; i < 256; ++i) CHECK(pages->tree[seed+i] == i);
    pages->tree[seed-36] ^= 1;
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    pages->tree[seed-36] ^= 1;
    pages->tree[seed-4] = 1; /* 257 bytes */
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    pages->tree[seed-3] = 0;
    pages->tree[seed-4] = 255;
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    pages->tree[seed-4] = 0;
    pages->tree[seed-3] = 1;
    for (unsigned i = 0; i < 256; ++i) pages->tree[seed+i] = 0;
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    for (unsigned i = 0; i < 256; ++i) pages->tree[seed+i] = 0xa5;
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    for (unsigned i = 0; i < 256; ++i) pages->tree[seed+i] = bytes[seed+i];
    CHECK(sweet_early_tree_ok(&pages->b,args_va));
    puts("Early ARM64 seed field checks passed. Synthetic metadata only.");
    pages->tree[ram+2] ^= 1;
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    pages->b.deviceTreeP = NULL;
    CHECK(!sweet_early_tree_ok(&pages->b,args_va));
    free(pages);
    puts("Early layout and tree integration checks passed");
    fixture(0);
    CHECK(!sweet_adt_check(NULL,off));
    CHECK(!sweet_adt_check(bytes,SIZE_MAX));
    CHECK(!sweet_adt_check(bytes,off+4));
    for (size_t i = 0; i < off; ++i) CHECK(!sweet_adt_check(bytes,i));
    CHECK(reject_mutation(3,0x80)); /* huge property count */
    CHECK(reject_mutation(7,0x80)); /* huge child count */
    CHECK(reject_mutation(8+31,1)); /* nonzero key suffix */
    CHECK(reject_mutation(8+35,0x80)); /* unexpected value flag */
    CHECK(reject_mutation(model+4,1)); /* no terminator */
    CHECK(reject_mutation(model+5,1)); /* nonzero value padding */
    CHECK(reject_mutation(dram,1));
    /* Self-consistency cannot turn the peripheral aperture into RAM. */
    for (unsigned i=0; i<8; ++i) {
        bytes[dram+i]=(unsigned char)(UINT64_C(0x16000000)>>(i*8));
        bytes[ram+i]=(unsigned char)(UINT64_C(0x16400000)>>(i*8));
    }
    CHECK(!sweet_adt_check(bytes,off));
    CHECK(!sweet_adt_check_bank(bytes,off,0x16000000,0x10000000,0x17408000));
    fixture(0);
    puts("SWEET coordinated RAM and peripheral overlap rejected");
    CHECK(reject_mutation(ram,1));
    CHECK(reject_mutation(ram+7,0x80));
    CHECK(reject_mutation(ram+8,1));
    CHECK(reject_mutation(ncpus,1));
    for (unsigned i = 0; i < 8; ++i) {
        unsigned alt = i ^ 1u;
        CHECK(reject_copy(names[i],names[alt],5));
        CHECK(reject_copy(handles[i],handles[alt],4));
        CHECK(reject_copy(states[i],states[i == 0 ? 1 : 0],8));
        CHECK(reject_copy(mpidr[i],mpidr[alt],4));
        CHECK(reject_copy(ids[i],ids[alt],4));
        CHECK(reject_copy(ids[i]-36,mpidr[i]-36,32)); /* duplicate reg */
        CHECK(reject_mutation(tbs[i],1));
        CHECK(reject_mutation(speeds[i],1));
        CHECK(reject_mutation(rates[i],1));
    }
    for (unsigned i = 0; i < 24; ++i) CHECK(reject_mutation(ranges+i,1));
    for (unsigned i = 0; i < 32; ++i) CHECK(reject_mutation(regs+i,1));
    CHECK(reject_mutation(marker+32,1));
    CHECK(reject_mutation(timer,1));
    CHECK(reject_mutation(gic+4,1));
    CHECK(sweet_adt_check(bytes,off) == 1);
    bytes[io+4] = 2;
    start("extra-device",16,2,0);
    CHECK(!overflow && !sweet_adt_check(bytes,off));
    return 0;
}
