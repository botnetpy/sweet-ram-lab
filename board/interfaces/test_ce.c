/* Synthetic inputs for the SWEET source contract only. No provider or I/O. */
#include <CoreEntitlements/V2/API.h>

#define CHECK(expr) do { if (!(expr)) return 1 + (__LINE__ % 255); } while (0)
#define REJECT(expr) CHECK((expr) == SWEET_CE_REJECTED)
#define PARSED(expr) CHECK((expr) == SWEET_CE_STRUCTURE_ONLY)

static const uint8_t empty[] = {
    0xfa,0xde,0x71,0x72, 0,0,0,15, 0x70,5, 2,1,1, 0xb0,0
};
static const uint8_t sample[] = {
    0xfa,0xde,0x71,0x72, 0,0,0,39, 0x70,29, 2,1,1, 0xb0,24,
    0x30,6, 0x0c,1,'a', 1,1,0xff,
    0x30,6, 0x0c,1,'b', 1,1,0,
    0x30,6, 0x0c,1,'c', 2,1,1
};

static int invalidated(const CEContext_t *ctx)
{
    if (ctx->subject || ctx->generation || ctx->length || ctx->shape) return 0;
    for (size_t i = 0; i < sizeof(ctx->snapshot); ++i) {
        if (ctx->snapshot[i]) return 0;
    }
    return 1;
}

int main(void)
{
    const uint64_t owner = UINT64_C(0x100000017);
    const uint64_t epoch = UINT64_C(0x200000023);
    CEQuery_t keys = {CESelectDictValue("a"), CESelectDictValue("b"),
                      CESelectDictValue("c"), CESelectDictValue("d")};
    CEContext_t ctx;
    sweet_ce_clear(NULL);
    REJECT(sweet_ce_create(NULL,owner,epoch,sample,sizeof(sample)));
    REJECT(sweet_ce_create(&ctx,0,epoch,sample,sizeof(sample)));
    REJECT(sweet_ce_create(&ctx,owner,0,sample,sizeof(sample)));
    REJECT(sweet_ce_create(&ctx,owner,epoch,NULL,sizeof(sample)));
    REJECT(sweet_ce_create(&ctx,owner,epoch,sample,SIZE_MAX));
    CHECK(invalidated(&ctx));
    PARSED(sweet_ce_create(&ctx,owner,epoch,empty,sizeof(empty)));
    CHECK(ctx.shape == SWEET_CE_EMPTY_DICTIONARY);
    CHECK(sweet_ce_read_boolean(&ctx,owner,epoch,empty,sizeof(empty),keys,1) ==
          SWEET_CE_BOOL_ABSENT);

    uint8_t raw[sizeof(sample)+1];
    uint8_t *slot = raw+1;
    for (size_t i = 0; i < sizeof(sample); ++i) slot[i] = sample[i];
    PARSED(sweet_ce_create(&ctx,owner,epoch,slot,sizeof(sample)));
    CHECK(ctx.shape == SWEET_CE_NONEMPTY_DICTIONARY);
    const CEContext_t stored = ctx;
    sweet_ce_clear(&ctx);
    CHECK(invalidated(&ctx));
    REJECT(sweet_ce_revalidate(&ctx,owner,epoch,sample,sizeof(sample)));
    PARSED(sweet_ce_revalidate(&stored,owner,epoch,sample,sizeof(sample)));
    REJECT(sweet_ce_revalidate(NULL,owner,epoch,sample,sizeof(sample)));
    REJECT(sweet_ce_revalidate(&stored,owner,epoch,NULL,sizeof(sample)));
    REJECT(sweet_ce_revalidate(&stored,owner,epoch,stored.snapshot,sizeof(sample)));
    REJECT(sweet_ce_revalidate(&stored,(uint32_t)owner,epoch,sample,sizeof(sample)));
    REJECT(sweet_ce_revalidate(&stored,owner,(uint32_t)epoch,sample,sizeof(sample)));
    REJECT(sweet_ce_revalidate(&stored,owner,epoch,sample,SIZE_MAX));

#define READ(query, count) sweet_ce_read_boolean(&stored,owner,epoch,slot,sizeof(sample),query,count)
    CHECK(READ(keys,1) == SWEET_CE_BOOL_TRUE);
    CHECK(READ(keys+1,1) == SWEET_CE_BOOL_FALSE);
    REJECT(READ(keys+2,1));
    CHECK(READ(keys+3,1) == SWEET_CE_BOOL_ABSENT);
    REJECT(READ(NULL,1));
    REJECT(READ(keys,0));
    REJECT(READ(keys,2));
    REJECT(READ(keys,SIZE_MAX));
    CEQueryOperation_t bad = CESelectIndex(0);
    REJECT(READ(&bad,1));
    bad.opcode = CEDynamic(kCEOpSelectKey);
    REJECT(READ(&bad,1));
    bad = keys[0];
    bad.parameters.stringParameter.length = SIZE_MAX;
    REJECT(READ(&bad,1));
    bad.parameters.stringParameter.length = 0;
    REJECT(READ(&bad,1));
    bad.parameters.stringParameter.length = 1;
    bad.parameters.stringParameter.data[0] = '.';
    REJECT(READ(&bad,1));
    /* A different valid Boolean after the requested key must also fail. */
    slot[30] = 0xff;
    PARSED(sweet_entitlements_check(slot,sizeof(sample)));
    REJECT(READ(keys,1));
    slot[30] = 0;
    for (size_t i = 0; i < sizeof(sample); ++i) {
        slot[i] ^= 1;
        REJECT(READ(keys,1));
        slot[i] ^= 1;
        REJECT(sweet_ce_revalidate(&stored,owner,epoch,slot,i));
        REJECT(sweet_ce_create(&ctx,owner,epoch,slot,i));
        CHECK(invalidated(&ctx));
    }
    CHECK(READ(keys,1) == SWEET_CE_BOOL_TRUE);
    ctx = stored;
    ctx.shape = SWEET_CE_EMPTY_DICTIONARY;
    REJECT(sweet_ce_revalidate(&ctx,owner,epoch,slot,sizeof(sample)));
    ctx = stored;
    ctx.length = UINT32_MAX;
    REJECT(sweet_ce_revalidate(&ctx,owner,epoch,slot,sizeof(sample)));
    ctx = stored;
    slot[30] = 2;
    REJECT(sweet_ce_create(&ctx,owner,epoch,slot,sizeof(sample)));
    CHECK(invalidated(&ctx));

    /* One printable string makes a canonical blob at the snapshot limit. */
    uint8_t edge[257] = {
        0xfa,0xde,0x71,0x72, 0,0,1,0, 0x70,0x81,245, 2,1,1,
        0xb0,0x81,239, 0x30,0x81,236, 0x0c,1,'x', 0x0c,0x81,230
    };
    for (size_t i = 26; i < sizeof(edge); ++i) edge[i] = 'v';
    PARSED(sweet_ce_create(&ctx,owner,epoch,edge,256));
    PARSED(sweet_ce_revalidate(&ctx,owner,epoch,edge,256));
    edge[7]++; edge[10]++; edge[16]++; edge[19]++; edge[25]++;
    PARSED(sweet_entitlements_check(edge,257));
    REJECT(sweet_ce_create(&ctx,owner,epoch,edge,257));
    CHECK(invalidated(&ctx));
    return 0;
}
