/* Client for the isolated, boot-authenticated SWEET monitor contract.
 * Every transfer is register-only. No shared mailbox, file or memory
 * mapped device. The UID check routes calls and does NOT attest hardware.
 * Requires the dedicated EL2 implementation and authenticated boot chain.
 */
#include "../monitor/client.h"
struct response { uint64_t status, ticket, slot, value; };
enum {
    GET_UID = 0x8600ff01u,
    BEGIN = 0xc6005110u, PUT, COMMIT, GET, FINISH,
    NIN = 9, NOUT = 9 + 14 + 2 + 3 + 1 + 4
};
#if defined(SWEET_CHANNEL_TEST) && defined(__x86_64__)
static struct response send_regs(uint32_t, uint64_t, uint64_t, uint64_t);
#elif defined(__arm64e__) && __has_feature(ptrauth_calls) && !defined(SWEET_CHANNEL_TEST)
static struct response send_regs(uint32_t op, uint64_t ticket, uint64_t slot, uint64_t value)
{
    register uint64_t a __asm__("x0") = op;
    register uint64_t b __asm__("x1") = ticket;
    register uint64_t c __asm__("x2") = slot;
    register uint64_t d __asm__("x3") = value;
    /* v1 contract preserves all other GPRs. HVC provides the transition
     * into a previously authenticated, immutable higher privilege level. */
    __asm__ volatile("dsb sy\n\thvc #0\n\tisb"
                     : "+r"(a), "+r"(b), "+r"(c), "+r"(d) :: "cc","memory");
    return (struct response){a,b,c,d};
}
#else
#error Unrecognized monitor channel build
#endif

static int checked(uint32_t op, uint64_t ticket, uint64_t slot,
                   uint64_t value, uint64_t *readback)
{
    struct response r = send_regs(op, ticket, slot, value);
    if (r.status || r.ticket != ticket || r.slot != slot) return 0;
    if (readback) *readback = r.value;
    else if (r.value != value) return 0;
    return 1;
}

static int valid_request(const struct sweet_call *q)
{
    if (!q || !q->ticket || (q->action == SWEET_ACTIVATE) != (q->epoch == 0)) return 0;
    if (q->action == SWEET_PAGES || q->action == SWEET_INSPECT_PAGES) {
        return !q->serial && (q->action == SWEET_PAGES) == (q->receipt == 0) &&
            sweet_page_valid((enum sweet_page_op)q->operation,q->first,q->length,q->writable);
    }
    if (q->first || q->length || q->receipt || q->writable) return 0;
    if (q->action == SWEET_COMMAND || q->action == SWEET_PROOF)
        return q->serial && q->serial <= 3 && q->serial == q->operation;
    return q->action >= SWEET_ACTIVATE && q->action <= SWEET_PLAN &&
        !q->serial && !q->operation;
}

/* Field encoding avoids untrusted lengths, padding, endian conversions,
 * pointer arguments and implicit copies of architecture-specific structs.
 * Boot client.c checks the returned plan and evidence separately. */
int sweet_platform_exchange(const struct sweet_call *q, struct sweet_result *out)
{
    if (!out) return -1;
    *out = (struct sweet_result){0};
    if (!valid_request(q)) return -1;
    struct response id = send_regs(GET_UID,0,0,0);
    if (id.status != UINT32_C(0x5a4d6853) || id.ticket != UINT32_C(0xa64634bd) ||
        id.slot != UINT32_C(0x744e3497) || id.value != UINT32_C(0xf98cca0a)) return -1;
    const uint64_t t = q->ticket;
    const uint64_t in[NIN] = {t, q->epoch, q->serial, q->first, q->length,
                              q->receipt, q->action, q->operation, q->writable};
    uint64_t v[NOUT];
    if (!checked(BEGIN,t,NIN,1,0)) return -1;
    for (unsigned i=0; i<NIN; ++i)
        if (!checked(PUT,t,i,in[i],0)) return -1;
    if (!checked(COMMIT,t,NOUT,1,0)) return -1;
    for (unsigned i=0; i<NOUT; ++i)
        if (!checked(GET,t,i,0,&v[i])) return -1;
    if (!checked(FINISH,t,NOUT,1,0)) return -1;
    for (unsigned i=0; i<NIN; ++i) if (in[i] != v[i]) return -1;
    if (!v[23] || (q->epoch && q->epoch != v[23]) ||
        v[24] != 40 || v[27] > UINT32_MAX || v[29] != 1 || v[30] != 1 ||
        (v[31] != SWEET_FUSED_PRODUCTION && v[31] != SWEET_FUSED_DEVELOPMENT) ||
        v[32] != 1) return -1;
    if (q->action == SWEET_PAGES || q->action == SWEET_INSPECT_PAGES) {
        if (!v[28] || (q->receipt && v[28] != q->receipt)) return -1;
    } else if (v[28]) return -1;
    if ((q->action == SWEET_COMMAND || q->action == SWEET_PROOF) &&
        (v[25] != q->serial || v[26] != v[13] ||
         v[27] != (q->serial == 1 ? SWEET_RESET_FIXED : SWEET_ALL_GUARDS))) return -1;
    *out = (struct sweet_result){
        .echo = {v[0],v[1],v[2],v[3],v[4],v[5],(enum sweet_action)v[6],
                 (unsigned)v[7],(unsigned)v[8]},
        .state = {
            .plan = {
                .map = {
                    .bank={v[9],v[10]}, .text={v[11],v[12]},
                    .vectors={v[13],v[14]}, .reset_data={v[15],v[16]},
                    .root={v[17],v[18]}, .page_tables={v[19],v[20]},
                    .boot_epoch=v[23], .pa_bits=(uint32_t)v[24]
                }, .rodata={v[21],v[22]}
            }, .serial=v[25], .reset_entry=v[26], .guards=(uint32_t)v[27]
        },
        .page_receipt=v[28], .active=(unsigned)v[29], .isolated=(unsigned)v[30],
        .lifecycle=(unsigned)v[31], .committed=(unsigned)v[32]
    };
    return 0;
}
