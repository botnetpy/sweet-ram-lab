/* Local contract with an authenticated, synchronous platform driver.
 * No wire encoding or hardware function IDs are specified here. */
#ifndef SWEET_CLIENT_H
#define SWEET_CLIENT_H
#include "seal.h"
#include "pages.h"

enum sweet_action {
    SWEET_ACTIVATE = 1, SWEET_INSPECT, SWEET_ISOLATE, SWEET_INSPECT_DMA,
    SWEET_PLAN, SWEET_COMMAND, SWEET_PROOF, SWEET_PAGES, SWEET_INSPECT_PAGES
};
enum sweet_lifecycle { SWEET_FUSED_PRODUCTION = 1, SWEET_FUSED_DEVELOPMENT = 2 };
struct sweet_call {
    uint64_t ticket, epoch, serial, first, length, receipt;
    enum sweet_action action;
    unsigned operation, writable;
};
struct sweet_result {
    struct sweet_call echo;
    struct sweet_seal_proof state;
    uint64_t page_receipt;
    unsigned active, isolated, lifecycle, committed;
};

/* Required strong symbol. Return zero only AFTER authenticating the current
 * boot, kernel, origin, request and fresh result. The backend independently
 * enforces replay protection, boot policy, CPU ownership, page mappings
 * and readbacks. Serialize hardware transitions in protected state. Never
 * serialize these structs directly or trust a plan supplied by the caller.
 * The DMA exclusion must already be effective when the loader first uses
 * the bank and persist across every request. SWEET_ISOLATE binds the pmap
 * to the existing protection and must never open a DMA window. SWEET_PROOF
 * invokes a fresh hardware read of the last committed serial. It does not
 * reissue a command. Every exchange requires a distinct authenticated ticket.
 * Early calls must be synchronous without a heap, blocking or interrupts. */
extern int sweet_platform_exchange(const struct sweet_call *, struct sweet_result *);
int sweet_client_activate(void);
int sweet_client_fuse(unsigned *);
int sweet_vendor_dma_bootstrap(void);
int sweet_vendor_boot_plan(struct sweet_seal_plan *);
int sweet_vendor_request(enum sweet_monitor_op, const struct sweet_seal_plan *, uint64_t);
int sweet_vendor_read_protected(uint64_t, struct sweet_seal_proof *);
#endif
