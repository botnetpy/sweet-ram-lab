/* Synthetic register transcript. No hardware access or firmware emulation. */
#if !defined(SWEET_CHANNEL_TEST) || !defined(__x86_64__)
#error Intel host tests only
#endif
#include <stdlib.h>
#include <stdio.h>
#include "exchange.c"

#define CHECK(c) do { if (!(c)) {fprintf(stderr,"register test failed at %d\n",__LINE__);abort();} } while(0)
static unsigned step, fault_at, fault_word, cases;
static uint64_t fixture[33];
static const struct sweet_call valid = { 123,44,2,0,0,0,SWEET_PROOF,2,0 };

static struct response send_regs(uint32_t op, uint64_t ticket, uint64_t slot, uint64_t value)
{
    ++step;
    struct response r = {0,ticket,slot,value};
    if (step == 1) {
        CHECK(op == 0x8600ff01u && !ticket && !slot && !value);
        r = (struct response){0x5a4d6853,0xa64634bd,0x744e3497,0xf98cca0a};
    } else {
        CHECK(ticket == fixture[0]);
        if (step == 2) CHECK(op == 0xc6005110u && slot == 9 && value == 1);
        else if (step <= 11)
            CHECK(op == 0xc6005111u && slot == step-3 && value == fixture[slot]);
        else if (step == 12) CHECK(op == 0xc6005112u && slot == 33 && value == 1);
        else if (step <= 45) {
            CHECK(op == 0xc6005113u && slot == step-13 && !value);
            r.value = fixture[slot];
        } else CHECK(step == 46 && op == 0xc6005114u && slot == 33 && value == 1);
    }
    if (step == fault_at) {
        switch (fault_word) {
        case 0: r.status=UINT64_MAX; break;
        case 1: r.ticket ^= 1; break;
        case 2: r.slot ^= 1; break;
        case 3: r.value ^= UINT64_C(1)<<48; break;
        default: abort();
        }
    }
    return r;
}

static void run(struct sweet_call c, unsigned at, unsigned word, unsigned expect)
{
    const uint64_t b=UINT64_C(0x200000000);
    const uint64_t v[33]={
        c.ticket,c.epoch,c.serial,c.first,c.length,c.receipt,c.action,c.operation,c.writable,
        b,b+0x8000000,b,b+0x200000,b+0x1000,b+0x1800,b+0x400000,b+0x404000,
        b+0x800000,b+0x1800000,b+0x500000,b+0x580000,b+0x200000,b+0x300000,
        44,40,c.serial,b+0x1000,255,c.action >= SWEET_PAGES ? 29 : 0,1,1,1,1
    };
    __builtin_memcpy(fixture,v,sizeof(v));
    step=0;
    fault_at=at;
    fault_word=word;
    struct sweet_result result={.active=77};
    int status=sweet_platform_exchange(&c,&result);
    CHECK((status==0)==expect);
    if (expect) {
        CHECK(step==46 && result.active==1 && result.state.plan.map.bank.start==b);
        CHECK(result.state.plan.rodata.end==b+0x300000 && result.echo.ticket==c.ticket);
        CHECK(result.page_receipt==v[28] && result.state.plan.map.root.end==b+0x1800000);
    } else {
        CHECK(!result.active && !result.committed && !result.state.plan.map.boot_epoch);
        if (at && (word<3 || at<13 || at>45)) CHECK(step==at);
    }
    ++cases;
}
int main(void)
{
    CHECK(!valid_request(NULL));
    CHECK(sweet_platform_exchange(&valid,NULL));
    for (unsigned at=1; at<=46; ++at) {
        for(unsigned field=0; field<4; ++field) {
            /* Generic variable range words are checked by the independent
             * client layout gate after framing. Test framing here. */
            if (field==3 && ((at>=22 && at<=35 && at!=26))) continue;
            run(valid,at,field,0);
        }
    }
    for (unsigned action=1; action<=9; ++action) {
        struct sweet_call c=valid;
        c.action=(enum sweet_action)action;
        if (action == SWEET_ACTIVATE) c.epoch=0;
        if (action != SWEET_COMMAND && action != SWEET_PROOF) {
            c.serial=0; c.operation=0;
        }
        if (action>=SWEET_PAGES) {
            c.first=UINT64_C(0x200000000);
            c.length=16384; c.operation=SWEET_CS_PROTECT;
            if (action==SWEET_INSPECT_PAGES) c.receipt=29;
        }
        run(c,0,0,1);
        if (action==SWEET_INSPECT_PAGES) { c.receipt=30; run(c,0,0,0); }
        c.ticket=0;
        run(c,0,0,0);
        CHECK(!step);
    }
    struct sweet_call c=valid;
    c.action=(enum sweet_action)10; run(c,0,0,0); CHECK(!step);
    c=valid; c.first=3; run(c,0,0,0); CHECK(!step);
    c=valid; c.operation=1; run(c,0,0,0); CHECK(!step);
    printf("SWEET register channel passed %u synthetic framing cases. No firmware execution.\n",cases);
    return 0;
}
