// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Interfaces to the existing PC-98 machine. Assists operate on one
// instruction (or one interruptible REP), never on an instruction loop.
#include "machine.h"
#include <stdatomic.h>
#include <i386c/ia32/instructions/data_trans.h>

extern uint32_t MEMCALL mem_string_loop(uint32_t, uint32_t, uint32_t, unsigned, uint32_t, BOOL);
extern unsigned gdc_vsync_cycles(unsigned, unsigned, unsigned);
extern unsigned rs_io_bus_clocks(void);

// P6-style selector saves and restores use a four-byte slot but
// touch just the low word. The unused half can be on a missing page.
// Select the SP width using the *old* SS, before a possible POP SS.
void rs_selector32(unsigned seg, bool pop)
{
    unsigned sw = CPU_STAT_SS32 ? 4 : 2;
    uint32_t sp = rs_get(RS_SP, sw);
    if (pop) {
        CPU_WORKCLOCK(5);
        CPU_SET_PREV_ESP();
        uint16_t selector = cpu_vmemoryread_w(RS_SS, sp);
        rs_put(RS_SP, sw, sp + 4);
        LOAD_SEGREG(seg, selector);
        CPU_CLEAR_PREV_ESP();
    } else {
        CPU_WORKCLOCK(3);
        sp = (sp - 4) & rs_mask(sw);
        cpu_vmemorywrite_w(RS_SS, sp, CPU_REGS_SREG(seg));
        rs_put(RS_SP, sw, sp);
    }
}

// Dispatch faulting segment loads at the architectural boundary. Using
// the same return value for decoded and split opcodes keeps SS loads
// out of the recursive single-step path in the instruction library.
static RSShadow load_segment(unsigned b)
{
    if (b == 0x17) {
        CPU_WORKCLOCK(5);
        CPU_SET_PREV_ESP();
        uint32_t value;
        if (CPU_INST_OP32) POP0_32(value);
        else POP0_16(value);
        LOAD_SEGREG(RS_SS, (uint16_t)value);
        CPU_CLEAR_PREV_ESP();
        return RS_AFTER_SS;
    }
    unsigned m = rs_octet(), seg = (m >> 3) & 7;
    if (seg >= RS_NO_SEG || (seg == RS_CS && !i386cpuid.allow_movCS)) {
        EXCEPTION(UD_EXCEPTION, 0);
    }
    CPU_WORKCLOCK((m >= 0xc0 ? 2 : 5));
    uint16_t selector;
    if (m >= 0xc0) selector = rs_get(m & 7, 2);
    else {
        uint32_t ea = rs_ea(m);
        selector = cpu_vmemoryread_w(CPU_INST_SEGREG_INDEX, ea);
    }
    LOAD_SEGREG(seg, selector);
    return seg == RS_SS ? RS_AFTER_SS : RS_NO_SHADOW;
}

// Group 1A (8F) and groups 11 (C6/C7) only admit /0 here. The RS
// profile does not advertise RTM or XOP. Check the extension before
// popping, fetching an immediate or calculating a memory address. A
// valid /0 also gets here on a split fetch or a non-RAM destination.
static void pop_or_mov(unsigned b)
{
    unsigned m = rs_octet();
    if (m & 0x38) { EXCEPTION(UD_EXCEPTION, 0); }
    if (b == 0x8f) {
        // These forms take the already fetched ModRM. The address of
        // a memory destination observes the incremented stack pointer.
        if (CPU_INST_OP32) POP_Ed_G5(m);
        else POP_Ew_G5(m);
        return;
    }
    unsigned w = b == 0xc6 ? 1 : CPU_INST_OP32 ? 4 : 2;
    uint32_t ea = m < 0xc0 ? rs_ea(m) : 0;
    if (((CPU_EIP - CPU_PREV_EIP) & rs_ip_mask(rs_defaults())) > 15 - w) {
        EXCEPTION(GP_EXCEPTION, 0);
    }
    CPU_WORKCLOCK((m >= 0xc0 ? 2 : 7));
    uint32_t value;
    if (w == 4) GET_PCDWORD(value);
    else if (w == 2) GET_PCWORD(value);
    else GET_PCBYTE(value);
    if (m >= 0xc0) rs_put(m & 7, w, value);
    else if (w == 4) cpu_vmemorywrite_d(CPU_INST_SEGREG_INDEX, ea, value);
    else if (w == 2) cpu_vmemorywrite_w(CPU_INST_SEGREG_INDEX, ea, (uint16_t)value);
    else cpu_vmemorywrite(CPU_INST_SEGREG_INDEX, ea, (uint8_t)value);
}

