/* Exercise the exact root selection fragment with a synthetic registry.
 * This host executable is never included in the kernel. The separate C
 * handoff test checks the underlying memory and device-registration API. */
#include <cstdio>
#include <cstring>
extern "C" {
#include "handoff.h"
}
using std::strcmp;
#define CONFIG_SECURE_BSD_ROOT 1
#define CONFIG_KERNEL_INTEGRITY 1

static const char *gIODTPlane = "test";
static const char *conflict;
static int absent, calls, allow, releases;
static boot_args args_fixture;
static uint64_t end_kern = 0x400000, sweet_original_args_va = 0x1404000;
static uint64_t sweet_to_virtual(uint64_t x) { return x; }
static uint64_t sweet_to_physical(uint64_t x) { return x; }
static struct {
    void *bootArgs;
    void *deviceTreeHead;
    size_t deviceTreeSize;
} PE_state;

struct OSData {
    const void *getBytesNoCopy() const { return this; }
    size_t getLength() const { return 16; }
};
#define OSDynamicCast(type, ptr) static_cast<type *>(ptr)
static OSData disk_fixture;
struct IORegistryEntry {
    bool map;
    static IORegistryEntry *fromPath(const char *path, const char *plane)
    {
        static IORegistryEntry chosen{false}, mem{true};
        if (plane != gIODTPlane) return nullptr;
        if (!strcmp(path,"/chosen")) return absent == 1 ? nullptr : &chosen;
        if (!strcmp(path,"/chosen/memory-map")) return absent == 2 ? nullptr : &mem;
        return nullptr;
    }
    OSData *getProperty(const char *name) const
    {
        if (map) return !strcmp(name,"RAMDisk") && absent != 3 ? &disk_fixture : nullptr;
        return conflict && !strcmp(name,conflict) ? &disk_fixture : nullptr;
    }
    void release() { ++releases; }
};

[[noreturn]] static void panic(const char *) { throw 1; }
extern "C" int sweet_register_root(const boot_args *ba, const sweet_mapping *map,
                                    const void *d, size_t n, dev_t *id)
{
    ++calls;
    if (!allow || ba != &args_fixture || d != &disk_fixture || n != 16 ||
        map->kernel_end_va != end_kern || map->original_args_va != sweet_original_args_va ||
        map->to_virtual != sweet_to_virtual || map->to_physical != sweet_to_physical ||
        map->live_tree_va != reinterpret_cast<uintptr_t>(PE_state.deviceTreeHead)) return 0;
    *id = 27;
    return 1;
}

static bool choose(int didRam, int mountAttempts, unsigned rootNameSize, const char *rdBootVar)
{
#include "root.inc"
    return didRam == 1 && sweet_root == 27 && releases == 2;
}

int main()
{
    unsigned passed = 0;
#define CASE(expected, count, change) do { \
    int prior=0, attempts=1; unsigned capacity=4; const char *rd="md0"; \
    allow=1; absent=calls=releases=0; conflict=nullptr; \
    args_fixture.deviceTreeLength=4096; PE_state={&args_fixture, &disk_fixture, 4096}; \
    change; bool result=false; \
    try { result=choose(prior, attempts, capacity, rd); } catch(int) { result=false; } \
    if (result!=(expected) || calls!=(count)) { std::fprintf(stderr,"selection %d\n", __LINE__); return 1; } \
    ++passed; } while(0)
    CASE(true,1,(void)0);
    CASE(false,0,prior=1);
    CASE(false,0,attempts=2);
    CASE(false,0,capacity=3);
    CASE(false,0,rd="sd0a");
    CASE(false,0,rd="md1");
    CASE(false,0,PE_state.bootArgs=nullptr);
    CASE(false,0,PE_state.deviceTreeHead=nullptr);
    CASE(false,0,PE_state.deviceTreeSize=0);
    CASE(false,0,PE_state.deviceTreeSize=10);
    for (int k=1; k<=3; ++k) { CASE(false,0,absent=k); }
    const char *const keys[]={"boot-uuid","root-matching","rootpath","root-dmg","root-ramfile","boot-ramdmg","rootdev"};
    for (const auto *key : keys) { CASE(false,0,conflict=key); }
    CASE(false,1,allow=0);
    std::printf("%u registry selection cases passed\n", passed);
    return 0;
}
