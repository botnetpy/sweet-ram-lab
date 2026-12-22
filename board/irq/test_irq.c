/* Host-only register model. No real register adapter is linked into tests. */
#include "sweet_irq.h"

#define BIT (1u << 19)
#define BOOT_FRAME (0x17a60000u + 3u * 0x20000u)
#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

struct model {
    struct sweet_irq state;
    struct sweet_irq_io io;
    uint64_t sys[SWEET_VCVAL + 1];
    uint32_t dist, pid, wake, en, pending, active, priority, config;
    unsigned last, frames, illegal, writes, ack, eoi, drains, sync, eoi_before_quiet;
    unsigned stuck, ignore_enable, error_once, wrong_affinity, vlpi, io_error;
};

static int sim_read32(void *cookie, uintptr_t a, uint32_t *v)
{
    struct model *m = cookie;
    if (m->io_error) return -1;
    if (a == 0x17a0ffe8u) { *v = m->pid; return 0; }
    if (a == 0x17a00000u) { *v = m->dist; return 0; }
    if (a < 0x17a60000u || a >= 0x17b60000u || (a & 3u)) goto invalid;
    unsigned slot = (unsigned)(a - 0x17a60000u) / 0x20000u;
    unsigned offset = (unsigned)(a - 0x17a60000u) % 0x20000u;
    if (offset == 0xffe8u) { *v = m->pid; return 0; }
    if (offset == 8u) {
        ++m->frames;
        *v = (slot == m->last ? 16u : 0u) | (m->vlpi ? 2u : 0u);
        return 0;
    }
    if (offset == 12u) {
        *v = m->wrong_affinity ? 0u : ((slot ^ 3u) << 8);
        return 0;
    }
    if (a - offset != BOOT_FRAME) goto invalid;
    switch (offset) {
    case 0: ++m->drains; *v = m->stuck ? 8u : 0u; break;
    case 0x14: *v = m->wake; break;
    case 0x10100: *v = m->en; break;
    case 0x10200: *v = m->pending; break;
    case 0x10300: *v = m->active; break;
    case 0x10410: *v = m->priority; break;
    case 0x10c04: *v = m->config; break;
    default: goto invalid;
    }
    return 0;
invalid:
    ++m->illegal;
    return -1;
}

static int sim_write32(void *cookie, uintptr_t a, uint32_t val)
{
    struct model *m = cookie;
    ++m->writes;
    if (val != BIT) goto invalid;
    switch (a) {
    case BOOT_FRAME + 0x10100u:
        if (!m->ignore_enable) m->en |= BIT;
        break;
    case BOOT_FRAME + 0x10180u: m->en &= ~BIT; break;
    case BOOT_FRAME + 0x10280u: m->pending &= ~BIT; break;
    default: goto invalid;
    }
    return 0;
invalid:
    ++m->illegal;
    return -1;
}

static int sim_read(void *cookie, enum sweet_irq_reg reg, uint64_t *val)
{
    struct model *m = cookie;
    if ((unsigned)reg > SWEET_VCVAL || reg == SWEET_EOIR1 || reg == SWEET_VTVAL) {
        ++m->illegal;
        return -1;
    }
    if (reg == SWEET_IAR1) {
        ++m->ack;
        if (m->sys[reg] == 19u) {
            m->active |= BIT;
            m->pending &= ~BIT;
        }
    }
    *val = m->sys[reg];
    return 0;
}

static int sim_write(void *cookie, enum sweet_irq_reg reg, uint64_t val)
{
    struct model *m = cookie;
    ++m->writes;
    switch (reg) {
    case SWEET_VTVAL:
        if (m->error_once) { m->error_once = 0; return -1; }
        m->sys[SWEET_VCVAL] = 500u + val;
        break;
    case SWEET_VCVAL:
    case SWEET_VCTL:
        break;
    case SWEET_EOIR1:
        if (val != m->sys[SWEET_IAR1] || (val >= 1020u && val <= 1023u)) {
            ++m->illegal;
            return -1;
        }
        ++m->eoi;
        if ((m->en & BIT) || (m->sys[SWEET_VCTL] & 1u)) ++m->eoi_before_quiet;
        m->active &= ~BIT;
        m->sys[SWEET_HPPIR1] = 1023u;
        break;
    default: ++m->illegal; return -1;
    }
    m->sys[reg] = val;
    return 0;
}