// BOUND's pair is one memory operand. A failing low comparison
// cannot suppress a segment or page fault on the upper bound.
static void bounds(void)
{
    unsigned m = rs_octet();
    if (m >= 0xc0) { EXCEPTION(UD_EXCEPTION, 0); }
    unsigned w = CPU_INST_OP32 ? 4 : 2;
    uint32_t address = rs_ea(m);
    unsigned seg = CPU_INST_SEGREG_INDEX;
    CPU_WORKCLOCK(13);
    uint32_t upper = rs_far_field(address + w);
    if (upper == address + w) rs_check_linear(seg, address, 2 * w, false, false);
    else {
        rs_check_linear(seg, address, w, false, false);
        rs_check_linear(seg, upper, w, false, false);
    }
    int32_t value = (int32_t)rs_sext(rs_get((m >> 3) & 7, w), w);
    int32_t low, high;
    if (w == 4) {
        low = (int32_t)cpu_vmemoryread_d(seg, address);
        high = (int32_t)cpu_vmemoryread_d(seg, upper);
    } else {
        low = (int16_t)cpu_vmemoryread_w(seg, address);
        high = (int16_t)cpu_vmemoryread_w(seg, upper);
    }
    if (value < low || value > high) { EXCEPTION(BR_EXCEPTION, 0); }
}

static RSShadow service(const RSOp *op, bool step)
{
    unsigned b = op->opcode;
    const bool restore = step && CPU_TRAP && (b == 0x9d || b == 0xcf);
    RSShadow after = RS_NO_SHADOW;
    rs_set_context(op, false);
    if (op->mode & RS_LOCK) atomic_thread_fence(memory_order_seq_cst);
    if (b != 0x0f && (op->mode & RS_LOCK) && rs_checked()) {
        rs_rmw(op, b);
    } else if ((b == 0x8f || b == 0xc6 || b == 0xc7) && rs_checked()) {
        pop_or_mov(b);
    } else if ((b & 0xfd) == 0x69 && rs_386()) {
        rs_386_imul(b);
    } else if (((b & 0xfe) == 0xc0 || (b & 0xfc) == 0xd0) && rs_386()) {
        rs_386_group2(b);
    } else if ((b == 0xf6 || b == 0xf7) && rs_386()) {
        rs_386_group3(b);
    } else if (((b & 0xfe) == 0xd4 || (b & 0xe7) == 0x27) && rs_386()) {
        rs_386_decimal(b);
    } else if ((b == 0x60 || b == 0x61) && rs_386() &&
               (!CPU_STAT_PM || (b == 0x61 && CPU_INST_OP32 && !CPU_STAT_SS32))) {
        rs_386_registers(b & 1);
    } else if (b == 0x61 && !CPU_STAT_PM && rs_modern()) {
        // The saved SP slot is not read, but it is part of the frame.
        // Even a wrapping 16-bit stack must fit each complete item.
        // Check the skipped slot without touching MMIO. POPA/D validate
        // the other seven before committing any general register.
        unsigned w = CPU_INST_OP32 ? 4 : 2;
        uint32_t slot = CPU_STAT_SS32 ? CPU_ESP + 3 * w : (uint16_t)(CPU_SP + 3 * w);
        if (!rs_real_span(RS_SS, slot, w)) { EXCEPTION(SS_EXCEPTION, 0); }
        insttable_1byte[CPU_INST_OP32][b]();
    } else if (b == 0x62 && rs_checked()) {
        bounds();
    } else if (b < 0x20 && b != 0x0f && (b & 6) == 6 && CPU_INST_OP32 && rs_checked()) {
        rs_selector32(b >> 3, b & 1);
        if (b == 0x17) after = RS_AFTER_SS;
    } else if (b == 0x17 || b == 0x8e) {
        after = load_segment(b);
    } else if ((b == 0xfa || b == 0xfb) && rs_can_set_if()) {
        CPU_WORKCLOCK(2);
        rs_set_if(b == 0xfb);
        if (b == 0xfb) after = RS_AFTER_STI;
    } else if (rs_is_port(b)) {
        rs_port(op, NULL, 0);
    } else if (rs_is_string(b)) {
        rs_string(b, step);
    } else if ((b == 0x0f && rs_checked()) || (b == 0xc4 && rs_modern())) {
        rs_extended(op);
    } else {
        insttable_1byte[CPU_INST_OP32][b]();
    }
    if (op->mode & RS_LOCK) atomic_thread_fence(memory_order_seq_cst);
    if (restore && !CPU_TRAP) CPU_STAT_BP_EVENT |= CPU_STAT_BP_EVENT_STEP;
    return after;
}

RSShadow rs_assist(const RSOp *op, bool step)
{
    // Select the upstream instruction helpers' _ADD_EIP mask before
    // fetching a ModRM, displacement or immediate. Never inherit it
    // across a vCPU switch, mode transition or restored state.
    CPU_EIPMASK = rs_sequential_mask(rs_defaults());
    CPU_EIP = (CPU_PREV_EIP + op->head) & CPU_EIPMASK;
    return service(op, step);
}

