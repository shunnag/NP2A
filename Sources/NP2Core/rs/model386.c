// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The optional 80386 preset. These observations come from Intel
// 80386EX real-mode recordings. Do not project them onto the RS CPU.
#include "machine.h"
#include "arith386.h"

// A 16-bit stack wraps between slots, not within one word/dword.
// On the 386, PUSHAD starts with DI at the lowest reserved offset.
// POPA restores the completed registers even when the next slot
// faults. Keep the architectural SP restartable in either direction.
void rs_386_registers(bool pop)
{
    unsigned w = CPU_INST_OP32 ? 4 : 2, sw = CPU_STAT_SS32 ? 4 : 2;
    uint32_t sp = rs_get(RS_SP, sw), bytes = w * 8;
    uint32_t first = pop ? sp : sp - bytes;
    uint32_t saved[8];
    CPU_WORKCLOCK((pop ? 19 : 17));
    CPU_SET_PREV_ESP();
    for (unsigned i = 0; i < 8; i++) {
        unsigned r = 7 - i;
        uint32_t offset = (first + i * w) & rs_mask(sw);
        if (pop) {
            uint32_t value = w == 4 ? cpu_vmemoryread_d(RS_SS, offset)
                                    : cpu_vmemoryread_w(RS_SS, offset);
            saved[r] = value;
            if (!CPU_STAT_PM && r != RS_SP) rs_put(r, w, value);
        } else if (w == 4) {
            cpu_vmemorywrite_d(RS_SS, offset, rs_get(r, w));
        } else {
            cpu_vmemorywrite_w(RS_SS, offset, (uint16_t)rs_get(r, w));
        }
    }
    if (pop) {
        // Stage protected-mode loads until all translations succeed.
        if (CPU_STAT_PM) {
            for (unsigned i = 0; i < 8; i++)
                if (i != RS_SP) rs_put(i, w, saved[i]);
        }
        if (w > sw) CPU_ESP = saved[RS_SP]; // only SP is replaced below
    }
    rs_put(RS_SP, sw, pop ? sp + bytes : first);
    CPU_CLEAR_PREV_ESP();
}

typedef struct {
    uint32_t src;
    unsigned count, width;
    bool right;
} Shift;

static uint32_t CPUCALL double_shift(uint32_t dst, void *arg)
{
    const Shift *s = arg;
    unsigned n = s->count, bits = 8 * s->width;
    if (!n) return dst;
    // For word counts 17..31 the 386 reuses the source for the
    // second half. Later CPUs feed back the original destination.
    if (n > bits) {
        dst = s->src;
        n -= bits;
    }
    uint32_t r, cf;
    if (s->right) {
        r = (dst >> n) | (s->src << (bits - n));
        cf = (dst >> (n - 1)) & 1;
    } else {
        r = (dst << n) | (s->src >> (bits - n));
        cf = (dst >> (bits - n)) & 1;
    }
    r &= rs_mask(s->width);
    CPU_FLAGL = (uint8_t)(rs_szp(r, s->width) | RS_AF | cf);
    // The recorded OF describes the last single shift. Only a
    // one-bit count gives a defined result across generations.
    CPU_OV = ((r >> (bits - 1)) ^ (s->right ? r >> (bits - 2) : cf)) & 1;
    return r;
}

static uint32_t operand(unsigned modrm, unsigned w)
{
    if (modrm >= 0xc0) return rs_get(modrm & 7, w);
    uint32_t addr = rs_ea(modrm);
    unsigned seg = CPU_INST_SEGREG_INDEX;
    return w == 1 ? cpu_vmemoryread(seg, addr) :
           w == 2 ? cpu_vmemoryread_w(seg, addr) : cpu_vmemoryread_d(seg, addr);
}

void rs_386_imul(unsigned opcode)
{
    unsigned m = rs_octet(), w = CPU_INST_OP32 ? 4 : 2, reg = (m >> 3) & 7;
    CPU_WORKCLOCK((m >= 0xc0 ? 21 : opcode == 0x0f ? 27 : 24));
    uint32_t b = operand(m, w);
    uint32_t a;
    if (opcode == 0x0f) a = rs_get(reg, w);
    else if (opcode == 0x6b) a = rs_sext(rs_octet(), 1);
    else {
        a = 0;
        for (unsigned i = 0; i < w; i++) a |= rs_octet() << (8 * i);
    }
    RSFlags f = {0};
    rs_put(reg, w, rs_imul_386(opcode, w, a, b, &f));
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
}

void rs_386_extended(unsigned sub)
{
    if ((sub & 0xf6) == 0xa4) {
        unsigned m = rs_octet(), w = CPU_INST_OP32 ? 4 : 2;
        uint32_t addr = m < 0xc0 ? rs_ea(m) : 0;
        unsigned count = sub & 1 ? CPU_CL : rs_octet();
        Shift shift = {rs_get((m >> 3) & 7, w), count & 31, w, (sub & 8) != 0};
        CPU_WORKCLOCK((m < 0xc0 ? 7 : 3));
        if (m >= 0xc0) rs_put(m & 7, w, double_shift(rs_get(m & 7, w), &shift));
        else if (w == 4) cpu_vmemory_RMW_d(CPU_INST_SEGREG_INDEX, addr, double_shift, &shift);
        else cpu_vmemory_RMW_w(CPU_INST_SEGREG_INDEX, addr, double_shift, &shift);
    } else if (sub == 0xaf) {
        rs_386_imul(0x0f);
    } else if (sub == 0xbc || sub == 0xbd) {
        unsigned m = rs_octet(), w = CPU_INST_OP32 ? 4 : 2;
        CPU_WORKCLOCK((m < 0xc0 ? 7 : 2));
        uint32_t v = operand(m, w);
        RSFlags f;
        unsigned bit = rs_scan_386(w, sub == 0xbd, v, &f);
        if (v) rs_put((m >> 3) & 7, w, bit);
        CPU_FLAGL = (uint8_t)f.low;
        CPU_OV = f.ov;
    } else if (sub == 0x01) {
        unsigned m = rs_octet(), group = (m >> 3) & 7;
        // No INVLPG or RDTSCP. Only SMSW and LMSW accept GPRs.
        if (group == 5 || group == 7 || (m >= 0xc0 && group != 4 && group != 6)) {
            EXCEPTION(UD_EXCEPTION, 0);
        }
        insttable_G7[group](m);
    } else {
        void (*fn)(void) = insttable_2byte[CPU_INST_OP32][sub];
        if (!fn) { EXCEPTION(UD_EXCEPTION, 0); return; }
        fn();
    }
}

