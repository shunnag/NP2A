// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Register-only x87 paths. Keep SoftFloat's extended exponent, precision
// control and directed rounding even on machines where long double = double.
#include "machine.h"
#include "runtime.h"
#include "rs_fpu.h"
#include <i386c/ia32/instructions/fpu/fp.h>

#if defined(SUPPORT_FPU_SOFTFLOAT3) && defined(USE_FPU)

// SoftFloat keeps a working environment outside the x86 register
// bank. Rebind on every switch, including AP -> boot CPU. The sticky
// flags live in FSW. SoftFloat's temporary flags belong to one operation
// and are cleared by the arithmetic helpers before they start.
void rs_x87_select(void)
{
    static const uint8_t rounding[4] = {
        softfloat_round_near_even, softfloat_round_min, softfloat_round_max, softfloat_round_minMag
    };
    // PC controls the significand of add/sub/mul/div/sqrt, never the
    // exponent range. SoftFloat calls these sizes 32/64/80. Use full
    // precision for reserved PC=01 and for the compatibility profiles.
    static const uint8_t precision[4] = { 32, 80, 64, 80 };
    softfloat_roundingMode = rounding[(FPU_CTRLWORD >> 10) & 3];
    extF80_roundingPrecision = rs_modern() ? precision[(FPU_CTRLWORD >> 8) & 3] : 80;
}

static inline bool ready(const RSOp *o)
{
    return insttable_1byte[o->mode & RS_OP32][0xd9] == SF_ESC1 &&
           !(CPU_CR0 & (CPU_CR0_TS | CPU_CR0_EM)) &&
           !(FPU_STATUSWORD & ~FPU_CTRLWORD & 0x3f);
}

static inline void record(const RSOp *o, uint32_t pc)
{
    FPU_INSTPTR_SEG = CPU_CS;
    FPU_INSTPTR_OFFSET = pc;
    FPU_LASTINSTOP = ((o->opcode & 7) << 8) | o->imm;
}

static inline void exceptions(void)
{
    unsigned flags = softfloat_exceptionFlags;
    FPU_STATUSWORD |= ((flags & softfloat_flag_invalid) ? FP_IE_FLAG : 0) |
                      ((flags & softfloat_flag_infinite) ? FP_ZE_FLAG : 0) |
                      ((flags & softfloat_flag_overflow) ? FP_OE_FLAG : 0) |
                      ((flags & softfloat_flag_underflow) ? FP_UE_FLAG : 0) |
                      ((flags & softfloat_flag_inexact) ? FP_PE_FLAG : 0);
}

static inline void unary(unsigned m, unsigned top, unsigned i)
{
    FP_REG *r = FPU_STAT.reg;
    FP_TAG *tags = FPU_STAT.tag;
    if (m < 0xc8 || m == 0xe8 || m == 0xee) {
        unsigned slot = (top + 7) & 7;
        FPU_STAT_TOP = slot;
        if (tags[slot] == TAG_Valid) FPU_STATUSWORD |= FP_C1_FLAG | FP_SF_FLAG | FP_IE_FLAG;
        else FPU_STATUSWORD &= ~FP_C1_FLAG;
        tags[slot] = TAG_Valid;
        if (m < 0xc8) {
            r[slot] = r[i];
            tags[slot] = tags[i];
        } else if (m == 0xe8) {
            r[slot].d.signExp = 0x3fff;
            r[slot].d.signif = UINT64_C(1) << 63;
        } else {
            r[slot].d.signExp = 0;
            r[slot].d.signif = 0;
            tags[slot] = TAG_Zero;
            FPU_STAT.mmxenable = 0;
        }
    } else if (m < 0xd0) {
        FP_REG a = r[top];
        FP_TAG t = tags[top];
        r[top] = r[i];
        tags[top] = tags[i];
        r[i] = a;
        tags[i] = t;
    } else {
        FPU_STATUSWORD &= ~FP_C1_FLAG;
        if (m == 0xe0) r[top].d.signExp ^= 0x8000;
        else if (m == 0xe1) r[top].d.signExp &= 0x7fff;
        else {
            softfloat_exceptionFlags = 0;
            r[top].d = m == 0xfa ? extF80_sqrt(r[top].d)
                       : extF80_roundToInt(r[top].d, softfloat_roundingMode, true);
            exceptions();
        }
    }
}

