/* Metadata for the ARM64 device-tree entropy path. Never transfers control. */
#ifndef SWEET_PREPARE_H
#define SWEET_PREPARE_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <mach/vm_types.h>
#include <pexpert/arm64/boot.h>
#include "ram_guard.h"
#include "../boot/sweet_boot.h"

/* The trusted caller verifies the image, bank, private writable mapping,
 * physical exclusion ranges and exclusive usable limit independently. */
struct sweet_loader_input {
    uint64_t phys, virt, bytes, image_end_pa, usable_end_pa;
    char command[SWEET_LAB_INPUT_BYTES];
};

struct sweet_loader_pages {
    unsigned char tree[SWEET_LAB_PAGE_BYTES];
    union {
        boot_args args;
        unsigned char raw[SWEET_LAB_PAGE_BYTES];
    } second;
};

/* One object per boot, initially unused. The trusted provider must write
 * exactly n fresh bytes, return the actual count and keep no copies.
 * No default provider, retries or fallback values are supplied. */
struct sweet_loader_source {
    void *context;
    size_t (*fill)(void *context, unsigned char *destination, size_t n);
    unsigned used;
};

/* A plan makes no allocations and cannot establish memory ownership.
 * The template size excludes the runtime seed property. */
int sweet_loader_plan(const struct sweet_loader_input *, size_t template_bytes,
                      struct sweet_boot_input *);
void sweet_loader_erase(struct sweet_loader_pages *);

/* Serialized caller. Supply distinct, live objects including two private
 * 16 KiB output pages at the planned physical location. No I/O occurs here
 * other than a single invocation of the caller's entropy provider.
 * Discard output on any rejection. Erase before release or abandonment. */
int sweet_loader_prepare(const struct sweet_loader_input *,
                         const unsigned char *immutable_template, size_t template_bytes,
                         uint64_t output_pa, struct sweet_loader_pages *,
                         struct sweet_loader_source *);
#endif
