/* SM7150 one-shot IRQ diagnostic for a single non-secure boot CPU.
 * See README.md for integration requirements and source references.
 */
#ifndef SWEET_IRQ_H
#define SWEET_IRQ_H
#include <stdint.h>
#include <stddef.h>

#define SWEET_IRQ_GICD_BASE 0x17a00000u
#define SWEET_IRQ_GICD_BYTES 0x10000u
#define SWEET_IRQ_GICR_BASE 0x17a60000u
#define SWEET_IRQ_GICR_BYTES 0x100000u
#define SWEET_IRQ_TIMER_HZ 19200000u
#define SWEET_IRQ_TIMER_ID 19u

enum sweet_irq_status {
    SWEET_IRQ_OK = 0,
    SWEET_IRQ_INVALID = -1,
    SWEET_IRQ_STATE = -2,
    SWEET_IRQ_PLATFORM = -3,
    SWEET_IRQ_IO = -4,
    SWEET_IRQ_TIMEOUT = -5,
    SWEET_IRQ_BUSY = -6,
    SWEET_IRQ_AGAIN = -7,
    SWEET_IRQ_FAULT = -8
};

enum sweet_irq_reg {
    SWEET_CURRENT_EL, SWEET_DAIF, SWEET_MPIDR, SWEET_PFR0,
    SWEET_SRE, SWEET_GROUP1, SWEET_CTLR, SWEET_PMR,
    SWEET_HPPIR1, SWEET_IAR1, SWEET_EOIR1,
    SWEET_CNTFRQ, SWEET_VCTL, SWEET_VTVAL, SWEET_VCVAL
};

/* All callbacks return zero on success. read32/write32 receive physical
 * register addresses as identifiers. The caller maps the two MMIO windows
 * as Device memory and enforces permissions. No implicit physical casts.
 * The owner must verify this handoff explicitly, never infer it from RAZ.
 */
struct sweet_irq_io {
    void *cookie;
    int (*read32)(void *, uintptr_t, uint32_t *);
    int (*write32)(void *, uintptr_t, uint32_t);
    int (*read_sys)(void *, enum sweet_irq_reg, uint64_t *);
    int (*write_sys)(void *, enum sweet_irq_reg, uint64_t);
    int (*barrier)(void *);
    unsigned exclusive_nonsecure_timer_ppi;
};

enum sweet_irq_state {
    SWEET_IRQ_OFF, SWEET_IRQ_IDLE, SWEET_IRQ_ARMED, SWEET_IRQ_FAILED
};

/* Start with zero-initialized storage. Keep io immutable for the lifetime
 * of the instance. Only the owning boot CPU may use or modify this object. */
struct sweet_irq {
    const struct sweet_irq_io *io;
    uintptr_t frame;
    uint64_t saved_compare;
    uint32_t saved_control;
    enum sweet_irq_state state;
};

int sweet_irq_init(struct sweet_irq *, const struct sweet_irq_io *);
int sweet_irq_arm(struct sweet_irq *, uint32_t ticks);
int sweet_irq_service(struct sweet_irq *);
int sweet_irq_stop(struct sweet_irq *);

/* Optional AArch64 EL1 system-register adapters in sweet_irq_el1.c. */
int sweet_irq_el1_read(void *, enum sweet_irq_reg, uint64_t *);
int sweet_irq_el1_write(void *, enum sweet_irq_reg, uint64_t);
int sweet_irq_el1_barrier(void *);

#endif
