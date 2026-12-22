/* XNU-side protection client. The transport must do actual authentication
 * and enforcement. A matching ticket or echoed field cannot establish trust.
 */
#include "client.h"

struct sweet_session {
    struct sweet_seal_plan plan;
    unsigned lifecycle;
};
#if defined(__arm64__) || defined(ARM64_BOARD_CONFIG_SWEET)
#include <libkern/section_keywords.h>
#if !defined(__arm64e__) || !__has_feature(ptrauth_calls)
#error SWEET protection client requires ARM64e
#endif
#if defined(__BUILDING_XNU_LIBRARY__) || defined(SWEET_HOST_TEST)
#error SWEET client requires the XNU late-constant section
#endif
static SECURITY_READ_ONLY_LATE(struct sweet_session) sweet_session_pin;
#elif defined(SWEET_HOST_TEST) && defined(__x86_64__)
static struct sweet_session sweet_session_pin;
#else
#error Unsupported protection client target
#endif

enum sweet_phase { COLD, OPENING, ACTIVE, ISOLATING, ISOLATED, REJECTED };
static unsigned phase;
static uint64_t last_ticket;

static int refuse(void)
{
    __atomic_store_n(&phase, REJECTED, __ATOMIC_RELEASE);
    return -1;
}

static int transit(unsigned old, unsigned next)
{
    return __atomic_compare_exchange_n(&phase, &old, next, 0,
                                       __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static int same_call(const struct sweet_call *a, const struct sweet_call *b)
{
    return a->ticket == b->ticket && a->action == b->action &&
           a->epoch == b->epoch && a->serial == b->serial &&
           a->operation == b->operation && a->first == b->first &&
           a->length == b->length && a->receipt == b->receipt &&
           a->writable == b->writable;
}

/* The caller supplies a fresh zeroed result. Keep a separate request
 * snapshot to detect even an in-place mutation by an adapter. */
static int exchange(struct sweet_call expected, struct sweet_result *result,
                    unsigned required)
{
    if (__atomic_load_n(&phase, __ATOMIC_ACQUIRE) != required) return refuse();
    expected.ticket = __atomic_add_fetch(&last_ticket, UINT64_C(1), __ATOMIC_RELAXED);
    if (!expected.ticket) return refuse();
    if (expected.action != SWEET_ACTIVATE)
        expected.epoch = sweet_session_pin.plan.map.boot_epoch;
    struct sweet_call sent = expected;
    if (sweet_platform_exchange(&sent, result) ||
        !same_call(&expected, &sent) || !same_call(&expected, &result->echo) ||
        result->active != 1 || result->committed != 1 || result->isolated != 1 ||
        (result->lifecycle != SWEET_FUSED_PRODUCTION &&
         result->lifecycle != SWEET_FUSED_DEVELOPMENT) ||
        !sweet_seal_plan_valid(&result->state.plan) ||
        __atomic_load_n(&phase, __ATOMIC_ACQUIRE) != required) return refuse();
    if (expected.action != SWEET_ACTIVATE &&
        (result->lifecycle != sweet_session_pin.lifecycle ||
         !sweet_seal_same(&sweet_session_pin.plan, &result->state.plan))) return refuse();
    return 0;
}

int sweet_client_activate(void)
{
    if (!transit(COLD, OPENING)) return refuse();
    struct sweet_result first = {0}, second = {0};
    if (exchange((struct sweet_call){ .action = SWEET_ACTIVATE }, &first, OPENING))
        return -1;
    sweet_session_pin.plan = first.state.plan;
    sweet_session_pin.lifecycle = first.lifecycle;
    if (exchange((struct sweet_call){ .action = SWEET_INSPECT }, &second, OPENING) ||
        !transit(OPENING, ACTIVE)) return refuse();
    return 0;
}

int sweet_vendor_dma_bootstrap(void)
{
    /* Secure firmware must have isolated the bank before launching XNU.
     * Reconfirm the existing isolation when the pmap claims the bank. */
    if (!transit(ACTIVE, ISOLATING)) return refuse();
    struct sweet_result applied = {0}, inspected = {0};
    if (exchange((struct sweet_call){ .action = SWEET_ISOLATE }, &applied, ISOLATING) ||
        exchange((struct sweet_call){ .action = SWEET_INSPECT_DMA }, &inspected, ISOLATING) ||
        !transit(ISOLATING, ISOLATED)) return refuse();
    return 0;
}

int sweet_client_fuse(unsigned *production)
{
    if (!production || __atomic_load_n(&phase, __ATOMIC_ACQUIRE) != ISOLATED)
        return refuse();
    if (sweet_session_pin.lifecycle != SWEET_FUSED_PRODUCTION &&
        sweet_session_pin.lifecycle != SWEET_FUSED_DEVELOPMENT) return refuse();
    *production = sweet_session_pin.lifecycle == SWEET_FUSED_PRODUCTION;
    return 0;
}

int sweet_vendor_boot_plan(struct sweet_seal_plan *out)
{
    if (!out) return refuse();
    *out = (struct sweet_seal_plan){0};
    struct sweet_result reply = {0};
    if (exchange((struct sweet_call){ .action = SWEET_PLAN }, &reply, ISOLATED)) return -1;
    *out = reply.state.plan;
    return 0;
}

static int attest(enum sweet_action action, uint64_t serial, struct sweet_seal_proof *out)
{
    if (serial < 1 || serial > 3) return refuse();
    struct sweet_result reply = {0};
    struct sweet_call call = { .action = action, .serial = serial,
        .operation = serial == 1 ? SWEET_SET_ENTRY :
                    (serial == 2 ? SWEET_LOCK : SWEET_READ_LOCK) };
    if (exchange(call, &reply, ISOLATED) ||
        !sweet_seal_evidence(&sweet_session_pin.plan, serial, &reply.state)) return refuse();
    if (out) *out = reply.state;
    return 0;
}

int sweet_vendor_request(enum sweet_monitor_op op, const struct sweet_seal_plan *plan,
                         uint64_t serial)
{
    if (__atomic_load_n(&phase, __ATOMIC_ACQUIRE) != ISOLATED ||
        serial != (uint64_t)op || !sweet_seal_same(&sweet_session_pin.plan, plan))
        return refuse();
    return attest(SWEET_COMMAND, serial, 0);
}

int sweet_vendor_read_protected(uint64_t serial, struct sweet_seal_proof *out)
{
    if (!out) return refuse();
    *out = (struct sweet_seal_proof){0};
    return attest(SWEET_PROOF, serial, out);
}

static int pages(enum sweet_page_op op, uint64_t first, uint64_t length,
                 unsigned writable, uint64_t receipt, uint64_t *created)
{
    if (!sweet_page_valid(op, first, length, writable) || (!created && !receipt))
        return refuse();
    struct sweet_result reply = {0};
    struct sweet_call call = { .action = created ? SWEET_PAGES : SWEET_INSPECT_PAGES,
        .operation = (unsigned)op, .first = first, .length = length,
        .writable = writable, .receipt = receipt };
    if (exchange(call, &reply, ISOLATED) || !reply.page_receipt ||
        (!created && reply.page_receipt != receipt)) return refuse();
    if (created) *created = reply.page_receipt;
    return 0;
}

int sweet_vendor_change_pages(enum sweet_page_op op, uint64_t first,
    uint64_t length, unsigned writable, uint64_t *receipt)
{
    if (!receipt) return refuse();
    *receipt = 0;
    return pages(op, first, length, writable, 0, receipt);
}

int sweet_vendor_check_pages(enum sweet_page_op op, uint64_t first,
    uint64_t length, unsigned writable, uint64_t receipt)
{
    return pages(op, first, length, writable, receipt, 0);
}
