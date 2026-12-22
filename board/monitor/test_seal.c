/* Host-only policy tests. Synthetic evidence cannot establish a hardware lock. */
#ifndef SWEET_HOST_TEST
#error The synthetic seal provider is restricted to host tests
#endif
#include "seal.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    fprintf(stderr, "seal test line %d failed: %s\n", __LINE__, #expr); \
    exit(EXIT_FAILURE); } } while (0)

#define BASE UINT64_C(0x400000000)
#define PAGE UINT64_C(0x4000)
static const struct sweet_seal_plan layout = {
    .map = {
        .bank = {BASE, BASE + 0x4000000},
        .text = {BASE + 0x100000, BASE + 0x200000},
        .vectors = {BASE + 0x101000, BASE + 0x101800},
        .reset_data = {BASE + 0x400000, BASE + 0x408000},
        .root = {BASE + 0x800000, BASE + 0x1800000},
        .page_tables = {BASE + 0x500000, BASE + 0x580000},
        .boot_epoch = UINT64_C(0x100000007), .pa_bits = 36
    },
    .rodata = {BASE + 0x300000, BASE + 0x380000}
};

static enum sweet_monitor_op operation(uint64_t serial)
{
    if (serial == 1) return SWEET_SET_ENTRY;
    if (serial == 2) return SWEET_LOCK;
    return SWEET_READ_LOCK;
}

static struct sweet_seal_proof expected(uint64_t serial)
{
    return (struct sweet_seal_proof){
        .plan = layout, .serial = serial, .reset_entry = layout.map.vectors.start,
        .guards = serial == 1 ? SWEET_RESET_FIXED : SWEET_ALL_GUARDS
    };
}

struct fixture {
    struct sweet_seal service;
    struct sweet_seal_proof response;
    unsigned installs, locks, reads;
    int install_status, lock_status, read_status;
    unsigned disturb;
};

static unsigned calls(const struct fixture *f)
{
    return f->installs + f->locks + f->reads;
}

static int install(void *context, const struct sweet_seal_plan *p, uint64_t serial)
{
    struct fixture *f = context;
    ++f->installs;
    CHECK(serial == 1 && p->map.vectors.start == layout.map.vectors.start);
    return f->install_status;
}

static int protect(void *context, const struct sweet_seal_plan *p, uint64_t serial)
{
    struct fixture *f = context;
    ++f->locks;
    CHECK(serial == 2 && p->rodata.end == layout.rodata.end);
    return f->lock_status;
}

static int observe(void *context, uint64_t serial, struct sweet_seal_proof *proof)
{
    struct fixture *f = context;
    ++f->reads;
    CHECK(serial == f->service.serial && f->service.phase == SWEET_MONITOR_BUSY);
    *proof = f->response;
    if (f->disturb == 1) ++f->service.serial;
    if (f->disturb == 2) f->service.phase = SWEET_MONITOR_LOCKED;
    if (f->disturb == 3) f->service.initialized = 0;
    if (f->disturb == 4) {
        ++f->service.trusted.map.boot_epoch;
        ++proof->plan.map.boot_epoch;
    }
    return f->read_status;
}

static struct sweet_seal_device device(struct fixture *f)
{
    return (struct sweet_seal_device){f, install, protect, observe};
}

/* Every negative case gets a pristine service. Complete earlier phases
 * with independent readback before testing the requested transition. */
static void setup(struct fixture *f, unsigned next)
{
    *f = (struct fixture){0};
    struct sweet_seal_device d = device(f);
    CHECK(sweet_seal_start(&f->service, &layout, &d) == 1);
    CHECK(calls(f) == 0);
    for (unsigned i = 1; i < next; ++i) {
        struct sweet_seal_proof result = {0};
        f->response = expected(i);
        CHECK(sweet_seal_request(&f->service, operation(i), &layout, i, &result) == 1);
        CHECK(sweet_seal_evidence(&layout, i, &result) == 1);
        CHECK(result.serial == i && result.guards == f->response.guards);
        CHECK(f->service.phase == (i == 1 ? SWEET_MONITOR_ENTRY : SWEET_MONITOR_LOCKED));
        CHECK(f->installs == 1 && f->locks == (unsigned)(i >= 2) && f->reads == i);
    }
    f->response = expected(next);
}

