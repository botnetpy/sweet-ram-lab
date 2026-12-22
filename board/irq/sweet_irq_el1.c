/* AArch64-only adapters. Supply board-authorized MMIO callbacks separately.
 * Do not call before the kernel has established non-secure EL1 access.
 */
#include "sweet_irq.h"
#if defined(__aarch64__) || defined(__arm64__)
#define READ(reg) __asm__ volatile("mrs %0, " #reg : "=r"(v) :: "memory")
#define WRITE(reg) __asm__ volatile("msr " #reg ", %0" :: "r"(value) : "memory")

int sweet_irq_el1_read(void *cookie, enum sweet_irq_reg reg, uint64_t *result)
{
    (void)cookie;
    uint64_t v;
    if (!result) return SWEET_IRQ_INVALID;
    switch (reg) {
    case SWEET_CURRENT_EL: READ(CurrentEL); break;
    case SWEET_DAIF: READ(DAIF); break;
    case SWEET_MPIDR: READ(MPIDR_EL1); break;
    case SWEET_PFR0: READ(ID_AA64PFR0_EL1); break;
    case SWEET_SRE: READ(ICC_SRE_EL1); break;
    case SWEET_GROUP1: READ(ICC_IGRPEN1_EL1); break;
    case SWEET_CTLR: READ(ICC_CTLR_EL1); break;
    case SWEET_PMR: READ(ICC_PMR_EL1); break;
    case SWEET_HPPIR1: READ(ICC_HPPIR1_EL1); break;
    case SWEET_IAR1: READ(ICC_IAR1_EL1); break;
    case SWEET_CNTFRQ: READ(CNTFRQ_EL0); break;
    case SWEET_VCTL: READ(CNTV_CTL_EL0); break;
    case SWEET_VCVAL: READ(CNTV_CVAL_EL0); break;
    default: return SWEET_IRQ_INVALID;
    }
    *result = v;
    return SWEET_IRQ_OK;
}

int sweet_irq_el1_write(void *cookie, enum sweet_irq_reg reg, uint64_t value)
{
    (void)cookie;
    switch (reg) {
    case SWEET_EOIR1:
        if (value > 0xffffffu || (value >= 1020u && value <= 1023u)) return SWEET_IRQ_INVALID;
        WRITE(ICC_EOIR1_EL1);
        break;
    case SWEET_VCTL:
        if (value > 2u) return SWEET_IRQ_INVALID;
        WRITE(CNTV_CTL_EL0);
        break;
    case SWEET_VTVAL:
        if (!value || value > 0x7fffffffu) return SWEET_IRQ_INVALID;
        WRITE(CNTV_TVAL_EL0);
        break;
    case SWEET_VCVAL: WRITE(CNTV_CVAL_EL0); break;
    default: return SWEET_IRQ_INVALID;
    }
    return SWEET_IRQ_OK;
}

int sweet_irq_el1_barrier(void *cookie)
{
    (void)cookie;
    __asm__ volatile("dsb sy\n\tisb" ::: "memory");
    return SWEET_IRQ_OK;
}
#endif
