/* Bounded sequential parser for one SM7150 Apple-format tree profile. */
#include "sweet_adt.h"
#include <stdint.h>

#define PAGE_BYTES UINT64_C(16384)
#define IMAGE_BYTES UINT64_C(16777216)
#define TIMEBASE UINT32_C(19200000)
#define DISTRIBUTOR UINT64_C(0x17a00000)
#define REDISTRIBUTORS UINT64_C(0x17a60000)

struct cursor {
    const unsigned char *p;
    size_t left;
};

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t le64(const unsigned char *p)
{
    return le32(p) | ((uint64_t)le32(p + 4) << 32);
}

static const unsigned char *take(struct cursor *c, size_t n)
{
    if (n > c->left) return NULL;
    const unsigned char *p = c->p;
    c->p += n;
    c->left -= n;
    return p;
}

/* A fixed schema also closes duplicate-key and duplicate-node cases.
 * Check every byte of each key field, including the NUL and unused tail. */
static const unsigned char *property(struct cursor *c, const char *key,
                                     size_t *length)
{
    const unsigned char *h = take(c, 36);
    if (!h) return NULL;
    size_t i = 0;
    while (i < 32 && key[i]) {
        if (h[i] != (unsigned char)key[i]) return NULL;
        ++i;
    }
    if (i == 32) return NULL;
    for (; i < 32; ++i) if (h[i]) return NULL;
    size_t n = le32(h + 32);
    if (n > 256) return NULL;
    size_t aligned = (n + 3u) & ~(size_t)3;
    const unsigned char *value = take(c, aligned);
    if (!value) return NULL;
    for (i = n; i < aligned; ++i) if (value[i]) return NULL;
    *length = n;
    return value;
}

static const unsigned char *field(struct cursor *c, const char *key, size_t want)
{
    size_t n;
    const unsigned char *p = property(c, key, &n);
    return p && n == want ? p : NULL;
}

static int matching(struct cursor *c, const char *key, const char *expected, size_t n)
{
    const unsigned char *p = field(c, key, n);
    if (!p) return 0;
    for (size_t i = 0; i < n; ++i)
        if (p[i] != (unsigned char)expected[i]) return 0;
    return 1;
}

#define TEXT(c, key, str) matching((c), (key), (str), sizeof(str))

static int number(struct cursor *c, const char *key, uint32_t expected)
{
    const unsigned char *p = field(c, key, 4);
    return p && le32(p) == expected;
}

static int node(struct cursor *c, uint32_t count, uint32_t kids,
                const char *name, size_t n, uint32_t handle)
{
    const unsigned char *h = take(c, 8);
    return h && le32(h) == count && le32(h + 4) == kids &&
           matching(c, "name", name, n) && number(c, "AAPL,phandle", handle);
}

#define NODE(c, count, kids, name, handle) \
    node((c), (count), (kids), (name), sizeof(name), (handle))

static int cells(struct cursor *c, uint32_t addr, uint32_t len)
{
    return number(c,"#address-cells",addr) && number(c,"#size-cells",len);
}

struct bank {
    uint64_t base, size, top;
    int require_seed;
};
static int metadata(struct cursor *c, const struct bank *expected)
{
    if (!NODE(c,6,4,"device-tree",1) ||
        !TEXT(c,"compatible","xiaomi,sweet\0qcom,sm7150")) return 0;
    size_t n;
    const unsigned char *tag = property(c,"model",&n);
    if (!tag || n < 2 || n > 64 || tag[n-1]) return 0;
    for (size_t i = 0; i + 1 < n; ++i)
        if (tag[i] < 33 || tag[i] > 126 || tag[i] == '/') return 0;
    const int seeded = expected && expected->require_seed;
    if (!cells(c,2,2) || !NODE(c,seeded ? 5u : 4u,1,"chosen",2)) return 0;
    const unsigned char *base = field(c,"dram-base",8);
    const unsigned char *span = field(c,"dram-size",8);
    if (seeded) {
        /* Check the bootloader field in place. Freshness and provenance
         * require the trusted loader. XNU consumes and clears the value. */
        const unsigned char *seed = field(c,"random-seed",256);
        if (!seed) return 0;
        unsigned different = 0;
        for (size_t i = 1; i < 256; ++i) different |= seed[i] ^ seed[0];
        if (!different) return 0;
    }
    if (!base || !span || !NODE(c,3,0,"memory-map",3)) return 0;
    const unsigned char *ram = field(c,"RAMDisk",16);
    if (!ram) return 0;
    uint64_t lo = le64(base), size = le64(span), addr = le64(ram);
    if (lo < (UINT64_C(1) << 32) || (lo & ((UINT64_C(1) << 25) - 1)) ||
        lo >= (UINT64_C(1) << 40) || size > (UINT64_C(1) << 40) - lo ||
        ((size | addr) & (PAGE_BYTES - 1)) || size > UINT64_MAX - lo ||
        size <= IMAGE_BYTES + 2 * PAGE_BYTES || le64(ram+8) != IMAGE_BYTES ||
        addr <= lo || addr - lo > size - IMAGE_BYTES - 2 * PAGE_BYTES) return 0;
    if (expected && (lo != expected->base || size != expected->size ||
        addr + IMAGE_BYTES + 2 * PAGE_BYTES != expected->top)) return 0;
    return NODE(c,2,0,"defaults",4);
}

