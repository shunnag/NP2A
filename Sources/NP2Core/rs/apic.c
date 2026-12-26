// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// xAPIC register interface. Destinations are never unchecked array indices.
// One deterministic producer (the machine scheduler), no host atomics or
// host timers. IDs are fixed across reset, zero is the bootstrap CPU.
#include "apic.h"
#include <string.h>

enum { FIXED, LOWEST, SMI, RESERVED, NMI, INIT, STARTUP, EXTINT };
enum { TIMER, THERMAL, PERF, LINT0, LINT1, ERROR };
enum { LOGICAL = 1u << 11, ASSERTED = 1u << 14, REMOTE_IRR = 1u << 14,
       SEND_ILLEGAL = 1u << 5, RECEIVE_ILLEGAL = 1u << 6, BAD_REGISTER = 1u << 7 };

static void reset_local(RSLocal *c, unsigned id)
{
    *c = (RSLocal){.state = id ? RS_WAIT_SIPI : RS_ONLINE,
                   .base = RS_LAPIC_BASE | RS_APIC_ENABLE | (id ? 0 : RS_BSP),
                   .dfr = UINT32_MAX, .svr = 0xff};
    for (unsigned i = 0; i < 6; ++i) c->lvt[i] = RS_MASKED;
    // PC-98 starts in virtual wire mode, even with multiple CPUs fitted.
    if (!id) c->lvt[LINT0] = EXTINT << 8;
}

bool rs_fabric_init(RSFabric *f, unsigned count)
{
    if (!rs_valid_count(count)) return false;
    memset(f, 0, sizeof(*f));
    f->count = count;
    f->io_id = RS_IO_ID;
    for (unsigned i = 0; i < count; ++i) reset_local(&f->cpu[i], i);
    for (unsigned i = 0; i < RS_PINS; ++i) f->route[i][0] = RS_MASKED;
    return true;
}

static bool enabled(const RSLocal *c)
{
    return (c->base & RS_APIC_ENABLE) && (c->svr & RS_SW_ENABLE);
}

bool rs_lapic_pic(const RSFabric *f)
{
    const RSLocal *bsp = &f->cpu[0];
    return !enabled(bsp) || (bsp->lvt[LINT0] & (RS_MASKED | 0x700)) == (EXTINT << 8);
}

static int top(const uint32_t bits[8])
{
#if defined(__aarch64__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    // Keep the APIC register layout. Look at adjacent bitmap words in
    // one load, without requiring 64-bit alignment or changing aliasing.
    uint64_t pair[4];
    memcpy(pair, bits, sizeof(pair));
    if (!(pair[0] | pair[1] | pair[2] | pair[3])) return -1;
    for (int i = 3; i >= 0; --i)
        if (pair[i]) return i * 64 + 63 - __builtin_clzll(pair[i]);
#else
    for (int i = 7; i >= 0; --i)
        if (bits[i]) return i * 32 + 31 - __builtin_clz(bits[i]);
#endif
    return -1;
}

static uint32_t priority(const RSLocal *c)
{
    int active = top(c->isr);
    return (int)c->tpr >= active || ((int)c->tpr >> 4) == (active >> 4)
         ? c->tpr : (unsigned)active & 0xf0u;
}

static bool enqueue(RSLocal *c, unsigned vector, bool level)
{
    if (!enabled(c) || c->state != RS_ONLINE) return false;
    if (vector < 16) { c->error |= RECEIVE_ILLEGAL; return false; }
    unsigned n = vector >> 5;
    uint32_t mask = 1u << (vector & 31);
    c->irr[n] |= mask;
    if (level) c->tmr[n] |= mask;
    else if (!(c->isr[n] & mask)) c->tmr[n] &= ~mask;
    return true;
}

bool rs_lapic_pending(const RSLocal *c, bool interrupts_enabled)
{
    if (c->state != RS_ONLINE) return false;
    if (c->nmi) return true;
    if (!interrupts_enabled || !enabled(c)) return false;
    int v = top(c->irr);
    return v >= 16 && (v >> 4) > (int)(priority(c) >> 4);
}

int rs_lapic_ack(RSFabric *f, unsigned id, bool interrupts_enabled)
{
    if (id >= f->count) return -1;
    RSLocal *c = &f->cpu[id];
    if (c->state != RS_ONLINE) return -1;
    if (c->nmi) { c->nmi = 0; return 2; }
    if (!interrupts_enabled || !enabled(c)) return -1;
    int v = top(c->irr);
    if (v < 16 || (v >> 4) <= (int)(priority(c) >> 4)) return -1;
    uint32_t bit = 1u << (v & 31);
    c->irr[v >> 5] &= ~bit;
    c->isr[v >> 5] |= bit;
    return v;
}

