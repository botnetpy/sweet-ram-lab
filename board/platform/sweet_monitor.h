/* SWEET client-side reset-entry and protection policy. No firmware ABI. */
#ifndef SWEET_MONITOR_H
#define SWEET_MONITOR_H
#include <stdint.h>

enum sweet_monitor_status {
    SWEET_MONITOR_REJECTED = -1, SWEET_MONITOR_UNAVAILABLE = -2,
    SWEET_MONITOR_BAD_STATE = -3, SWEET_MONITOR_FAILED = -4,
    SWEET_MONITOR_CONFIRMED = 0
};

enum sweet_monitor_step {
    SWEET_MONITOR_NEW, SWEET_MONITOR_BUSY, SWEET_MONITOR_ENTRY,
    SWEET_MONITOR_LOCKED, SWEET_MONITOR_POISONED
};

struct sweet_range {
    uint64_t start, end; /* physical bytes, end exclusive */
};

struct sweet_monitor_map {
    struct sweet_range bank, text, vectors, reset_data, root, page_tables;
    uint64_t boot_epoch;
    uint32_t pa_bits;
};

enum sweet_monitor_op {
    SWEET_SET_ENTRY = 1, SWEET_LOCK = 2, SWEET_READ_LOCK = 3
};

/* Independent state readback from an authenticated platform service.
 * The service must bind this report to the exact verified map, this boot
 * and this request. Comparing integers here is not authentication. */
struct sweet_monitor_report {
    uint64_t epoch, sequence, entry;
    uint32_t hardware_locked, reset_entry_installed;
};
struct sweet_monitor_provider {
    void *context;
    int (*request)(void *, enum sweet_monitor_op,
                   const struct sweet_monitor_map *, uint64_t);
    int (*read_authenticated)(void *, const struct sweet_monitor_map *,
                              struct sweet_monitor_report *);
};

/* Initialize to zero. Serialized boot CPU only. Store this state and the
 * provider in protected memory. No caller-provided firmware addresses. */
struct sweet_monitor {
    struct sweet_monitor_map layout;
    const struct sweet_monitor_provider *provider;
    uint64_t sequence;
    enum sweet_monitor_step state;
};

int sweet_monitor_layout_ok(const struct sweet_monitor_map *);
enum sweet_monitor_status sweet_monitor_register(
    struct sweet_monitor *, const struct sweet_monitor_provider *,
    const struct sweet_monitor_map *, uint64_t);
enum sweet_monitor_status sweet_monitor_lock(struct sweet_monitor *);
enum sweet_monitor_status sweet_monitor_recheck(struct sweet_monitor *);
#endif