static int sim_barrier(void *cookie)
{
    struct model *m = cookie;
    ++m->sync;
    return 0;
}

static void setup(struct model *m)
{
    volatile unsigned char *p = (volatile unsigned char *)m;
    for (size_t i = 0; i < sizeof(*m); i++) p[i] = 0;
    m->io.cookie = m;
    m->io.read32 = sim_read32;
    m->io.write32 = sim_write32;
    m->io.read_sys = sim_read;
    m->io.write_sys = sim_write;
    m->io.barrier = sim_barrier;
    m->io.exclusive_nonsecure_timer_ppi = 19;
    m->pid = 0x30;
    m->dist = 0x12;
    m->last = 7;
    m->en = 1u << 22;
    m->priority = 0x80000000u;
    m->sys[SWEET_CURRENT_EL] = 4;
    m->sys[SWEET_DAIF] = 0x3c0;
    m->sys[SWEET_MPIDR] = 0x80000000u;
    m->sys[SWEET_PFR0] = 1u << 24;
    m->sys[SWEET_CNTFRQ] = 19200000u;
    m->sys[SWEET_SRE] = 1;
    m->sys[SWEET_GROUP1] = 1;
    m->sys[SWEET_PMR] = 0xf0u;
    m->sys[SWEET_VCVAL] = 123456789u;
    m->sys[SWEET_VCTL] = 2;
    m->sys[SWEET_HPPIR1] = 1023u;
    m->sys[SWEET_IAR1] = 19;
}

static int clean(const struct model *m)
{
    return m->en == (1u << 22) && !m->illegal && !m->eoi_before_quiet &&
            m->sys[SWEET_VCVAL] == 123456789u && m->sys[SWEET_VCTL] == 2;
}

#define REJECT(change, reason) do { setup(&m); change; \
    CHECK(sweet_irq_init(s, &m.io) == (reason)); \
    CHECK(!m.illegal && !m.writes && s->state == SWEET_IRQ_OFF); } while (0)
#define ARM() do { setup(&m); CHECK(!sweet_irq_init(s, &m.io)); \
                   CHECK(!sweet_irq_arm(s, 19200)); } while (0)

