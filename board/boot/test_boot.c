/* Synthetic offsets only. This suite also runs freestanding on ARM64.
 * A nonzero return value identifies the failed check by source line. */
#include "sweet_boot.h"
#include "ram_guard.h"

#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
#define PAGE UINT64_C(0x4000)

static void
fixture(struct sweet_boot_input *b)
{
    b->phys_base = UINT64_C(0x40000000);
    b->virt_base = UINT64_C(0xfffffe0020000000);
    b->mem_size = UINT64_C(0x20000000);
    b->image_end_pa = UINT64_C(0x42345678);
    b->top_pa = UINT64_C(0x43350000);
    b->tree_va = UINT64_C(0xfffffe0023348000);
    b->tree_bytes = 1024;
    b->args_pa = UINT64_C(0x4334c000);
    b->disk_pa = UINT64_C(0x42348000);
    b->disk_bytes = UINT64_C(0x1000000);
    b->property_bytes = 16;
}

static int
accepted(const struct sweet_boot_input *b)
{
    struct sweet_boot_span span;
    return sweet_boot_validate(b, &span) == 1 &&
        span.reserved_start == UINT64_C(0x42348000) &&
        span.reserved_end == UINT64_C(0x43348000) &&
        lab_can_register(b->disk_pa, b->disk_bytes, (size_t)b->property_bytes,
                         span.reserved_start, span.reserved_end, -1, 0);
}

static int
rejected(const struct sweet_boot_input *b)
{
    struct sweet_boot_span span = { UINT64_MAX, UINT64_MAX };
    return sweet_boot_validate(b, &span) == 0 &&
        span.reserved_start == 0 && span.reserved_end == 0;
}

#define BAD(field, value) do { \
    fixture(&b); b.field = (value); CHECK(rejected(&b)); \
} while (0)

int
main(void)
{
    struct sweet_boot_input b;
    fixture(&b);
    CHECK(accepted(&b));
    CHECK(!sweet_boot_validate(&b, NULL));
    CHECK(rejected(NULL));

    /* Every possible image tail in the last page rounds to one boundary. */
    for (uint64_t i = 0; i < PAGE; ++i) {
        b.image_end_pa = b.disk_pa - i;
        CHECK(accepted(&b));
    }
    for (uint64_t n = 216; n <= PAGE; ++n) {
        b.tree_bytes = n;
        CHECK((n % 4) ? rejected(&b) : accepted(&b));
    }
    b.mem_size = b.top_pa - b.phys_base;
    CHECK(accepted(&b));
    b.mem_size -= PAGE;
    CHECK(rejected(&b));

    BAD(phys_base, 0);
    BAD(virt_base, 0);
    BAD(phys_base, b.phys_base + PAGE);
    BAD(virt_base, b.virt_base + PAGE);
    BAD(mem_size, 0);
    BAD(mem_size, b.disk_bytes + 2 * PAGE);
    BAD(mem_size, b.mem_size - 1);
    BAD(mem_size, UINT64_MAX & ~(PAGE - 1));
    BAD(image_end_pa, b.phys_base);
    BAD(image_end_pa, b.phys_base - 1);
    BAD(image_end_pa, b.disk_pa - PAGE);
    BAD(image_end_pa, b.disk_pa + 1);
    BAD(image_end_pa, UINT64_MAX);
    BAD(tree_bytes, 0);
    BAD(tree_bytes, 212);
    BAD(tree_bytes, PAGE + 4);
    BAD(tree_bytes, UINT64_MAX);
    BAD(tree_va, b.disk_pa + b.disk_bytes);
    BAD(tree_va, b.tree_va - 1);
    BAD(args_pa, b.args_pa + PAGE);
    BAD(args_pa, b.args_pa - 1);
    BAD(top_pa, b.top_pa - PAGE);
    BAD(top_pa, b.top_pa + 1);
    BAD(disk_pa, b.disk_pa - PAGE);
    BAD(disk_pa, b.disk_pa + 1);
    BAD(disk_pa, UINT64_MAX - PAGE + 1);
    BAD(disk_bytes, 0);
    BAD(disk_bytes, b.disk_bytes + PAGE);
    BAD(disk_bytes, UINT64_MAX);
    BAD(property_bytes, 0);
    BAD(property_bytes, 15);
    BAD(property_bytes, 17);
    BAD(property_bytes, UINT64_C(0x100000010));

    /* Contradict only the trusted image extent while keeping the entire
     * claimed disk/tree/argument layout internally consistent. */
    fixture(&b);
    b.disk_pa += PAGE;
    b.tree_va += PAGE;
    b.args_pa += PAGE;
    b.top_pa += PAGE;
    CHECK(rejected(&b));

    /* Physical addresses must survive the 4 GiB boundary intact. */
    fixture(&b);
    b.phys_base += UINT64_C(0x100000000);
    b.image_end_pa += UINT64_C(0x100000000);
    b.disk_pa += UINT64_C(0x100000000);
    b.args_pa += UINT64_C(0x100000000);
    b.top_pa += UINT64_C(0x100000000);
    struct sweet_boot_span upper;
    CHECK(sweet_boot_validate(&b, &upper) == 1);
    CHECK(upper.reserved_start == UINT64_C(0x142348000));
    CHECK(upper.reserved_end == UINT64_C(0x143348000));
    b.disk_pa &= UINT32_MAX;
    CHECK(rejected(&b));

    /* Alignment is an independent requirement even if offsets match. */
    fixture(&b);
    b.virt_base += PAGE;
    b.tree_va += PAGE;
    CHECK(rejected(&b));
    fixture(&b);
    b.phys_base += PAGE;
    b.image_end_pa += PAGE;
    b.disk_pa += PAGE;
    b.args_pa += PAGE;
    b.top_pa += PAGE;
    CHECK(rejected(&b));

    /* Correct relative pointers still cannot legitimize a wrapping bank. */
    fixture(&b);
    b.virt_base = UINT64_C(0xfffffffff0000000);
    b.tree_va = UINT64_C(0xfffffffff3348000);
    CHECK(rejected(&b));
    fixture(&b);
    b.phys_base = UINT64_C(0xfffffffff0000000);
    b.image_end_pa = UINT64_C(0xfffffffff2345678);
    b.disk_pa = UINT64_C(0xfffffffff2348000);
    b.args_pa = UINT64_C(0xfffffffff334c000);
    b.top_pa = UINT64_C(0xfffffffff3350000);
    CHECK(rejected(&b));
    return 0;
}