static int common_clock(struct cursor *c, const char *key, uint32_t *saved)
{
    const unsigned char *p = field(c,key,4);
    if (!p || !le32(p) || (*saved && *saved != le32(p))) return 0;
    *saved = le32(p);
    return 1;
}

static int processors(struct cursor *c)
{
    if (!NODE(c,4,8,"cpus",5) || !cells(c,1,0)) return 0;
    uint32_t bus = 0, memory = 0;
    for (uint32_t i = 0; i < 8; ++i) {
        char name[5] = {'c','p','u',(char)('0' + i),0};
        if (!NODE(c,19,0,name,6+i) ||
            !TEXT(c,"device_type","cpu") ||
            !TEXT(c,"compatible","qcom,kryo470\0ARM,v8")) return 0;
        if (i == 0 ? !TEXT(c,"state","running") : !TEXT(c,"state","stopped")) return 0;
        if (!number(c,"reg",i << 8) || !number(c,"cpu-id",i) ||
            !number(c,"cluster-id",0) || !number(c,"cluster-type",0) ||
            !number(c,"die-cluster-id",0) || !number(c,"cluster-core-id",i) ||
            !number(c,"l2-cache-id",i) || !number(c,"l3-cache-id",0) ||
            !number(c,"timebase-frequency",TIMEBASE) ||
            !number(c,"clock-frequency",TIMEBASE * (i < 6 ? 94u : 120u)) ||
            !common_clock(c,"bus-frequency",&bus) ||
            !common_clock(c,"memory-frequency",&memory) ||
            !number(c,"peripheral-frequency",TIMEBASE) ||
            !number(c,"fixed-frequency",TIMEBASE)) return 0;
    }
    return 1;
}

static int io_windows(struct cursor *c)
{
    if (!NODE(c,7,1,"arm-io",14) ||
        !TEXT(c,"device_type","sweet-io") ||
        !TEXT(c,"compatible","sweet-io\0arm-io")) return 0;
    const unsigned char *ranges = field(c,"ranges",24);
    if (!ranges || le64(ranges) != 0) return 0;
    uint64_t soc = le64(ranges+8);
    if (!soc || (soc & (PAGE_BYTES - 1)) || soc > DISTRIBUTOR ||
        le64(ranges+16) != (UINT64_C(1) << 32) - soc) return 0;
    if (!cells(c,2,2) || !NODE(c,6,0,"gic",15) ||
        !TEXT(c,"compatible","arm,gic-v3")) return 0;
    const unsigned char *reg = field(c,"reg",32);
    if (!reg || le64(reg) != DISTRIBUTOR - soc || le64(reg+8) != 0x10000 ||
        le64(reg+16) != REDISTRIBUTORS - soc || le64(reg+24) != 0x100000) return 0;
    return field(c,"interrupt-controller",0) != NULL &&
           number(c,"virtual-timer-intid",19);
}

static int check(const void *tree, size_t n, const struct bank *expected)
{
    if (!tree || n < 8 || n > PAGE_BYTES || (n & 3u)) return 0;
    struct cursor c = {(const unsigned char *)tree, n};
    return metadata(&c,expected) && processors(&c) && io_windows(&c) && !c.left;
}

int sweet_adt_check(const void *tree, size_t n)
{
    return check(tree, n, NULL);
}

int sweet_adt_check_bank(const void *tree, size_t n, uint64_t expected_base,
                         uint64_t expected_size, uint64_t expected_top)
{
    const struct bank b = {expected_base,expected_size,expected_top,0};
    return check(tree,n,&b);
}

int sweet_adt_check_seeded_bank(const void *tree, size_t n, uint64_t expected_base,
                                uint64_t expected_size, uint64_t expected_top)
{
    const struct bank b = {expected_base,expected_size,expected_top,1};
    return check(tree,n,&b);
}
