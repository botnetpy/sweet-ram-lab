#ifndef SWEET_LAB_BINDING_H
#define SWEET_LAB_BINDING_H

#include <sys/types.h>
#include "ram_guard.h"

/* The caller must provide the actual reserved span and its independent
 * kernel translation. No physical addresses are inferred by this code.
 * Perform the diagnostic in a serialized, single-attempt boot phase. */
struct lab_input {
    const char *command;
    size_t command_size;
    size_t property_size;
    uint64_t pa, length;
    uint64_t reserved_start, reserved_end;
    uint64_t translated_start, translated_last;
    int has_alternate_root;
};

enum lab_result {
    LAB_OK, LAB_REJECTED, LAB_OCCUPIED, LAB_ADD_FAILED, LAB_RANGE_FAILED
};

enum lab_result lab_check_registration(const struct lab_input *in, dev_t *verified);
#endif
