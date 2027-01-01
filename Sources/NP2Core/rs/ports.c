// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The board owns the actual transaction, I/O bitmap, waits and events.
// RS owns instruction fetch, restart, registers and ordering of accesses.
#include "machine.h"
#include "runtime.h"
#include <i386c/ia32/cpu_io.h>
#include <io/iocore.h>

static inline void rs_port_out(unsigned w, unsigned port, uint32_t data)
{
    if (w == 1) cpu_out(port, (uint8_t)data);
    else if (w == 2) cpu_out_w(port, (uint16_t)data);
    else cpu_out_d(port, data);
}

static void io_string(unsigned b, unsigned w)
{
    bool output = !!(b & 2);
    unsigned aw = CPU_INST_AS32 ? 4 : 2;
    unsigned cursor = output ? RS_SI : RS_DI;
    bool repeat = !!CPU_INST_REPUSE;
    uint32_t left = repeat ? rs_get(RS_CX, aw) : 1;
    if (repeat) CPU_WORKCLOCK(5);
    while (left) {
        CPU_WORKCLOCK(output ? 14 : 12);
        uint32_t addr = rs_get(cursor, aw);
        if (output) {
            unsigned seg = DS_FIX;
            CPU_INST_SEGREG_INDEX = seg;
            uint32_t data = w == 1 ? cpu_vmemoryread(seg, addr) :
                            w == 2 ? cpu_vmemoryread_w(seg, addr) : cpu_vmemoryread_d(seg, addr);
            rs_port_out(w, CPU_DX, data);
        } else {
            // Fault before consuming a device byte. A split destination
            // must be writable on *both* pages before issuing the IN.
            uint32_t physical[2];
            unsigned first;
            if (w == 1) {
                cpu_vmemorywrite_prepare_b(RS_ES, addr, physical);
                cpu_vmemorywrite_commit_b(physical[0], cpu_in(CPU_DX));
            } else if (w == 2) {
                cpu_vmemorywrite_prepare_w(RS_ES, addr, physical, &first);
                cpu_vmemorywrite_commit_w(physical, first, cpu_in_w(CPU_DX));
            } else {
                cpu_vmemorywrite_prepare_d(RS_ES, addr, physical, &first);
                cpu_vmemorywrite_commit_d(physical, first, cpu_in_d(CPU_DX));
            }
        }
        rs_put(cursor, aw, (CPU_FLAG & D_FLAG) ? addr - w : addr + w);
        if (!repeat) return;
        rs_put(RS_CX, aw, --left);
        if (left && (CPU_TRAP || CPU_REMCLOCK <= 0)) {
            CPU_EFLAG |= RF_FLAG;
            CPU_EIP = CPU_PREV_EIP;
            return;
        }
    }
}

// The patterns below are five to eight bytes. Two overlapping words
// cover every byte without fetching outside the instruction window.
static inline uint64_t status_bytes(const uint8_t *p, unsigned size)
{
    return rs_read(p, 4) | (uint64_t)rs_read(p + size - 4, 4) << 32;
}