bool rs_386_wide(unsigned w, unsigned group, uint32_t src, RSFlags *f)
{
    uint32_t lo = rs_get(RS_AX, w);
    if (group < 6) {
        uint64_t p = rs_product_386(w, group & 1, src, lo, f);
        rs_put(RS_AX, w, (uint32_t)p);
        if (w == 1) CPU_AH = (uint8_t)(p >> 8);
        else rs_put(RS_DX, w, (uint32_t)(p >> (8 * w)));
        return true;
    }
    uint32_t hi = w == 1 ? CPU_AH : rs_get(RS_DX, w);
    uint32_t quotient, remainder;
    if (!rs_divide_386(w, group & 1, hi, lo, src, &quotient, &remainder, f)) return false;
    rs_put(RS_AX, w, quotient);
    if (w == 1) CPU_AH = (uint8_t)remainder;
    else rs_put(RS_DX, w, remainder);
    return true;
}

// Faults, device operands and split instruction fetches must see
// the same arithmetic as a cached register instruction.
typedef struct {
    RSOp op;
    RSFlags flags;
} Rotation;

static uint32_t CPUCALL rotate(uint32_t dst, void *arg)
{
    Rotation *s = arg;
    return rs_shift(&s->op, dst, s->op.imm, &s->flags);
}

void rs_386_group2(unsigned opcode)
{
    unsigned m = rs_octet(), w = !(opcode & 1) ? 1 : CPU_INST_OP32 ? 4 : 2;
    uint32_t addr = m < 0xc0 ? rs_ea(m) : 0;
    bool single = (opcode & 0xfe) == 0xd0;
    unsigned n = single ? 1 : ((opcode & 2) ? CPU_CL : rs_octet()) & 31;
    Rotation s = {
        {.kind = RS_ROL + ((m >> 3) & 7), .opcode = opcode, .mode = RS_386, .width = w, .imm = n},
        {CPU_FLAGL, CPU_OV}
    };
    CPU_WORKCLOCK((single ? (m < 0xc0 ? 7 : 2) : (m < 0xc0 ? 8 : 5) + n));
    if (m >= 0xc0) rs_put(m & 7, w, rotate(rs_get(m & 7, w), &s));
    else if (w == 4) cpu_vmemory_RMW_d(CPU_INST_SEGREG_INDEX, addr, rotate, &s);
    else if (w == 2) cpu_vmemory_RMW_w(CPU_INST_SEGREG_INDEX, addr, rotate, &s);
    else cpu_vmemory_RMW_b(CPU_INST_SEGREG_INDEX, addr, rotate, &s);
    CPU_FLAGL = (uint8_t)s.flags.low;
    CPU_OV = s.flags.ov;
}

void rs_386_group3(unsigned opcode)
{
    unsigned m = rs_octet(), group = (m >> 3) & 7;
    unsigned w = opcode == 0xf6 ? 1 : CPU_INST_OP32 ? 4 : 2;
    if (group < 4) {
        (w == 1 ? insttable_G3Eb : w == 2 ? insttable_G3Ew : insttable_G3Ed)[group](m);
        return;
    }
    CPU_WORKCLOCK((group >= 6 ? (m < 0xc0 ? 25 : 17) :
                   (w == 1 ? 13 : 21) + (m < 0xc0 ? 3 : 0)));
    uint32_t src = operand(m, w);
    RSFlags flags = {CPU_FLAGL, CPU_OV};
    bool ok = rs_386_wide(w, group, src, &flags);
    CPU_FLAGL = (uint8_t)flags.low;
    CPU_OV = flags.ov;
    if (!ok) { EXCEPTION(DE_EXCEPTION, 0); }
}

void rs_386_decimal(unsigned opcode)
{
    RSFlags f = {CPU_FLAGL, CPU_OV};
    if (opcode == 0xd5) {
        CPU_WORKCLOCK(14);
        unsigned base = rs_octet();
        CPU_AX = (uint16_t)rs_alu(RS_ADD, 1, CPU_AL, (CPU_AH * base) & 255, &f);
    } else if (opcode != 0xd4) {
        CPU_WORKCLOCK(3);
        CPU_AX = rs_adjust_386(opcode, CPU_AX, &f);
    } else {
        CPU_WORKCLOCK(16);
        unsigned base = rs_octet(), a = CPU_AL;
        if (!base) {
            CPU_OV = 0;
            CPU_FLAGL = (uint8_t)rs_szp(a >> 1, 1);
            EXCEPTION(DE_EXCEPTION, 0);
            return;
        }
        CPU_AH = (uint8_t)(a / base);
        CPU_AL = (uint8_t)(a % base);
        f.ov = 0;
        f.low = rs_szp(CPU_AL, 1);
    }
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
}
