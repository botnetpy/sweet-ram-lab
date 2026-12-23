/* Original SM7150 GICv3 and EL1 virtual timer diagnostic. */
#include "sweet_irq.h"

#define PPI_BIT (1u << SWEET_IRQ_TIMER_ID)
#define FRAME 0x20000u
#define SWEET_GIC_PRIVATE 0x10000u
#define DIST SWEET_IRQ_GICD_BASE
#define REDIST SWEET_IRQ_GICR_BASE
#define FRAMES (SWEET_IRQ_GICR_BYTES / FRAME)
#define PIDR2 0xffe8u
#define CTLR 0u
#define TYPER 8u
#define WAKER 0x14u
#define ENABLE (SWEET_GIC_PRIVATE + 0x100u)
#define DISABLE (SWEET_GIC_PRIVATE + 0x180u)
#define PENDING (SWEET_GIC_PRIVATE + 0x200u)
#define CLEAR_PENDING (SWEET_GIC_PRIVATE + 0x280u)
#define ACTIVE (SWEET_GIC_PRIVATE + 0x300u)
#define PRIORITIES (SWEET_GIC_PRIVATE + 0x410u)
#define PPI_CONFIG (SWEET_GIC_PRIVATE + 0xc04u)
#define TIMER_ENABLE 1u
#define TIMER_MASK 2u
#define TIMER_FIRED 4u
#define POLLS 256u

typedef struct sweet_irq_io IO;
typedef struct sweet_irq State;
_Static_assert(FRAMES == 8u && SWEET_IRQ_TIMER_ID == 19u, "board shape");
_Static_assert(PPI_CONFIG + 4u <= FRAME, "PPI register extent");

static int read_mmio(const IO *io, uintptr_t address, uint32_t *value)
{
    return io->read32(io->cookie, address, value) ? SWEET_IRQ_IO : SWEET_IRQ_OK;
}

static int read_cpu(const IO *io, enum sweet_irq_reg reg, uint64_t *value)
{
    return io->read_sys(io->cookie, reg, value) ? SWEET_IRQ_IO : SWEET_IRQ_OK;
}

static int fence(const IO *io)
{
    return io->barrier(io->cookie) ? SWEET_IRQ_IO : SWEET_IRQ_OK;
}

static int write_cpu(const IO *io, enum sweet_irq_reg reg, uint64_t value)
{
    if (io->write_sys(io->cookie, reg, value)) return SWEET_IRQ_IO;
    return fence(io);
}

static int valid_frame(uintptr_t f)
{
    return f >= REDIST && f < REDIST + SWEET_IRQ_GICR_BYTES &&
           (f - REDIST) % FRAME == 0u;
}

/* This is the sole path for GIC MMIO writes. Only the owning PPI's bit
 * can be written, never a distributor register or another CPU's state. */
static int write_bit(State *s, unsigned offset)
{
    const IO *io = s->io;
    if (!valid_frame(s->frame) ||
        (offset != ENABLE && offset != DISABLE && offset != CLEAR_PENDING))
        return SWEET_IRQ_INVALID;
    if (io->write32(io->cookie, s->frame + offset, PPI_BIT)) return SWEET_IRQ_IO;
    return fence(io);
}

static int drain(const IO *io, uintptr_t frame)
{
    uint32_t ctl;
    for (unsigned n = 0; n < POLLS; ++n) {
        if (read_mmio(io, frame + CTLR, &ctl)) return SWEET_IRQ_IO;
        if (!(ctl & (1u << 3))) return SWEET_IRQ_OK;
    }
    return SWEET_IRQ_TIMEOUT;
}

/* Require CPU0, EL1 and IRQ masked. This code never changes DAIF. */
static int owner(const IO *io)
{
    uint64_t el, daif, mpidr;
    if (!io || io->exclusive_nonsecure_timer_ppi != SWEET_IRQ_TIMER_ID)
        return SWEET_IRQ_INVALID;
    if (read_cpu(io, SWEET_CURRENT_EL, &el) || read_cpu(io, SWEET_DAIF, &daif) ||
        read_cpu(io, SWEET_MPIDR, &mpidr)) return SWEET_IRQ_IO;
    if (el != 4u || !(daif & 0x80u) || (mpidr & 0xff00ffffffULL))
        return SWEET_IRQ_PLATFORM;
    return SWEET_IRQ_OK;
}

/* TYPER is a static identification register. Read its two 32-bit halves.
 * Require all eight public CPU affinities exactly once. Do not probe past
 * an early Last flag or walk variable-length GICv4 frames. */
