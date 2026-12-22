/* In-process synthetic backend for the Intel runner only. */
#if !defined(SWEET_HOST_TEST) || !defined(__x86_64__)
#error Exclude test transport from target builds
#endif
#include "client.h"
#include "gate.h"
#include <stdlib.h>
#include <stdio.h>
#define BASE UINT64_C(0x200000000)
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"client test line %d\n",__LINE__); abort(); } } while (0)
static const struct sweet_seal_plan plan = {
    .map = {
        .bank={BASE,BASE+0x8000000}, .text={BASE,BASE+0x200000},
        .vectors={BASE+0x1000,BASE+0x1800}, .reset_data={BASE+0x400000,BASE+0x404000},
        .page_tables={BASE+0x500000,BASE+0x580000}, .root={BASE+0x800000,BASE+0x1800000},
        .boot_epoch=UINT64_C(0x100000011), .pa_bits=40
    },
    .rodata={BASE+0x200000,BASE+0x300000}
};
static const enum sweet_action steps[] = {
    SWEET_ACTIVATE, SWEET_INSPECT, SWEET_ISOLATE, SWEET_INSPECT_DMA,
    SWEET_PLAN, SWEET_COMMAND, SWEET_PROOF, SWEET_PLAN, SWEET_COMMAND, SWEET_PROOF,
    SWEET_PLAN, SWEET_COMMAND, SWEET_PROOF, SWEET_PAGES, SWEET_INSPECT_PAGES
};
static unsigned calls, at, issue, lifecycle;
static struct sweet_result previous;

int sweet_platform_exchange(const struct sweet_call *c, struct sweet_result *r)
{
    CHECK(calls < sizeof(steps)/sizeof(*steps) && steps[calls] == c->action);
    ++calls;
    CHECK(c->ticket == calls && c->epoch == (calls == 1 ? 0 : plan.map.boot_epoch));
    if (c->action == SWEET_COMMAND || c->action == SWEET_PROOF)
        CHECK(c->operation == c->serial && c->serial == (calls-5)/3 + 1);
    if (c->action == SWEET_PAGES || c->action == SWEET_INSPECT_PAGES)
        CHECK(c->first == BASE && c->length == 16384 && c->writable == 1 &&
              c->operation == SWEET_CS_PROTECT &&
              c->receipt == (c->action == SWEET_PAGES ? 0 : UINT64_C(0xdeadbeef)));
    *r = (struct sweet_result){
        .echo=*c, .active=1, .isolated=calls >= 3, .committed=1, .lifecycle=lifecycle,
        .state={.plan=plan, .serial=c->serial, .reset_entry=plan.map.vectors.start,
                .guards=c->serial == 1 ? SWEET_RESET_FIXED : SWEET_ALL_GUARDS},
        .page_receipt=calls >= 14 ? UINT64_C(0xdeadbeef) : 0
    };
    if (calls == at) {
        switch (issue) {
        case 1: return -1;
        case 2: *r = (struct sweet_result){0}; break;
        case 3: *r = previous; break;
        case 4: ++r->echo.ticket; break;
        case 5: ++r->echo.epoch; break;
        case 6: ++r->echo.action; break;
        case 7: ++r->echo.serial; break;
        case 8: ++r->echo.operation; break;
        case 9: ++r->echo.first; break;
        case 10: ++r->echo.length; break;
        case 11: ++r->echo.writable; break;
        case 12: ++r->echo.receipt; break;
        case 13: r->lifecycle=0; break;
        case 14: r->committed=2; break;
        case 15: r->active=0; break;
        case 16: r->state.plan.map.boot_epoch=0; break;
        case 17: r->state.plan.rodata=r->state.plan.map.root; break;
        case 18: r->lifecycle=SWEET_FUSED_DEVELOPMENT; break;
        case 19: ++r->state.plan.map.boot_epoch; break;
        case 20: r->isolated=0; break;
        case 21: ++r->state.serial; break;
        case 22: r->state.guards ^= SWEET_RESET_FIXED; break;
        case 23: ++r->state.reset_entry; break;
        case 24: r->page_receipt=0; break;
        case 25: ++r->page_receipt; break;
        default: abort();
        }
    }
    previous=*r;
    return 0;
}

static int run(void)
{
    unsigned production=2;
    if (sweet_client_activate() || sweet_vendor_dma_bootstrap() ||
        !sweet_gate_entry(plan.map.vectors.start) || sweet_client_fuse(&production))
        return 0;
    CHECK(production == (lifecycle == SWEET_FUSED_PRODUCTION));
    return sweet_gate_lock() &&
        sweet_gate_root(plan.map.bank.start, plan.map.bank.end-plan.map.bank.start,
                        plan.map.root.start, plan.map.root.end) &&
        sweet_checked_pages(SWEET_CS_PROTECT, BASE, 16384, 1);
}

int main(int argc, char **argv)
{
    CHECK(argc == 3);
    at=(unsigned)atoi(argv[1]);
    issue=(unsigned)atoi(argv[2]);
    lifecycle=(!at && issue == 1) ? SWEET_FUSED_DEVELOPMENT : SWEET_FUSED_PRODUCTION;
    if (!at && issue == 2) {
        CHECK(sweet_vendor_dma_bootstrap() != 0 && !calls);
    } else if (!at && issue == 3) {
        uint64_t receipt=7;
        CHECK(sweet_vendor_change_pages(SWEET_CS_PROTECT,1,2,0,&receipt) && !receipt && !calls);
    } else {
        CHECK(run() == !at);
        CHECK(calls == (at ? at : 15));
    }
    unsigned before=calls;
    CHECK(sweet_client_activate() != 0 && calls == before);
    struct sweet_seal_plan bad=plan;
    CHECK(sweet_vendor_boot_plan(&bad) && !bad.map.boot_epoch && calls == before);
    return 0;
}
