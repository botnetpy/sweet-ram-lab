/* Shared readback validation. Does not authenticate the channel. */
#include "seal.h"
static int same_range(struct sweet_range x, struct sweet_range y)
{
    return x.start == y.start && x.end == y.end;
}

static int overlaps(struct sweet_range x, struct sweet_range y)
{
    return x.start < y.end && y.start < x.end;
}

int sweet_seal_plan_valid(const struct sweet_seal_plan *p)
{
    if (!p || !sweet_monitor_layout_ok(&p->map)) return 0;
    const struct sweet_range v = p->rodata;
    return v.start >= p->map.bank.start && v.end <= p->map.bank.end &&
           v.end > v.start && !((v.start | v.end) & UINT64_C(16383)) &&
           !overlaps(v,p->map.text) && !overlaps(v,p->map.reset_data) &&
           !overlaps(v,p->map.page_tables) && !overlaps(v,p->map.root);
}

int sweet_seal_same(const struct sweet_seal_plan *a, const struct sweet_seal_plan *b)
{
    return a && b && a->map.boot_epoch == b->map.boot_epoch &&
           a->map.pa_bits == b->map.pa_bits &&
           same_range(a->map.bank,b->map.bank) &&
           same_range(a->map.text,b->map.text) &&
           same_range(a->map.vectors,b->map.vectors) &&
           same_range(a->map.reset_data,b->map.reset_data) &&
           same_range(a->map.page_tables,b->map.page_tables) &&
           same_range(a->map.root,b->map.root) && same_range(a->rodata,b->rodata);
}

int sweet_seal_evidence(const struct sweet_seal_plan *trusted, uint64_t serial,
                        const struct sweet_seal_proof *proof)
{
    if (!serial || !proof || !sweet_seal_plan_valid(trusted) ||
        proof->serial != serial || !sweet_seal_same(trusted,&proof->plan) ||
        proof->reset_entry != trusted->map.vectors.start) return 0;
    return proof->guards == (serial == 1 ? SWEET_RESET_FIXED : SWEET_ALL_GUARDS);
}