static int discover(const IO *io, uintptr_t *match)
{
    uint32_t id, ctl, seen = 0;
    if (read_mmio(io, DIST + PIDR2, &id) || read_mmio(io, DIST + CTLR, &ctl))
        return SWEET_IRQ_IO;
    if ((id & 0xf0u) != 0x30u || (ctl & 0x80000052u) != 0x12u)
        return SWEET_IRQ_PLATFORM; /* idle, two security states, ARE_NS and G1A */
    *match = 0;
    for (unsigned i = 0; i < FRAMES; ++i) {
        uintptr_t f = REDIST + i * FRAME;
        uint32_t lo, hi;
        if (read_mmio(io, f + PIDR2, &id) ||
            read_mmio(io, f + TYPER, &lo) || read_mmio(io, f + TYPER + 4u, &hi))
            return SWEET_IRQ_IO;
        if ((id & 0xf0u) != 0x30u || (lo & 2u) ||
            (!!(lo & 16u) != (i == FRAMES - 1u)) || (hi & ~0x700u))
            return SWEET_IRQ_PLATFORM;
        uint32_t bit = 1u << (hi >> 8);
        if (seen & bit) return SWEET_IRQ_PLATFORM;
        seen |= bit;
        if (!hi) *match = f;
    }
    return seen == 0xffu && valid_frame(*match) ? SWEET_IRQ_OK : SWEET_IRQ_PLATFORM;
}

static int ready(const IO *io, uintptr_t frame)
{
    uint64_t pfr, rate, sre, group1, ctl, pmr, vctl, pending;
    uint32_t wake, enabled, active, latched, priority, config;
    if (!valid_frame(frame)) return SWEET_IRQ_INVALID;
    if (read_cpu(io, SWEET_PFR0, &pfr) || read_cpu(io, SWEET_CNTFRQ, &rate))
        return SWEET_IRQ_IO;
    if (((pfr >> 24) & 15u) != 1u || rate != SWEET_IRQ_TIMER_HZ)
        return SWEET_IRQ_PLATFORM;
    if (read_cpu(io, SWEET_SRE, &sre)) return SWEET_IRQ_IO;
    if (!(sre & 1u)) return SWEET_IRQ_PLATFORM;
    if (read_cpu(io, SWEET_GROUP1, &group1) || read_cpu(io, SWEET_CTLR, &ctl) ||
        read_cpu(io, SWEET_PMR, &pmr) || read_cpu(io, SWEET_VCTL, &vctl) ||
        read_cpu(io, SWEET_HPPIR1, &pending)) return SWEET_IRQ_IO;
    if (!(group1 & 1u) || (ctl & 2u) || pmr > 255u || !pmr)
        return SWEET_IRQ_PLATFORM; /* combined EOI and deactivate only */
    if ((vctl & TIMER_ENABLE) || pending != 1023u) return SWEET_IRQ_BUSY;
    int rc = drain(io, frame);
    if (rc) return rc;
    if (read_mmio(io, frame + WAKER, &wake)) return SWEET_IRQ_IO;
    if (wake & 6u) return SWEET_IRQ_PLATFORM;
    if (read_mmio(io, frame + ENABLE, &enabled) || read_mmio(io, frame + ACTIVE, &active) ||
        read_mmio(io, frame + PENDING, &latched) ||
        read_mmio(io, frame + PRIORITIES, &priority) ||
        read_mmio(io, frame + PPI_CONFIG, &config)) return SWEET_IRQ_IO;
    if ((config & (1u << 7)) || (priority >> 24) >= pmr)
        return SWEET_IRQ_PLATFORM; /* awake, level-sensitive, deliverable */
    if ((enabled | active | latched) & PPI_BIT) return SWEET_IRQ_BUSY;
    return SWEET_IRQ_OK;
}

int sweet_irq_init(State *s, const IO *io)
{
    if (!s || !io || !io->read32 || !io->write32 || !io->read_sys ||
        !io->write_sys || !io->barrier) return SWEET_IRQ_INVALID;
    if (s->state != SWEET_IRQ_OFF) return SWEET_IRQ_STATE;
    int rc = owner(io);
    if (rc) return rc;
    uintptr_t frame;
    rc = discover(io, &frame);
    if (rc) return rc;
    rc = ready(io, frame);
    if (rc) return rc;
    s->io = io;
    s->frame = frame;
    s->state = SWEET_IRQ_IDLE;
    return SWEET_IRQ_OK;
}

/* Disarm before EOI. Every operation affects only the assigned timer or
 * its PPI. Continue cleanup on a callback error and invalidate the session. */
