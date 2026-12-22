/* Kernel-side verifier. The three vendor functions must be strong imports.
 * Only a trusted transport that verifies provenance, freshness, phase,
 * boot identity and the exact authenticated kernel may supply them.
 * An independent secure service must maintain replay state. Each vendor
 * operation returns zero only on success. These are local C interfaces. */
#include "gate.h"
#include "seal.h"
extern int sweet_vendor_boot_plan(struct sweet_seal_plan *);
extern int sweet_vendor_request(enum sweet_monitor_op, const struct sweet_seal_plan *,
                                uint64_t);
extern int sweet_vendor_read_protected(uint64_t, struct sweet_seal_proof *);

/* Capture the verified plan once before XNU seals late-constant data.
 * Independent vendor replay state remains mandatory. The local phase is
 * a sequencing check only and stays writable when the plan is frozen. */
#if defined(__arm64__) || defined(ARM64_BOARD_CONFIG_SWEET)
#include <libkern/section_keywords.h>
#if defined(__BUILDING_XNU_LIBRARY__) || defined(SWEET_HOST_TEST)
#error SWEET target requires the kernel late-constant data section
#endif
static SECURITY_READ_ONLY_LATE(struct sweet_seal_plan) sweet_pinned_plan;
#else
static struct sweet_seal_plan sweet_pinned_plan;
#endif
enum { INITIAL = 0, ENTRY_CHECKED, LOCK_CHECKED, ROOT_CHECKED, IN_FLIGHT, REFUSED };
static unsigned sweet_progress;

static int verify(uint64_t serial, uint64_t entry, uint64_t base,
                  uint64_t bytes, uint64_t start, uint64_t end)
{
    struct sweet_seal_plan plan = {0};
    struct sweet_seal_proof proof = {0};
    unsigned expected = serial == 1 ? INITIAL :
        (serial == 2 ? ENTRY_CHECKED : LOCK_CHECKED);
    if (!__atomic_compare_exchange_n(&sweet_progress,&expected,IN_FLIGHT,0,
                                     __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) goto fail;
    if (sweet_vendor_boot_plan(&plan) ||
        __atomic_load_n(&sweet_progress,__ATOMIC_ACQUIRE) != IN_FLIGHT ||
        !sweet_seal_plan_valid(&plan)) goto fail;
    if (serial == 1) {
        if (entry != plan.map.vectors.start) goto fail;
    } else if (!sweet_seal_same(&sweet_pinned_plan,&plan)) goto fail;
    if (serial == 3 && (base != plan.map.bank.start ||
        bytes != plan.map.bank.end - plan.map.bank.start ||
        start != plan.map.root.start || end != plan.map.root.end)) goto fail;
    /* No hardware request until the address or range, session and plan
     * agree. The transport must copy the request synchronously and bind
     * each response to that operation. Never retry a partial transition. */
    const enum sweet_monitor_op op = serial == 1 ? SWEET_SET_ENTRY :
        (serial == 2 ? SWEET_LOCK : SWEET_READ_LOCK);
    struct sweet_seal_plan request = plan;
    if (sweet_vendor_request(op,&request,serial) ||
        __atomic_load_n(&sweet_progress,__ATOMIC_ACQUIRE) != IN_FLIGHT ||
        !sweet_seal_same(&plan,&request)) goto fail;
    if (sweet_vendor_read_protected(serial,&proof) ||
        __atomic_load_n(&sweet_progress,__ATOMIC_ACQUIRE) != IN_FLIGHT ||
        !sweet_seal_evidence(&plan,serial,&proof)) goto fail;
    if (serial == 1) sweet_pinned_plan = plan;
    expected = IN_FLIGHT;
    if (__atomic_compare_exchange_n(&sweet_progress,&expected,(unsigned)serial,0,
                                    __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return 1;
fail:
    __atomic_store_n(&sweet_progress,REFUSED,__ATOMIC_RELEASE);
    return 0;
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