// first is a validated opcode byte or -1 for a pending bus read.
RSShadow rs_boundary(bool step, int first)
{
    unsigned defaults = rs_defaults();
    CPU_EIPMASK = rs_sequential_mask(defaults);
    RSOp op = { .mode = defaults, .seg = RS_NO_SEG };
    CPU_STATSAVE.cpu_inst = CPU_STATSAVE.cpu_inst_default;
    for (unsigned i = 0; i < 15; ++i) {
        unsigned b;
        if (!i && first >= 0) {
            b = (unsigned)first;
            _ADD_EIP(1);
        } else {
            GET_PCBYTE(b);
        }
        if (rs_prefix(&op, b, defaults)) {
            rs_set_context(&op, false);
            continue;
        }
        op.opcode = b;
        op.head = i + 1;
        return service(&op, step);
    }
    EXCEPTION(UD_EXCEPTION, 0);
    return RS_NO_SHADOW;
}

// Reuse the PC-98 device's own bound on a vertical-retrace wait. This is
// legal only for an exact, live IN / mask / Jcc loop with no port trap.
// The final IN still observes horizontal sync and the real device binding.
void rs_poll(const uint8_t *p, unsigned available, unsigned previous)
{
    if (CPU_TRAP || CPU_REMCLOCK <= 22 || CPU_EIP > CPU_STAT_CS_LIMIT) return;
    if (*p == 0xec || *p == 0xe4) {
        unsigned n = *p == 0xec ? 1 : 2;
        if (available < n + 4 || CPU_STAT_CS_LIMIT - CPU_EIP < n + 3 ||
            (CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL > CPU_STAT_IOPL))) return;
        unsigned port = n == 1 ? CPU_DX : p[1];
        const uint8_t *q = p + n;
        if ((port != 0x60 && port != 0xa0) || (q[0] != 0x24 && q[0] != 0xa8) ||
            q[1] != 0x20 || (q[2] & 0xfe) != 0x74) return;
        unsigned load = 0;
        if (q[3] != 252 - n) {
            // Re-establishing DX is idempotent only if this very MOV
            // was just run. A resumed IN may have a different DX.
            if (n != 1 || q[3] != 248 || previous != 3 || CPU_INST_OP32 ||
                p[-3] != 0xba || rs_read(p - 2, 2) != port) return;
            load = 2;
        }
        unsigned mask = (q[2] & 1) * 32;
        unsigned cycles = gdc_vsync_cycles(port, mask, 22 + load);
        if (!cycles && !load && available >= n + 6 &&
            CPU_STAT_CS_LIMIT - CPU_EIP >= n + 5 && q[4] == 0xe2 && q[5] == 250 - n) {
            // The opposite level can also be a loop: IN / TEST / Jcc
            // (not taken) / LOOP. Leave the terminal iteration and all
            // incomplete iterations to the ordinary interpreter.
            unsigned aw = CPU_INST_AS32 ? 4 : 2;
            unsigned count = rs_get(RS_CX, aw);
            if (count <= 1) return;
            mask ^= 32;
            cycles = gdc_vsync_cycles(port, mask, 25);
            if (!cycles) return;
            unsigned period = 25 + rs_io_bus_clocks();
            unsigned complete = cycles / period;
            if (complete >= count) complete = count - 1;
            cycles = period * complete;
            rs_put(RS_CX, aw, count - complete);
        }
        if (cycles) {
            CPU_WORKCLOCK((int)cycles);
            CPU_OV = 0;
            CPU_FLAGL = rs_szp(mask, 1);
        }
    } else if (!CPU_STAT_PM && available >= 3 && CPU_REMCLOCK > 88 &&
               ((*p & 0xfa) == 0xaa) &&
               p[1] == ((*p & 4) ? 0xe1 : 0xe2) && p[2] == 0xfd &&
               CPU_STAT_CS_LIMIT - CPU_EIP >= 2) {
        unsigned width = (*p & 1) ? (CPU_INST_OP32 ? 4 : 2) : 1;
        unsigned aw = CPU_INST_AS32 ? 4 : 2;
        unsigned count = rs_get(RS_CX, aw);
        if (count < 16) return;
        unsigned di = rs_get(RS_DI, aw);
        uint32_t end = rs_mask(aw);
        if (rs_checked() && end > CPU_STAT_SREG(RS_ES).u.seg.limit)
            end = CPU_STAT_SREG(RS_ES).u.seg.limit;
        if (di > end) return;
        unsigned n = (end - di) / width;
        if (n >= count) n = count - 1;
        n = mem_string_loop(CS_BASE + CPU_EIP, ES_BASE + di, n, width, CPU_EAX, *p & 4);
        rs_put(RS_CX, aw, count - n);
        rs_put(RS_DI, aw, di + n * width);
    }
}
