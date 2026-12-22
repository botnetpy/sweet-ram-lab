/* Protected-side policy for an independently provisioned boot.
 * Local C API only. No wire ABI, device key, address or firmware ID. */
#ifndef SWEET_SEAL_H
#define SWEET_SEAL_H
#include "sweet_monitor.h"

struct sweet_seal_plan {
    struct sweet_monitor_map map;
    struct sweet_range rodata;
};

enum sweet_guard {
    SWEET_RESET_FIXED = 1u, SWEET_TEXT_RX = 2u, SWEET_DATA_RO_XN = 4u,
    SWEET_TABLES_MEDIATED = 8u, SWEET_ROOT_RO_XN = 16u,
    SWEET_DMA_EXCLUDED = 32u, SWEET_NO_WRITE_ALIAS = 64u,
    SWEET_POLICY_FROZEN = 128u, SWEET_ALL_GUARDS = 255u
};

/* The hardware service must authenticate the complete evidence and bind
 * the request to this boot and sequence before making it available. */
struct sweet_seal_proof {
    struct sweet_seal_plan plan;
    uint64_t serial, reset_entry;
    uint32_t guards;
};

struct sweet_seal_device {
    void *context;
    int (*install_reset)(void *, const struct sweet_seal_plan *, uint64_t);
    int (*lock)(void *, const struct sweet_seal_plan *, uint64_t);
    /* Independently authenticate a fresh hardware observation on EVERY
     * invocation, including repeated reads of the same command serial.
     * The protected transport must bind each observation to its own
     * transaction. The command serial alone cannot establish freshness. */
    int (*read_protected)(void *, uint64_t, struct sweet_seal_proof *);
};
struct sweet_seal {
    struct sweet_seal_plan trusted;
    struct sweet_seal_device hardware;
    uint64_t serial;
    enum sweet_monitor_step phase;
    unsigned initialized;
};

int sweet_seal_plan_valid(const struct sweet_seal_plan *plan);
int sweet_seal_same(const struct sweet_seal_plan *, const struct sweet_seal_plan *);
int sweet_seal_evidence(const struct sweet_seal_plan *trusted, uint64_t serial,
                        const struct sweet_seal_proof *proof);
/* Service lives in private protected memory. Zero it once before start.
 * Only secure boot supplies 'trusted' and 'device'. Never use client data.
 * Callers serialize requests. Return 1 only for conclusive success. */
int sweet_seal_start(struct sweet_seal *service, const struct sweet_seal_plan *trusted,
                     const struct sweet_seal_device *device);
int sweet_seal_request(struct sweet_seal *service, enum sweet_monitor_op op,
                       const struct sweet_seal_plan *request, uint64_t serial,
                       struct sweet_seal_proof *out);
/* Reinspect the last committed command. No install, lock or serial advance.
 * Any inconclusive observation permanently closes this service instance. */
int sweet_seal_readback(struct sweet_seal *service, uint64_t serial,
                        struct sweet_seal_proof *out);
#endif