static bool matches(const RSLocal *c, unsigned id, unsigned destination, bool logical)
{
    if (destination == 0xff) return true;
    if (!logical) return id == destination;
    unsigned address = c->ldr >> 24;
    if ((c->dfr >> 28) == 15) return (address & destination) != 0;
    return (address & 0xf0) == (destination & 0xf0) && (address & destination & 15);
}

// Returns the mask of actual recipients, used to track level EOIs.
static unsigned deliver(RSFabric *f, unsigned sender, uint32_t low, unsigned dest, bool io)
{
    unsigned mode = (low >> 8) & 7, vector = low & 255;
    unsigned shorthand = io ? 0 : (low >> 18) & 3;
    unsigned recipients = 0, best = RS_CPUS, threshold = 256;
    if (mode == INIT && (low & RS_LEVEL) && !(low & ASSERTED)) return 0;
    if (mode <= LOWEST && vector < 16) {
        if (!io) f->cpu[sender].error |= SEND_ILLEGAL;
        return 0;
    }
    for (unsigned j = 0; j < f->count; ++j) {
        unsigned i = (f->last + 1 + j) & (f->count - 1);
        RSLocal *c = &f->cpu[i];
        if (!(c->base & RS_APIC_ENABLE) ||
            (shorthand == 1 && sender != i) || (shorthand == 3 && sender == i) ||
            (!shorthand && !matches(c, i, dest, (low & LOGICAL) != 0))) continue;
        switch (mode) {
        case INIT:
            if (!io && i && i != sender) {
                reset_local(c, i);
                for (unsigned pin = 0; pin < RS_PINS; ++pin) f->pending[pin] &= ~(1u << i);
            }
            break;
        case STARTUP:
            // A duplicate SIPI cannot restart an already running CPU.
            if (!io && i && c->state == RS_WAIT_SIPI) {
                c->vector = vector;
                c->state = RS_STARTING;
            }
            break;
        case NMI:
            if (c->state == RS_ONLINE) c->nmi = 1;
            break;
        case FIXED:
            if (enqueue(c, vector, io && (low & RS_LEVEL))) recipients |= 1u << i;
            break;
        case LOWEST:
            if (c->state == RS_ONLINE && enabled(c) && priority(c) < threshold) {
                threshold = priority(c);
                best = i;
            }
            break;
        }
    }
    if (best < f->count && enqueue(&f->cpu[best], vector, io && (low & RS_LEVEL))) {
        recipients = 1u << best;
        f->last = best;
    }
    return recipients;
}

static void route_pin(RSFabric *f, unsigned pin)
{
    uint32_t low = f->route[pin][0];
    if ((low & RS_MASKED) || f->pending[pin]) return;
    unsigned sent = deliver(f, 0, low, f->route[pin][1] >> 24, true);
    if (low & RS_LEVEL) f->pending[pin] = sent;
}

void rs_ioapic_line(RSFabric *f, unsigned irq, bool raised)
{
    if (irq >= RS_PINS || !f->count) return;
    if (raised) {
        f->lines |= 1u << irq;
        // pic_setirq reports each edge, even for a line with no separate
        // deassert notification (such as the PC-98 interval timer).
        route_pin(f, irq);
    } else f->lines &= ~(1u << irq);
}

static void end_interrupt(RSFabric *f, unsigned id)
{
    RSLocal *c = &f->cpu[id];
    int v = top(c->isr);
    if (v < 0) return;
    unsigned n = (unsigned)v >> 5;
    uint32_t bit = 1u << (v & 31);
    c->isr[n] &= ~bit;
    if (!(c->tmr[n] & bit)) return;
    c->tmr[n] &= ~bit;
    for (unsigned pin = 0; pin < RS_PINS; ++pin) {
        uint32_t low = f->route[pin][0];
        if (!(f->pending[pin] & (1u << id)) || (low & 255) != (unsigned)v) continue;
        f->pending[pin] &= ~(1u << id);
        if ((low & RS_LEVEL) && (f->lines & (1u << pin))) route_pin(f, pin);
    }
}

uint32_t rs_lapic_read(const RSFabric *f, unsigned id, unsigned offset)
{
    if (id >= f->count || offset >= 4096 || offset % 16) return 0;
    const RSLocal *c = &f->cpu[id];
    unsigned n = offset >> 4;
    if (n >= 0x10 && n < 0x18) return c->isr[n - 0x10];
    if (n >= 0x18 && n < 0x20) return c->tmr[n - 0x18];
    if (n >= 0x20 && n < 0x28) return c->irr[n - 0x20];
    if (n >= 0x32 && n <= 0x37) return c->lvt[n - 0x32];
    switch (n) {
    case 0x02: return id << 24;
    case 0x03: return 0x00050014; // six LVT entries, integrated APIC
    case 0x08: return c->tpr;
    case 0x0a: return priority(c);
    case 0x0d: return c->ldr;
    case 0x0e: return c->dfr;
    case 0x0f: return c->svr;
    case 0x28: return c->esr;
    case 0x30: return c->icr;
    case 0x31: return c->target;
    case 0x38: return c->initial;
    case 0x39: return c->current;
    case 0x3e: return c->divider;
    default: return 0;
    }
}