static int release(State *s)
{
    const IO *io = s->io;
    uint32_t status;
    uint64_t timer;
    if (!valid_frame(s->frame)) {
        s->state = SWEET_IRQ_FAILED;
        return SWEET_IRQ_FAULT;
    }
    int failed = write_cpu(io, SWEET_VCTL, 0u) != 0;
    if (write_bit(s, DISABLE)) failed = 1;
    if (drain(io, s->frame)) failed = 1;
    if (read_mmio(io, s->frame + ENABLE, &status) || (status & PPI_BIT)) failed = 1;
    if (read_mmio(io, s->frame + PENDING, &status)) failed = 1;
    else if ((status & PPI_BIT) && write_bit(s, CLEAR_PENDING)) failed = 1;
    if (read_cpu(io, SWEET_VCTL, &timer) || (timer & TIMER_ENABLE)) failed = 1;
    else if (write_cpu(io, SWEET_VCVAL, s->saved_compare)) failed = 1;
    if (write_cpu(io, SWEET_VCTL, s->saved_control)) failed = 1;
    if (read_cpu(io, SWEET_VCTL, &timer) || (timer & 3u) != s->saved_control) failed = 1;
    if (read_mmio(io, s->frame + PENDING, &status) || (status & PPI_BIT)) failed = 1;
    s->state = failed ? SWEET_IRQ_FAILED : SWEET_IRQ_IDLE;
    return failed ? SWEET_IRQ_FAULT : SWEET_IRQ_OK;
}

int sweet_irq_arm(State *s, uint32_t ticks)
{
    if (!s || !ticks || ticks > 0x7fffffffu) return SWEET_IRQ_INVALID;
    if (s->state != SWEET_IRQ_IDLE) return SWEET_IRQ_STATE;
    const IO *io = s->io;
    int rc = owner(io);
    if (rc) return rc;
    uintptr_t frame;
    rc = discover(io, &frame);
    if (rc) return rc;
    if (frame != s->frame) return SWEET_IRQ_PLATFORM;
    rc = ready(io, frame);
    if (rc) return rc;
    uint64_t flags;
    if (read_cpu(io, SWEET_VCVAL, &s->saved_compare) ||
        read_cpu(io, SWEET_VCTL, &flags)) return SWEET_IRQ_IO;
    if (flags & TIMER_ENABLE) return SWEET_IRQ_BUSY;
    s->saved_control = (uint32_t)(flags & TIMER_MASK);
    rc = write_bit(s, ENABLE);
    if (!rc) rc = drain(io, frame);
    uint32_t enabled = 0;
    if (!rc) rc = read_mmio(io, frame + ENABLE, &enabled);
    if (!rc && !(enabled & PPI_BIT)) rc = SWEET_IRQ_PLATFORM;
    if (!rc) rc = write_cpu(io, SWEET_VTVAL, ticks);
    if (!rc) rc = write_cpu(io, SWEET_VCTL, TIMER_ENABLE);
    if (!rc) rc = read_cpu(io, SWEET_VCTL, &flags);
    if (!rc && (flags & 3u) != TIMER_ENABLE) rc = SWEET_IRQ_PLATFORM;
    if (rc) return release(s) ? SWEET_IRQ_FAULT : rc;
    s->state = SWEET_IRQ_ARMED;
    return SWEET_IRQ_OK;
}

int sweet_irq_service(State *s)
{
    if (!s || s->state != SWEET_IRQ_ARMED) return SWEET_IRQ_STATE;
    const IO *io = s->io;
    int rc = owner(io);
    if (rc) return rc;
    uint64_t vctl, id;
    if (read_cpu(io, SWEET_VCTL, &vctl)) return SWEET_IRQ_IO;
    if ((vctl & 3u) != TIMER_ENABLE) return SWEET_IRQ_PLATFORM;
    if (!(vctl & TIMER_FIRED)) return SWEET_IRQ_AGAIN;
    if (read_cpu(io, SWEET_HPPIR1, &id)) return SWEET_IRQ_IO;
    if (id != SWEET_IRQ_TIMER_ID) return id == 1023u ? SWEET_IRQ_AGAIN : SWEET_IRQ_BUSY;
    if (read_cpu(io, SWEET_IAR1, &id)) return SWEET_IRQ_IO;
    if (id >= 1020u && id <= 1023u) return SWEET_IRQ_AGAIN;
    /* If another interrupt preempted the snapshot, it is now acknowledged.
     * Complete the claim once, report failure, and never count it as a tick. */
    int sync_error = fence(io);
    rc = release(s);
    if (id > 0xffffffu || write_cpu(io, SWEET_EOIR1, id) || sync_error || rc ||
        id != SWEET_IRQ_TIMER_ID) {
        s->state = SWEET_IRQ_FAILED;
        return SWEET_IRQ_FAULT;
    }
    return SWEET_IRQ_OK;
}

int sweet_irq_stop(State *s)
{
    if (!s || (s->state != SWEET_IRQ_IDLE && s->state != SWEET_IRQ_ARMED))
        return SWEET_IRQ_STATE;
    int rc = owner(s->io);
    if (rc) return rc;
    if (s->state == SWEET_IRQ_ARMED && release(s)) return SWEET_IRQ_FAULT;
    s->state = SWEET_IRQ_OFF;
    s->io = NULL;
    s->frame = 0;
    return SWEET_IRQ_OK;
}
