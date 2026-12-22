/* Trusted-side core. Compile separately from XNU and all host fixtures.
 * The caller copies and authenticates a request before entry. State and
 * results are distinct protected objects, never normal-world pointers. */
#include "seal.h"

int sweet_seal_start(struct sweet_seal *s, const struct sweet_seal_plan *trusted,
                     const struct sweet_seal_device *hw)
{
    if (!s || s->initialized || s->serial || s->phase != SWEET_MONITOR_NEW ||
        !hw || !hw->install_reset || !hw->lock || !hw->read_protected ||
        !sweet_seal_plan_valid(trusted)) return 0;
    s->trusted = *trusted;
    s->hardware = *hw;
    s->initialized = 1;
    return 1;
}

int sweet_seal_request(struct sweet_seal *s, enum sweet_monitor_op op,
                       const struct sweet_seal_plan *request, uint64_t serial,
                       struct sweet_seal_proof *out)
{
    if (!out) return 0;
    *out = (struct sweet_seal_proof){0};
    if (!s || s->initialized != 1 || s->serial == UINT64_MAX ||
        serial != s->serial+1 || !sweet_seal_plan_valid(&s->trusted) ||
        !sweet_seal_same(&s->trusted,request)) return 0;
    if (serial == 1) {
        if (op != SWEET_SET_ENTRY || s->phase != SWEET_MONITOR_NEW) return 0;
    } else if (serial == 2) {
        if (op != SWEET_LOCK || s->phase != SWEET_MONITOR_ENTRY) return 0;
    } else if (op != SWEET_READ_LOCK || s->phase != SWEET_MONITOR_LOCKED) return 0;

    /* Only the private boot plan is passed to hardware. Successful API
     * return codes alone never authorize a transition. Do not retry a
     * partial transaction, as the hardware may already have committed. */
    struct sweet_seal_device hw = s->hardware;
    struct sweet_seal_proof observed = {0};
    s->phase = SWEET_MONITOR_BUSY;
    s->serial = serial;
    if (!hw.install_reset || !hw.lock || !hw.read_protected ||
        (op == SWEET_SET_ENTRY && hw.install_reset(hw.context,&s->trusted,serial)) ||
        (op == SWEET_LOCK && hw.lock(hw.context,&s->trusted,serial)) ||
        hw.read_protected(hw.context,serial,&observed) ||
        s->phase != SWEET_MONITOR_BUSY || s->serial != serial ||
        !sweet_seal_evidence(&s->trusted,serial,&observed)) {
        s->phase = SWEET_MONITOR_POISONED;
        return 0;
    }
    s->phase = serial == 1 ? SWEET_MONITOR_ENTRY : SWEET_MONITOR_LOCKED;
    *out = observed;
    return 1;
}

int sweet_seal_readback(struct sweet_seal *s, uint64_t serial,
                        struct sweet_seal_proof *out)
{
    if (!out) return 0;
    *out = (struct sweet_seal_proof){0};
    if (!s || s->initialized != 1 || !serial || serial != s->serial) return 0;
    const enum sweet_monitor_step committed =
        serial == 1 ? SWEET_MONITOR_ENTRY : SWEET_MONITOR_LOCKED;
    if (s->phase != committed) return 0;

    /* The command already committed. Only the protected reader may
     * supply new evidence. Do not reuse the command's observation. */
    const struct sweet_seal_plan plan = s->trusted;
    const struct sweet_seal_device hw = s->hardware;
    struct sweet_seal_proof observed = {0};
    s->phase = SWEET_MONITOR_BUSY;
    if (!sweet_seal_plan_valid(&plan) || !hw.read_protected ||
        hw.read_protected(hw.context,serial,&observed) ||
        s->initialized != 1 || s->phase != SWEET_MONITOR_BUSY ||
        s->serial != serial || !sweet_seal_same(&plan,&s->trusted) ||
        !sweet_seal_evidence(&plan,serial,&observed)) {
        s->phase = SWEET_MONITOR_POISONED;
        return 0;
    }
    s->phase = committed;
    *out = observed;
    return 1;
}
