/* ARM64 RAM-only metadata producer for the pinned non-SPTM boot ABI.
 * This is a loader component, kept out of the XNU platform archive. */
#include "prepare.h"
#include "../platform/adt/sweet_early.h"

enum { HEADER = 36, FIELD = 256, EXTRA = HEADER + FIELD };
_Static_assert(sizeof(boot_args) == SWEET_LAB_BOOT_BYTES, "unexpected XNU ABI");
_Static_assert(BOOT_LINE_LENGTH == SWEET_LAB_XNU_BYTES, "wrong XNU command width");
_Static_assert(SWEET_LAB_INPUT_BYTES <= BOOT_LINE_LENGTH, "loader input must fit");
_Static_assert(offsetof(boot_args, CommandLine) == 108, "unexpected command offset");
_Static_assert(sizeof(struct sweet_loader_pages) == 32768, "metadata spans two pages");
_Static_assert(offsetof(struct sweet_loader_pages, second) == 16384, "argument page offset");

void sweet_loader_erase(struct sweet_loader_pages *p)
{
    if (!p) return;
    volatile unsigned char *b = (volatile unsigned char *)p;
    for (size_t i = 0; i < sizeof(*p); ++i) b[i] = 0;
}

int sweet_loader_plan(const struct sweet_loader_input *in, size_t n,
                      struct sweet_boot_input *out)
{
    const uint64_t page = SWEET_LAB_PAGE_BYTES, disk = SWEET_LAB_DISK_BYTES;
    const uint64_t tail = disk + 2 * page;
    if (!out) return 0;
    *out = (struct sweet_boot_input){0};
    if (!in || !lab_loader_cmd(in->command,sizeof(in->command)) ||
        n < 8 || n > page - EXTRA || (n & 3u) ||
        in->bytes > UINT64_MAX - in->phys || in->bytes > UINT64_MAX - in->virt ||
        in->usable_end_pa > in->phys + in->bytes ||
        in->image_end_pa <= in->phys || in->image_end_pa >= in->usable_end_pa ||
        in->usable_end_pa - in->image_end_pa < tail) return 0;
    const uint64_t start = (in->image_end_pa + page - 1) & ~(page - 1);
    if (in->usable_end_pa - start < tail) return 0;
    struct sweet_boot_input b = {
        .phys_base=in->phys, .virt_base=in->virt, .mem_size=in->bytes,
        .image_end_pa=in->image_end_pa, .top_pa=start+tail,
        .tree_va=in->virt+(start+disk-in->phys), .tree_bytes=n+EXTRA,
        .args_pa=start+disk+page, .disk_pa=start, .disk_bytes=disk,
        .property_bytes=16
    };
    struct sweet_boot_span span;
    if (!sweet_boot_validate(&b,&span) ||
        span.reserved_start != start || span.reserved_end != start+disk) return 0;
    *out = b;
    return 1;
}

static uint32_t word(const unsigned char *p)
{
    return p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}

static uint64_t wide(const unsigned char *p)
{
    return word(p) | ((uint64_t)word(p+4) << 32);
}

/* Only after sweet_adt_check has checked the structure and bounds
 * of this fixed schema. The caller owns the immutable input throughout. */
static int advance(const unsigned char *t, size_t n, size_t *index, unsigned count)
{
    if (*index > n || n-*index < 8) return 0;
    *index += 8;
    while (count--) {
        if (n-*index < HEADER) return 0;
        const size_t size = word(t+*index+32);
        if (size > FIELD) return 0;
        const size_t span = HEADER + ((size+3u) & ~(size_t)3u);
        if (span > n-*index) return 0;
        *index += span;
    }
    return 1;
}

static int distinct(const void *a, size_t na, const void *b, size_t nb)
{
    const uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return x && y && na && nb && na <= UINTPTR_MAX-x && nb <= UINTPTR_MAX-y &&
           (x+na <= y || y+nb <= x);
}

int sweet_loader_prepare(const struct sweet_loader_input *in,
                         const unsigned char *t, size_t n,
                         uint64_t output_pa, struct sweet_loader_pages *p,
                         struct sweet_loader_source *source)
{
    struct sweet_boot_input b;
    if (!p || ((uintptr_t)p & (SWEET_LAB_PAGE_BYTES-1)) ||
        !distinct(p,sizeof(*p),t,n) || !distinct(p,sizeof(*p),in,sizeof(*in)) ||
        (source && (!distinct(p,sizeof(*p),source,sizeof(*source)) ||
                    !distinct(t,n,source,sizeof(*source)) ||
                    !distinct(in,sizeof(*in),source,sizeof(*source)))) ||
        !distinct(in,sizeof(*in),t,n) ||
        !sweet_loader_plan(in,n,&b) || output_pa != b.disk_pa+b.disk_bytes)
        return 0; /* no ownership of invalid or overlapping destinations */
    if (source && source->used) return 0; /* never alter a previous result */
    sweet_loader_erase(p);
    if (!source || !source->fill || !sweet_adt_check(t,n)) return 0;

    size_t chosen=0;
    if (!advance(t,n,&chosen,6)) return 0;
    size_t at=chosen;
    if (!advance(t,n,&at,4) || at < 52 || word(t+chosen) != 4 ||
        wide(t+at-52) != b.phys_base || wide(t+at-8) != b.mem_size) return 0;
    size_t desc=at;
    if (!advance(t,n,&desc,3) || desc < at+16) return 0;
    desc -= 16;
    const uint64_t old = wide(t+desc);
    if (old > UINT64_MAX-SWEET_LAB_DISK_BYTES-2*SWEET_LAB_PAGE_BYTES ||
        !sweet_adt_check_bank(t,n,b.phys_base,b.mem_size,
                             old+SWEET_LAB_DISK_BYTES+2*SWEET_LAB_PAGE_BYTES)) return 0;

    unsigned char *out=p->tree;
    for (size_t i=0; i<at; ++i) out[i]=t[i];
    for (size_t i=at; i<n; ++i) out[i+EXTRA]=t[i];
    out[chosen]=5;
    const char key[]="random-seed";
    for (size_t i=0; i<sizeof(key); ++i) out[at+i]=(unsigned char)key[i];
    out[at+33]=1; /* 256 in a zeroed little-endian length field */
    for (size_t i=0; i<8; ++i) out[desc+EXTRA+i]=(unsigned char)(b.disk_pa>>(i*8));
    source->used=1;
    if (source->fill(source->context,out+at+HEADER,FIELD) != FIELD ||
        !sweet_adt_check_seeded_bank(out,b.tree_bytes,b.phys_base,b.mem_size,b.top_pa)) {
        sweet_loader_erase(p);
        return 0;
    }
    boot_args *boot=&p->second.args;
    boot->Revision=kBootArgsRevision2;
    boot->Version=kBootArgsVersion2;
    boot->physBase=b.phys_base;
    boot->virtBase=b.virt_base;
    boot->memSize=boot->memSizeActual=b.mem_size;
    boot->topOfKernelData=b.top_pa;
    boot->deviceTreeP=(void *)(uintptr_t)b.tree_va;
    boot->deviceTreeLength=(uint32_t)b.tree_bytes;
    for (size_t i=0; i<sizeof(in->command); ++i) boot->CommandLine[i]=in->command[i];
    if (!lab_xnu_cmd(boot->CommandLine,sizeof(boot->CommandLine)) ||
        !sweet_early_layout_ok(boot,b.tree_va+SWEET_LAB_PAGE_BYTES)) {
        sweet_loader_erase(p);
        return 0;
    }
    return 1;
}
