/* Synthetic transport only. No privileged execution. */
#include "sweet_monitor.h"
#include <stdio.h>

#define BASE UINT64_C(0x400000000)
static const struct sweet_monitor_map layout = {
    {BASE, BASE+0x4000000}, {BASE, BASE+0x400000},
    {BASE+0x1000, BASE+0x1800}, {BASE+0x400000, BASE+0x404000},
    {BASE+0x800000, BASE+0x1800000}, {BASE+0x500000, BASE+0x580000},
    714, 36
};
struct model {
    struct sweet_monitor_report reply;
    unsigned calls, reads, fault;
};
static int submit(void *ctx, enum sweet_monitor_op op,
                  const struct sweet_monitor_map *m, uint64_t seq)
{
    struct model *t = ctx;
    ++t->calls;
    if (t->fault == 1) return -1;
    if ((seq == 1 && op != SWEET_SET_ENTRY) || (seq == 2 && op != SWEET_LOCK) ||
        (seq > 2 && op != SWEET_READ_LOCK)) return -1;
    t->reply = (struct sweet_monitor_report){
        m->boot_epoch, seq, m->vectors.start, op != SWEET_SET_ENTRY, 1
    };
    return 0;
}
static int observe(void *ctx, const struct sweet_monitor_map *m,
                   struct sweet_monitor_report *r)
{
    struct model *t = ctx;
    ++t->reads;
    if (m->boot_epoch != layout.boot_epoch || t->fault == 2) return -1;
    *r = t->reply;
    switch(t->fault) {
    case 3: r->epoch--; break;
    case 4: r->sequence--; break;
    case 5: r->entry &= UINT32_MAX; break;
    case 6: r->hardware_locked ^= 1u; break;
    case 7: r->reset_entry_installed = 0; break;
    case 8: r->hardware_locked = 2; break;
    }
    return 0;
}

int main(void)
{
    unsigned checks = 0;
    struct sweet_monitor s = {0};
    struct model t = {0};
    struct sweet_monitor_provider p = {&t,submit,observe};
    const uint64_t entry = layout.vectors.start;
#define CHECK(c) do { if (!(c)) {fprintf(stderr,"monitor line %d\n",__LINE__);return 1;} ++checks; } while (0)
#define BAD(path,v) do { struct sweet_monitor_map m = layout; m.path = (v); \
    CHECK(sweet_monitor_register(&s,&p,&m,m.vectors.start) == SWEET_MONITOR_REJECTED); \
    CHECK(!t.calls && !t.reads && s.state == SWEET_MONITOR_NEW); } while (0)
    CHECK(!sweet_monitor_layout_ok(NULL));
    CHECK(sweet_monitor_layout_ok(&layout));
    BAD(boot_epoch,0);
    BAD(pa_bits,32);
    BAD(pa_bits,64);
    BAD(text.start,BASE-16384);
    BAD(bank.end,UINT64_MAX);
    BAD(vectors.start,entry+4);
    BAD(vectors.end,entry);
    BAD(vectors.end,entry+4097);
    BAD(vectors.end,entry+4100);
    BAD(vectors.end,entry+9);
    BAD(reset_data.start,BASE);
    BAD(page_tables.start,BASE+0x400000);
    BAD(page_tables.end,layout.root.start+16384);
    BAD(root.end,layout.root.end+16384);
    CHECK(sweet_monitor_register(&s,NULL,&layout,entry)==SWEET_MONITOR_UNAVAILABLE);
    CHECK(sweet_monitor_register(&s,&p,&layout,entry+4)==SWEET_MONITOR_REJECTED);
    CHECK(sweet_monitor_recheck(&s)==SWEET_MONITOR_BAD_STATE);
    CHECK(sweet_monitor_lock(&s)==SWEET_MONITOR_BAD_STATE);
    CHECK(!t.calls && !t.reads);
    CHECK(sweet_monitor_register(&s,&p,&layout,entry)==SWEET_MONITOR_CONFIRMED);
    CHECK(sweet_monitor_register(&s,&p,&layout,entry)==SWEET_MONITOR_BAD_STATE);
    CHECK(sweet_monitor_lock(&s)==SWEET_MONITOR_CONFIRMED);
    CHECK(sweet_monitor_lock(&s)==SWEET_MONITOR_BAD_STATE);
    CHECK(sweet_monitor_recheck(&s)==SWEET_MONITOR_CONFIRMED);
    CHECK(t.calls==3 && t.reads==3 && s.state==SWEET_MONITOR_LOCKED);
    s.sequence=UINT64_MAX;
    CHECK(sweet_monitor_recheck(&s)==SWEET_MONITOR_FAILED);
    CHECK(t.calls==3 && s.state==SWEET_MONITOR_POISONED);
    for(unsigned stage=1; stage<=3; ++stage) {
        for(unsigned f=1; f<=8; ++f) {
            s=(struct sweet_monitor){0};
            t=(struct model){0};
            if (stage>1) CHECK(sweet_monitor_register(&s,&p,&layout,entry)==SWEET_MONITOR_CONFIRMED);
            if (stage>2) CHECK(sweet_monitor_lock(&s)==SWEET_MONITOR_CONFIRMED);
            t.fault=f;
            enum sweet_monitor_status rc=stage==1?sweet_monitor_register(&s,&p,&layout,entry):
                stage==2?sweet_monitor_lock(&s):sweet_monitor_recheck(&s);
            CHECK(rc==SWEET_MONITOR_FAILED && s.state==SWEET_MONITOR_POISONED);
            CHECK(sweet_monitor_lock(&s)==SWEET_MONITOR_BAD_STATE);
            CHECK(sweet_monitor_register(&s,&p,&layout,entry)==SWEET_MONITOR_BAD_STATE);
            CHECK(sweet_monitor_recheck(&s)==SWEET_MONITOR_BAD_STATE);
            CHECK(t.calls==stage && t.reads==stage-(f==1));
        }
    }
    printf("%u monitor client checks passed on a synthetic provider\n", checks);
    return 0;
}