void rs_lapic_write(RSFabric *f, unsigned id, unsigned offset, uint32_t value)
{
    if (id >= f->count || offset >= 4096 || offset % 16) return;
    RSLocal *c = &f->cpu[id];
    unsigned n = offset >> 4;
    if (n >= 0x32 && n <= 0x37) {
        c->lvt[n - 0x32] = (value & (n == 0x32 ? 0x300ffu : 0x1a7ffu)) |
                           (enabled(c) ? 0 : RS_MASKED);
        return;
    }
    switch (n) {
    case 0x02: break; // fixed IDs
    case 0x08: c->tpr = value & 0xff; break;
    case 0x0b: end_interrupt(f, id); break;
    case 0x0d: c->ldr = value & 0xff000000u; break;
    case 0x0e: c->dfr = value | 0x0fffffffu; break;
    case 0x0f:
        c->svr = value & 0x3ff;
        if (!enabled(c))
            for (unsigned i = 0; i < 6; ++i) c->lvt[i] |= RS_MASKED;
        break;
    case 0x28: c->esr = c->error; c->error = 0; break;
    case 0x30:
        c->icr = value & 0xccfff; // delivery status is idle after this call
        deliver(f, id, c->icr, c->target >> 24, false);
        break;
    case 0x31: c->target = value & 0xff000000u; break;
    case 0x38: c->current = c->initial = value; c->phase = 0; break;
    case 0x3e: c->divider = value & 11; c->phase = 0; break;
    default: c->error |= BAD_REGISTER; break;
    }
}

static unsigned timer_shift(const RSLocal *c)
{
    unsigned index = ((c->divider >> 1) & 4) | (c->divider & 3);
    return (index + 1) & 7;
}

uint64_t rs_local_deadline(const RSLocal *c)
{
    if (!c->current || c->state != RS_ONLINE) return UINT64_MAX;
    uint64_t period = (uint64_t)c->current << timer_shift(c);
    return period > c->phase ? period - c->phase : 0;
}

void rs_local_tick(RSLocal *c, uint32_t clocks)
{
    if (!c->current || c->state != RS_ONLINE) return;
    unsigned shift = timer_shift(c);
    uint64_t elapsed = (uint64_t)c->phase + clocks;
    c->phase = (uint32_t)elapsed & ((1u << shift) - 1);
    uint64_t ticks = elapsed >> shift;
    if (ticks < c->current) { c->current -= (uint32_t)ticks; return; }
    uint32_t timer = c->lvt[TIMER];
    if (!(timer & RS_MASKED)) enqueue(c, timer & 255, false);
    // A pending vector coalesces even when several periods elapsed.
    uint64_t extra = ticks - c->current;
    c->current = timer & RS_PERIODIC && c->initial
               ? c->initial - (uint32_t)(extra % c->initial) : 0;
}

void rs_lapic_tick(RSFabric *f, uint32_t clocks)
{
    for (unsigned id = 0; id < f->count; ++id) rs_local_tick(&f->cpu[id], clocks);
}

uint32_t rs_ioapic_read(const RSFabric *f, unsigned offset)
{
    if (offset == 0) return f->select;
    if (offset != 0x10) return 0;
    unsigned sel = f->select;
    if (!sel || sel == 2) return (uint32_t)f->io_id << 24;
    if (sel == 1) return ((RS_PINS - 1) << 16) | 0x11;
    if (sel < 16 || sel >= 16 + RS_PINS * 2) return 0;
    unsigned pin = (sel - 16) >> 1;
    return f->route[pin][sel & 1] | ((!(sel & 1) && f->pending[pin]) ? REMOTE_IRR : 0);
}

void rs_ioapic_write(RSFabric *f, unsigned offset, uint32_t value)
{
    if (offset == 0) { f->select = value & 0xff; return; }
    if (offset != 0x10) return;
    unsigned sel = f->select;
    if (!sel) f->io_id = (value >> 24) & 15;
    if (sel < 16 || sel >= 16 + RS_PINS * 2) return;
    unsigned pin = (sel - 16) >> 1;
    if (sel & 1) f->route[pin][1] = value & 0xff000000u;
    else {
        if ((value ^ f->route[pin][0]) & (RS_LEVEL | 255)) f->pending[pin] = 0;
        f->route[pin][0] = value & 0x1afffu;
        if ((value & RS_LEVEL) && (f->lines & (1u << pin))) route_pin(f, pin);
    }
}