static inline void compute(const RSOp *o)
{
    unsigned top = FPU_STAT_TOP, m = o->imm;
    unsigned i = (top + m) & 7;
    if (o->opcode == 0xd9) {
        unary(m, top, i);
        return;
    }
    // DC and DE exchange the operands of the subtract and divide groups.
    unsigned group = (m >> 3) & 7;
    bool to_top = o->opcode == 0xd8;
    unsigned dst = to_top ? top : i, src = to_top ? i : top;
    bool reverse = group >= 4 && ((group & 1) != !to_top);
    sw_extFloat80_t a = FPU_STAT.reg[reverse ? src : dst].d;
    sw_extFloat80_t b = FPU_STAT.reg[reverse ? dst : src].d;
    if (o->opcode != 0xde) FPU_STATUSWORD &= ~FP_C1_FLAG;
    softfloat_exceptionFlags = 0;
    sw_extFloat80_t result;
    if (!group) result = extF80_add(a, b);
    else if (group == 1) result = extF80_mul(a, b);
    else if (group < 6) result = extF80_sub(a, b);
    else result = extF80_div(a, b);
    FPU_STAT.reg[dst].d = result;
    exceptions();
    if (o->opcode == 0xde && (group < 6 || !(FPU_STATUSWORD & ~FPU_CTRLWORD & FP_ZE_FLAG))) {
        if (FPU_STAT.tag[top] == TAG_Empty) FPU_STATUSWORD |= FP_SF_FLAG | FP_IE_FLAG;
        FPU_STATUSWORD &= ~FP_C1_FLAG;
        FPU_STAT.tag[top] = TAG_Empty;
        FPU_STAT.mmxenable = 0;
        FPU_STAT_TOP = (top + 1) & 7;
    }
}

bool rs_x87(const RSOp *o, uint32_t pc)
{
    if (!ready(o)) return false;
    record(o, pc);
    compute(o);
    return true;
}

// A run of register-only arithmetic has no memory side effects, no
// GPR inputs and no traps under a fully masked control word. Limit the
// run by the clock *before* the final branch, which may overdraw the
// budget. Any remaining partial iteration goes through scalar execution.
bool rs_x87_loop(const RSOp *ops, unsigned count, uint32_t pc)
{
    if (count < 2 || (FPU_CTRLWORD & 0x3f) != 0x3f || !ready(ops)) return false;
    unsigned n = 0, cost = 0, mask = rs_sequential_mask(rs_defaults());
    uint32_t at = pc, last = pc;
    while (n < count && ops[n].kind == RS_X87) {
        if ((ops[n].mode ^ ops->mode) & RS_OP32) return false;
        cost += ops[n].cycles;
        last = at;
        at = (at + ops[n++].len) & mask;
    }
    if (n == count) return false;
    unsigned r, w;
    const RSOp *br = ops + count - 1;
    bool dec = br->kind == RS_JCC;
    if (dec && count == n + 2 && br->cc == 5 && ops[n].kind == RS_DEC && ops[n].dst < 8) {
        r = ops[n].dst;
        w = ops[n].width;
        cost += ops[n].cycles;
        at = (at + ops[n].len) & mask;
    } else if (count == n + 1 && br->kind == RS_LOOP && br->cc == 2) {
        r = RS_CX;
        w = br->mode & RS_AS32 ? 4 : 2;
    } else return false;
    uint32_t next = (at + br->len) & mask;
    if (((next + br->imm) & rs_ip_mask(br->mode)) != pc || pc > CPU_STAT_CS_LIMIT ||
        CPU_REMCLOCK <= (int)cost) return false;
    unsigned taken = rs_branch_cost(br);
    uint32_t runs = 1 + ((unsigned)CPU_REMCLOCK - cost - 1) / (cost + taken);
    uint32_t value = rs_get(r, w);
    // Starting at zero takes 2^bits iterations to fall through. Use
    // the last taken branch count so 2^32 need not be represented.
    uint32_t last_taken = (value - 1u) & rs_mask(w);
    if (runs - 1u > last_taken) runs = last_taken + 1u;
    for (uint32_t iter = 0; iter < runs; iter++) {
        for (unsigned j = 0; j < n; j++) compute(ops + j);
    }
    record(ops + n - 1, last);
    uint32_t end = (value - runs) & rs_mask(w);
    rs_put(r, w, end);
    if (dec) {
        RSFlags f = { CPU_FLAGL, CPU_OV };
        rs_alu(RS_DEC, w, (end + 1) & rs_mask(w), 0, &f);
        CPU_FLAGL = f.low;
        CPU_OV = f.ov;
    }
    CPU_PREV_EIP = at;
    CPU_EIP = end ? pc : next;
    rs_set_context(br, true);
    CPU_WORKCLOCK(runs * (cost + taken) - (end ? 0 : taken - br->cycles));
    rs_runtime.scalar += runs * count;
    return true;
}
#else
void rs_x87_select(void) {}
bool rs_x87(const RSOp *o, uint32_t pc) { return false; }
bool rs_x87_loop(const RSOp *ops, unsigned count, uint32_t pc) { return false; }
#endif
