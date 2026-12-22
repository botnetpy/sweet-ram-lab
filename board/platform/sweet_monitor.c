#include "sweet_monitor.h"

#define PAGE UINT64_C(16384)
#define VECTOR_PAGE UINT64_C(4096)
#define ROOT_BYTES (UINT64_C(16) << 20)

static int inside(struct sweet_range x, struct sweet_range parent)
{
    return x.start >= parent.start && x.end > x.start && x.end <= parent.end;
}
static int pages(struct sweet_range x)
{
    return x.start && x.start < x.end && !((x.start | x.end) & (PAGE - 1));
}

int sweet_monitor_layout_ok(const struct sweet_monitor_map *m)
{
    if (!m || !m->boot_epoch || !pages(m->bank)) return 0;
    switch (m->pa_bits) {
    case 32: case 36: case 40: case 42: case 44: case 48: break;
    default: return 0;
    }
    if (m->bank.end > (UINT64_C(1) << m->pa_bits)) return 0;
    const struct sweet_range parts[] = { m->text, m->reset_data, m->page_tables, m->root };
    for (unsigned i = 0; i < 4; ++i) {
        if (!pages(parts[i]) || !inside(parts[i], m->bank)) return 0;
        for (unsigned j = 0; j < i; ++j) {
            if (parts[i].start < parts[j].end && parts[j].start < parts[i].end)
                return 0;
        }
    }
    return inside(m->vectors, m->text) &&
        !(m->vectors.start & (VECTOR_PAGE - 1)) &&
        !(m->vectors.end & 3u) &&
        m->vectors.end - m->vectors.start <= VECTOR_PAGE &&
        m->root.end - m->root.start == ROOT_BYTES;
}

#ifndef SWEET_LAYOUT_ONLY
static enum sweet_monitor_status transact(struct sweet_monitor *s,
                                           enum sweet_monitor_op op)
{
    const struct sweet_monitor_provider *p = s->provider;
    struct sweet_monitor_report r = {0};
    const uint32_t locked = op == SWEET_SET_ENTRY ? 0u : 1u;
    s->state = SWEET_MONITOR_BUSY;
    if (s->sequence == UINT64_MAX || !p || !p->request ||
        !p->read_authenticated || !sweet_monitor_layout_ok(&s->layout)) goto bad;
    ++s->sequence;
    if (p->request(p->context, op, &s->layout, s->sequence) != 0 ||
        p->read_authenticated(p->context, &s->layout, &r) != 0 ||
        s->state != SWEET_MONITOR_BUSY || r.epoch != s->layout.boot_epoch ||
        r.sequence != s->sequence || r.entry != s->layout.vectors.start ||
        r.reset_entry_installed != 1 || r.hardware_locked != locked) goto bad;
    s->state = locked ? SWEET_MONITOR_LOCKED : SWEET_MONITOR_ENTRY;
    return SWEET_MONITOR_CONFIRMED;
bad:
    s->state = SWEET_MONITOR_POISONED;
    return SWEET_MONITOR_FAILED;
}

enum sweet_monitor_status sweet_monitor_register(struct sweet_monitor *s,
    const struct sweet_monitor_provider *p, const struct sweet_monitor_map *m,
    uint64_t vector_pa)
{
    if (!s || s->state != SWEET_MONITOR_NEW || s->sequence || s->provider)
        return SWEET_MONITOR_BAD_STATE;
    if (!sweet_monitor_layout_ok(m) || vector_pa != m->vectors.start)
        return SWEET_MONITOR_REJECTED;
    if (!p || !p->request || !p->read_authenticated)
        return SWEET_MONITOR_UNAVAILABLE;
    s->layout = *m;
    s->provider = p;
    return transact(s, SWEET_SET_ENTRY);
}

enum sweet_monitor_status sweet_monitor_lock(struct sweet_monitor *s)
{
    if (!s || s->state != SWEET_MONITOR_ENTRY || s->sequence != 1)
        return SWEET_MONITOR_BAD_STATE;
    return transact(s, SWEET_LOCK);
}
enum sweet_monitor_status sweet_monitor_recheck(struct sweet_monitor *s)
{
    if (!s || s->state != SWEET_MONITOR_LOCKED || s->sequence < 2)
        return SWEET_MONITOR_BAD_STATE;
    return transact(s, SWEET_READ_LOCK);
}
#endif
