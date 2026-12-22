/* Kernel-side verifier. The two vendor functions must be strong imports.
 * Only a trusted transport that verifies provenance, freshness, phase,
 * boot identity and the exact authenticated kernel may supply them.
 * An independent secure service must maintain replay state. */
#include "gate.h"
#include "seal.h"
extern int sweet_vendor_boot_plan(struct sweet_seal_plan *);
extern int sweet_vendor_read_protected(uint64_t, struct sweet_seal_proof *);

static int verify(uint64_t serial, uint64_t entry, uint64_t base,
                  uint64_t bytes, uint64_t start, uint64_t end)
{
    struct sweet_seal_plan plan = {0};
    struct sweet_seal_proof proof = {0};
    if (sweet_vendor_boot_plan(&plan) || !sweet_seal_plan_valid(&plan)) return 0;
    if (serial == 1 && entry != plan.map.vectors.start) return 0;
    if (serial == 3 && (base != plan.map.bank.start ||
        bytes != plan.map.bank.end - plan.map.bank.start ||
        start != plan.map.root.start || end != plan.map.root.end)) return 0;
    if (sweet_vendor_read_protected(serial,&proof)) return 0;
    return sweet_seal_evidence(&plan,serial,&proof);
}

int sweet_gate_entry(uint64_t entry)
{
    return verify(1,entry,0,0,0,0);
}

int sweet_gate_lock(void)
{
    return verify(2,0,0,0,0,0);
}

int sweet_gate_root(uint64_t base, uint64_t bytes, uint64_t start, uint64_t end)
{
    return verify(3,0,base,bytes,start,end);
}