int sweet_irq_tests(void);
int sweet_irq_tests(void)
{
    struct model m;
    struct sweet_irq *s = &m.state;
    REJECT(m.io.exclusive_nonsecure_timer_ppi = 0, SWEET_IRQ_INVALID);
    REJECT(m.io.read32 = NULL, SWEET_IRQ_INVALID);
    REJECT(m.io_error = 1, SWEET_IRQ_IO);
    REJECT(m.sys[SWEET_CURRENT_EL] = 8, SWEET_IRQ_PLATFORM);
    REJECT(m.sys[SWEET_DAIF] = 0, SWEET_IRQ_PLATFORM);
    REJECT(m.sys[SWEET_MPIDR] |= 0x100u, SWEET_IRQ_PLATFORM);
    REJECT(m.pid = 0x40, SWEET_IRQ_PLATFORM);
    REJECT(m.dist |= 0x40u, SWEET_IRQ_PLATFORM);
    REJECT(m.dist = 0, SWEET_IRQ_PLATFORM);
    REJECT(m.last = 4, SWEET_IRQ_PLATFORM);
    CHECK(m.frames == 5);
    REJECT(m.last = 12, SWEET_IRQ_PLATFORM);
    CHECK(m.frames == 8);
    REJECT(m.vlpi = 1, SWEET_IRQ_PLATFORM);
    REJECT(m.wrong_affinity = 1, SWEET_IRQ_PLATFORM);
    REJECT(m.wake = 6, SWEET_IRQ_PLATFORM);
    REJECT(m.priority = 0xf0000000u, SWEET_IRQ_PLATFORM);
    REJECT(m.config = 0x80u, SWEET_IRQ_PLATFORM);
    REJECT(m.sys[SWEET_PFR0] = 0, SWEET_IRQ_PLATFORM);
    REJECT(m.sys[SWEET_CNTFRQ] = 24000000u, SWEET_IRQ_PLATFORM);
    REJECT(m.sys[SWEET_SRE] = 0, SWEET_IRQ_PLATFORM);
    REJECT(m.sys[SWEET_GROUP1] = 0, SWEET_IRQ_PLATFORM);
    REJECT(m.sys[SWEET_CTLR] = 2, SWEET_IRQ_PLATFORM);
    REJECT(m.sys[SWEET_VCTL] = 1, SWEET_IRQ_BUSY);
    REJECT(m.sys[SWEET_HPPIR1] = 42, SWEET_IRQ_BUSY);
    REJECT(m.active = BIT, SWEET_IRQ_BUSY);
    REJECT(m.pending = BIT, SWEET_IRQ_BUSY);
    REJECT(m.en |= BIT, SWEET_IRQ_BUSY);
    REJECT(m.stuck = 1, SWEET_IRQ_TIMEOUT);
    CHECK(m.drains == 256);

    setup(&m);
    CHECK(sweet_irq_init(s, &m.io) == 0);
    CHECK(s->frame == BOOT_FRAME && !m.writes);
    CHECK(sweet_irq_init(s, &m.io) == SWEET_IRQ_STATE);
    CHECK(sweet_irq_arm(s, 0) == SWEET_IRQ_INVALID);
    CHECK(sweet_irq_arm(s, 0x80000000u) == SWEET_IRQ_INVALID);
    CHECK(!m.writes && sweet_irq_service(s) == SWEET_IRQ_STATE);
    CHECK(sweet_irq_arm(s, 19200) == 0);
    CHECK(m.sys[SWEET_VTVAL] == 19200 && m.sys[SWEET_VCTL] == 1);
    CHECK(m.en == ((1u << 22) | BIT));
    CHECK(sweet_irq_arm(s, 42) == SWEET_IRQ_STATE);
    CHECK(sweet_irq_service(s) == SWEET_IRQ_AGAIN);
    m.sys[SWEET_VCTL] = 5;
    m.sys[SWEET_HPPIR1] = 45;
    CHECK(sweet_irq_service(s) == SWEET_IRQ_BUSY && !m.ack);
    m.sys[SWEET_HPPIR1] = 19;
    m.pending = BIT;
    CHECK(sweet_irq_service(s) == 0 && m.ack == 1 && m.eoi == 1);
    CHECK(clean(&m) && !m.pending && !m.active && m.sync > 0);
    CHECK(sweet_irq_service(s) == SWEET_IRQ_STATE);
    CHECK(sweet_irq_arm(s, 1) == 0);
    m.pending = BIT;
    CHECK(sweet_irq_stop(s) == 0 && !m.pending && clean(&m));
    CHECK(sweet_irq_stop(s) == SWEET_IRQ_STATE);
    ARM();
    m.sys[SWEET_VCTL] = 5;
    m.sys[SWEET_HPPIR1] = 19;
    m.sys[SWEET_IAR1] = 1023;
    CHECK(sweet_irq_service(s) == SWEET_IRQ_AGAIN && !m.eoi);
    CHECK(!sweet_irq_stop(s) && clean(&m));
    ARM();
    m.sys[SWEET_VCTL] = 5;
    m.sys[SWEET_HPPIR1] = 19;
    m.sys[SWEET_IAR1] = 33;
    CHECK(sweet_irq_service(s) == SWEET_IRQ_FAULT && m.eoi == 1 && clean(&m));
    CHECK(s->state == SWEET_IRQ_FAILED);
    setup(&m);
    CHECK(!sweet_irq_init(s, &m.io));
    m.error_once = 1;
    CHECK(sweet_irq_arm(s, 1) == SWEET_IRQ_IO && clean(&m));
    m.ignore_enable = 1;
    CHECK(sweet_irq_arm(s, 2) == SWEET_IRQ_PLATFORM && clean(&m));
    ARM();
    m.stuck = 1;
    CHECK(sweet_irq_stop(s) == SWEET_IRQ_FAULT && s->state == SWEET_IRQ_FAILED);
    return 0;
}

int main(void)
{
    return sweet_irq_tests() != 0;
}