static void bounds_and_start(void)
{
    CHECK(!sweet_seal_plan_valid(NULL));
    CHECK(sweet_seal_plan_valid(&layout));
    const struct sweet_range bad[] = {
        {0,0}, {layout.rodata.start,layout.rodata.start},
        {layout.rodata.end,layout.rodata.start},
        {layout.rodata.start+1,layout.rodata.end},
        {layout.rodata.start,layout.rodata.end-1},
        {BASE-PAGE,BASE}, {layout.map.bank.end,layout.map.bank.end+PAGE},
        {BASE,UINT64_MAX}, layout.map.text, layout.map.reset_data,
        layout.map.root, layout.map.page_tables,
        {layout.map.text.end-PAGE,layout.map.text.end+PAGE},
        {layout.map.root.start-PAGE,layout.map.root.start+PAGE},
        {layout.map.page_tables.start-PAGE,layout.map.page_tables.end+PAGE},
        {layout.map.reset_data.start,layout.map.reset_data.start+PAGE}
    };
    for (size_t i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i) {
        struct fixture f = {0};
        struct sweet_seal_device d = device(&f);
        struct sweet_seal_plan p = layout;
        p.rodata = bad[i];
        CHECK(!sweet_seal_plan_valid(&p));
        CHECK(!sweet_seal_start(&f.service, &p, &d));
        CHECK(calls(&f) == 0);
    }
    struct sweet_seal_plan edge = layout;
    edge.rodata = (struct sweet_range){layout.map.text.end,layout.map.reset_data.start};
    CHECK(sweet_seal_plan_valid(&edge));
    edge.rodata = (struct sweet_range){BASE,BASE+PAGE};
    CHECK(sweet_seal_plan_valid(&edge));
    edge.rodata = (struct sweet_range){layout.map.bank.end-PAGE,layout.map.bank.end};
    CHECK(sweet_seal_plan_valid(&edge));
    edge.map.boot_epoch = 0;
    CHECK(!sweet_seal_plan_valid(&edge));
    for (unsigned missing = 0; missing < 5; ++missing) {
        struct fixture f = {0};
        struct sweet_seal_device d = device(&f);
        if (missing == 0) d.install_reset = NULL;
        if (missing == 1) d.lock = NULL;
        if (missing == 2) d.read_protected = NULL;
        CHECK(!sweet_seal_start(&f.service, missing == 3 ? NULL : &layout,
                                missing == 4 ? NULL : &d));
        CHECK(calls(&f) == 0);
    }
}

/* A bad client input must be rejected before even a readback callback. */
static void refused(unsigned next, const struct sweet_seal_plan *p,
                    enum sweet_monitor_op op, uint64_t serial)
{
    struct fixture f;
    setup(&f, next);
    unsigned before = calls(&f);
    struct sweet_seal_proof out = expected(next);
    CHECK(!sweet_seal_request(&f.service, op, p, serial, &out));
    CHECK(!out.serial && !out.guards && !out.reset_entry && !out.plan.map.boot_epoch);
    CHECK(calls(&f) == before);
}

/* Ambiguous hardware effects require permanent refusal for this boot. */
static void poisoned(struct fixture *f, unsigned next)
{
    struct sweet_seal_proof out = expected(next);
    unsigned before = calls(f);
    CHECK(!sweet_seal_request(&f->service, operation(next), &layout, next, &out));
    CHECK(!out.serial && !out.guards && !out.reset_entry && !out.plan.map.boot_epoch);
    CHECK(calls(f) > before);
    CHECK(f->service.phase == SWEET_MONITOR_POISONED);
    before = calls(f);
    f->response = expected(next);
    f->install_status = f->lock_status = f->read_status = 0;
    CHECK(!sweet_seal_request(&f->service, operation(next), &layout, next, &out));
    struct sweet_seal_device d = device(f);
    CHECK(!sweet_seal_start(&f->service, &layout, &d));
    CHECK(f->service.phase == SWEET_MONITOR_POISONED && calls(f) == before);
}

static void corrupt(unsigned next, struct sweet_seal_proof bad)
{
    CHECK(!sweet_seal_evidence(&layout, next, &bad));
    struct fixture f;
    setup(&f, next);
    f.response = bad;
    poisoned(&f, next);
}

static void changed_map(unsigned next, struct sweet_seal_plan altered)
{
    CHECK(sweet_seal_plan_valid(&altered));
    refused(next, &altered, operation(next), next);
    struct sweet_seal_proof bad = expected(next);
    bad.plan = altered;
    bad.reset_entry = altered.map.vectors.start;
    corrupt(next, bad);
}

static void phase_cases(unsigned next)
{
    const enum sweet_monitor_op op = operation(next);
    refused(next, &layout, op, next-1);
    refused(next, &layout, op, next+1);
    refused(next, &layout, op, UINT64_MAX);
    refused(next, NULL, op, next);
    for (unsigned id = 0; id <= 4; ++id)
        if (id != (unsigned)op) refused(next, &layout, (enum sweet_monitor_op)id, next);

    struct sweet_seal_plan p;
#define ALTER(change) do { p = layout; change; changed_map(next, p); } while (0)
    ALTER(p.map.bank.start += PAGE);
    ALTER(p.map.bank.end -= PAGE);
    ALTER(p.map.text.start -= PAGE);
    ALTER(p.map.text.end += PAGE);
    ALTER(p.map.vectors.start -= 4096; p.map.vectors.end -= 4096);
    ALTER(p.map.vectors.end -= 4);
    ALTER(p.map.reset_data.start += PAGE);
    ALTER(p.map.reset_data.end += PAGE);
    ALTER(p.map.root.start += PAGE; p.map.root.end += PAGE);
    ALTER(p.map.page_tables.start += PAGE);
    ALTER(p.map.page_tables.end -= PAGE);
    ALTER(p.map.boot_epoch += UINT64_C(1) << 32);
    ALTER(p.map.pa_bits = 40);
    ALTER(p.rodata.start += PAGE);
    ALTER(p.rodata.end -= PAGE);
#undef ALTER

    struct sweet_seal_proof good = expected(next), bad = good;
    CHECK(sweet_seal_evidence(&layout, next, &good));
    CHECK(!sweet_seal_evidence(&layout, next, NULL));
    bad.serial += UINT64_C(1) << 32;
    corrupt(next,bad);
    bad = good;
    bad.serial--;
    corrupt(next,bad);
    bad = good;
    bad.reset_entry &= UINT32_MAX;
    corrupt(next,bad);
    for (unsigned mask = 0; mask < 256; ++mask) {
        if (mask == good.guards) continue;
        bad = good;
        bad.guards = mask;
        corrupt(next,bad);
    }
    for (unsigned bit = 8; bit < 32; ++bit) {
        bad = good;
        bad.guards |= UINT32_C(1) << bit;
        corrupt(next,bad);
    }
    for (int failure = -1; failure <= 1; failure += 2) {
        struct fixture f;
        setup(&f,next);
        f.read_status = failure;
        poisoned(&f,next);
        if (next <= 2) {
            setup(&f,next);
            if (next == 1) f.install_status = failure;
            else f.lock_status = failure;
            poisoned(&f,next);
        }
    }
}

