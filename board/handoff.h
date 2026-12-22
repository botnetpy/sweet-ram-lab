#ifndef SWEET_HANDOFF_H
#define SWEET_HANDOFF_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <mach/vm_types.h>
#include <pexpert/arm64/boot.h>
#include "binding.h"

struct sweet_mapping {
    uint64_t kernel_end_va;
    uint64_t original_args_va;
    uint64_t live_tree_va;
    uint64_t (*to_virtual)(uint64_t);
    uint64_t (*to_physical)(uint64_t);
};

int sweet_register_root(const boot_args *, const struct sweet_mapping *,
                        const void *, size_t, dev_t *);
#endif