// Some drivers spin on a mask, optionally followed by CMP and a count
// limit. Keep every real IN, including the one that changes the mapping,
// raises an IRQ, patches code or consumes the slice. Only fold the tail
// if its bytes are still visible and enough clocks remain to begin Jcc.
static bool status_loop(const RSOp *op, const uint8_t *p, unsigned n)
{
    unsigned head = op->len;
    if (op->head != 1 || n < head + 4 || CPU_STAT_PM || CPU_TRAP || dmac.working ||
        CPU_STAT_BP || CPU_STAT_BP_EVENT || !rs_runtime.jit) return false;
    const uint8_t *tail = p + head;
    if (tail[0] != 0x24 && tail[0] != 0xa8 && tail[0] != 0x3c) return false;
    bool compare = tail[0] == 0x24 && tail[2] == 0x3c;
    unsigned size = head + (compare ? 6 : 4);
    if (n < size) return false;
    unsigned jump = p[size - 2];
    bool counted = (jump & 0xfe) == 0xe0;
    if (!counted && (jump & 0xfe) != 0x74) return false;
    unsigned mode = rs_defaults(), aw = mode & RS_AS32 ? 4 : 2;
    uint32_t pc = CPU_PREV_EIP, mask = rs_sequential_mask(mode);
    if (pc > CPU_STAT_CS_LIMIT || CPU_STAT_CS_LIMIT - pc < size - 1) return false;
    uint32_t end = pc + size - 1;
    uint32_t taken_pc = (end + 1 + (int8_t)p[size - 1]) & rs_ip_mask(mode);
    uint32_t limit = end > taken_pc ? end : taken_pc;
    if (limit > CPU_STAT_CS_LIMIT) return false;
    uint64_t original = status_bytes(p, size);
    bool store = tail[0] == 0x24, subtract = compare || tail[0] == 0x3c;
    unsigned operand = tail[0] == 0x3c ? 0xff : tail[1];
    unsigned target = tail[compare ? 3 : 1];
    unsigned cost = compare ? 5 : subtract ? 2 : 3;
    bool on_zero = counted ? (jump & 1) : !(jump & 1);
    uint32_t next = CPU_EIP, cs = CS_BASE;
    for (;;) {
        CPU_WORKCLOCK(12);
        CPU_AL = cpu_in(op->opcode == 0xec ? CPU_DX : op->imm);
        if (CPU_REMCLOCK <= (int)cost || CPU_EIP != next || CS_BASE != cs ||
            CPU_STAT_PM || CPU_TRAP || CPU_RESETREQ || dmac.working ||
            CPU_STAT_BP || CPU_STAT_BP_EVENT || rs_defaults() != mode ||
            CPU_STAT_CS_LIMIT < limit || rs_low_code(cs + pc) != p ||
            status_bytes(p, size) != original) return true;
        unsigned value = CPU_AL & operand;
        if (store) CPU_AL = (uint8_t)value;
        // Only the final TEST/AND/CMP flags can be observed. The
        // branch can begin in this slice and its target was checked.
        RSFlags f = {0};
        if (subtract) rs_alu(RS_CMP, 1, value, target, &f);
        else f.low = rs_szp(value, 1);
        CPU_FLAGL = (uint8_t)f.low;
        CPU_OV = f.ov;
        bool taken = !!(f.low & RS_ZF) == on_zero;
        if (counted) {
            uint32_t cx = rs_get(RS_CX, aw);
            rs_put(RS_CX, aw, cx - 1);
            taken &= cx != 1;
        }
        CPU_WORKCLOCK((int)cost + (counted ? (taken ? 8 : 4) : (taken ? 7 : 2)));
        rs_runtime.polls++;
        if (!taken || taken_pc != pc || CPU_REMCLOCK <= 0) {
            CPU_PREV_EIP = end - 1;
            CPU_EIP = taken ? taken_pc : (end + 1) & mask;
            return true;
        }
        // CPU_PREV_EIP and CPU_EIP already describe the next IN.
    }
}

void rs_port(const RSOp *op, const uint8_t *code, unsigned available)
{
    unsigned b = op->opcode;
    unsigned w = b & 1 ? (CPU_INST_OP32 ? 4 : 2) : 1;
    if ((b & 0xfc) == 0x6c) {
        io_string(b, w);
        return;
    }
    if (available && (b == 0xec || b == 0xe4) && status_loop(op, code, available)) return;
    CPU_WORKCLOCK((b & 2) ? 10 : 12);
    unsigned port = b & 8 ? CPU_DX : op->kind == RS_IO ? op->imm : rs_octet();
    if (b & 2) rs_port_out(w, port, CPU_EAX);
    else if (w == 1) CPU_AL = cpu_in(port);
    else if (w == 2) CPU_AX = cpu_in_w(port);
    else CPU_EAX = cpu_in_d(port);
}