static void rejected_read(struct sweet_seal *s, uint64_t serial)
{
    struct sweet_seal_proof out = expected(1);
    CHECK(!sweet_seal_readback(s,serial,&out));
    CHECK(!out.serial && !out.guards && !out.reset_entry && !out.plan.map.boot_epoch);
}

static void readback_cases(void)
{
    struct fixture f = {0};
    rejected_read(NULL,1);
    rejected_read(&f.service,1);
    setup(&f,1);
    rejected_read(&f.service,0);
    rejected_read(&f.service,1);
    CHECK(!calls(&f));
    for (unsigned serial = 1; serial <= 4; ++serial) {
        struct sweet_seal_proof out = {0};
        f.response = expected(serial);
        CHECK(sweet_seal_request(&f.service,operation(serial),&layout,serial,&out));
        const unsigned before = calls(&f);
        const enum sweet_monitor_step phase = f.service.phase;
        CHECK(!sweet_seal_readback(&f.service,serial,NULL));
        rejected_read(&f.service,serial-1);
        rejected_read(&f.service,serial+1);
        rejected_read(&f.service,serial+(UINT64_C(1)<<32));
        CHECK(calls(&f) == before);
        CHECK(f.service.phase == phase && f.service.serial == serial);
        for (unsigned n = 1; n <= 2; ++n) {
            out = (struct sweet_seal_proof){0};
            CHECK(sweet_seal_readback(&f.service,serial,&out));
            CHECK(sweet_seal_evidence(&layout,serial,&out));
            CHECK(f.service.serial == serial && f.service.phase == phase);
            CHECK(f.installs == 1 && f.locks == (unsigned)(serial >= 2));
            CHECK(calls(&f) == before+n);
        }
    }
}

static void readback_faults(unsigned serial)
{
    struct fixture f;
    setup(&f,serial+1);
    unsigned before = calls(&f);
    f.service.phase = serial == 1 ? SWEET_MONITOR_LOCKED : SWEET_MONITOR_ENTRY;
    rejected_read(&f.service,serial);
    f.service.phase = SWEET_MONITOR_BUSY;
    rejected_read(&f.service,serial);
    CHECK(calls(&f) == before);

    for (unsigned issue = 0; issue <= 12; ++issue) {
        setup(&f,serial+1);
        f.response = expected(serial);
        before = calls(&f);
        switch (issue) {
        case 0: f.service.hardware.read_protected = NULL; break;
        case 1: f.service.trusted.map.boot_epoch = 0; break;
        case 2: f.read_status = -1; break;
        case 3: f.read_status = 1; break;
        case 4: --f.response.serial; break;
        case 5: ++f.response.serial; break;
        case 6: ++f.response.plan.map.boot_epoch; break;
        case 7: f.response.guards ^= SWEET_RESET_FIXED; break;
        case 8: ++f.response.reset_entry; break;
        default: f.disturb = issue-8; break;
        }
        rejected_read(&f.service,serial);
        CHECK(f.service.phase == SWEET_MONITOR_POISONED);
        CHECK(f.installs == 1 && f.locks == (unsigned)(serial >= 2));
        CHECK(calls(&f) == before+(unsigned)(issue >= 2));
        before = calls(&f);
        f.disturb = 0;
        f.read_status = 0;
        f.response = expected(serial);
        rejected_read(&f.service,serial);
        struct sweet_seal_proof out;
        CHECK(!sweet_seal_request(&f.service,operation(serial+1),&layout,serial+1,&out));
        CHECK(calls(&f) == before && f.service.phase == SWEET_MONITOR_POISONED);
    }
}

int main(void)
{
    bounds_and_start();
    readback_cases();
    struct fixture f;
    setup(&f,5);
    for (unsigned next = 1; next <= 4; ++next) {
        phase_cases(next);
        readback_faults(next);
    }
    printf("%u protected policy assertions passed with synthetic evidence only\n",checks);
    return 0;
}
