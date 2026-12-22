/* AArch64 identification fields from one supplied CPU snapshot. */
#ifndef SWEET_LOADER_FACTS_H
#define SWEET_LOADER_FACTS_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum sweet_id_mask {
    SWEET_ID_ISAR1 = 1u, SWEET_ID_ISAR2 = 2u, SWEET_ID_MMFR0 = 4u,
    SWEET_ID_ALL = SWEET_ID_ISAR1 | SWEET_ID_ISAR2 | SWEET_ID_MMFR0
};

struct sweet_cpu_snapshot {
    uint64_t isar1, isar2, mmfr0; /* ID_AA64ISAR{1,2}_EL1, ID_AA64MMFR0_EL1 */
    unsigned available; /* only fields actually observed on the same CPU */
};

enum sweet_fact_state {
    SWEET_FACT_UNKNOWN = 0, SWEET_FACT_NO, SWEET_FACT_YES,
    SWEET_FACT_RESERVED, SWEET_FACT_CONFLICT, SWEET_FACT_INVALID
};

enum sweet_auth_kind {
    SWEET_AUTH_UNSPECIFIED = 0, SWEET_AUTH_QARMA5,
    SWEET_AUTH_IMPLEMENTATION_DEFINED, SWEET_AUTH_QARMA3
};

struct sweet_auth_fact {
    enum sweet_fact_state state;
    enum sweet_auth_kind kind;
    unsigned encoding; /* nonzero only for a recognized, unique field */
};

struct sweet_cpu_facts {
    struct sweet_auth_fact address, generic;
    enum sweet_fact_state granule16, pa_range;
    unsigned pa_bits;
    unsigned output16_bits; /* ceiling with 64-bit descriptors */
    enum sweet_fact_state end_fits_pa, end_fits_16k;
};

/* Read a stable snapshot and replace a distinct result. A null snapshot
 * yields unknown hardware facts. A null result is ignored. required_end is
 * a nonzero exclusive byte bound, computed without overflow by the caller.
 * Compare states explicitly. No result grants permission to boot or asserts
 * active mappings, Apple compatibility, firmware trust or working keys. */
void sweet_cpu_facts(const struct sweet_cpu_snapshot *snapshot,
                     uint64_t required_end, struct sweet_cpu_facts *out);

#ifdef __cplusplus
}
#endif
#endif
