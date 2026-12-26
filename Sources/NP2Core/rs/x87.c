// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// x87 register and RAM paths. Keep SoftFloat's extended exponent, precision
// control and directed rounding even on machines where long double = double.
#include "machine.h"
#include "runtime.h"
#include "region_edge.h"
#include "rs_fpu.h"
#include "rs_mp.h"
#include <i386c/ia32/instructions/fpu/fp.h>

#if defined(SUPPORT_FPU_SOFTFLOAT3) && defined(USE_FPU)
#include <np2a_x87_math.h>

// SoftFloat keeps a working environment outside the x86 register
// bank. Rebind on every switch, including AP -> boot CPU. The sticky
// flags live in FSW. SoftFloat's temporary flags belong to one operation
// and are cleared by the arithmetic helpers before they start.
void rs_x87_select(void)
{
    static const uint8_t rounding[4] = {
        softfloat_round_near_even, softfloat_round_min, softfloat_round_max, softfloat_round_minMag
    };
    softfloat_roundingMode = rounding[(FPU_CTRLWORD >> 10) & 3];
    extF80_roundingPrecision = 80;
}

// Match 0105 on both the RS profile and legacy CPU presets. Read PC at
// the operation, not at FLDCW. A fallback instruction (such as FSCALE)
// may have to run at full precision between two decoded operations.
static inline void arithmetic_begin(void)
{
    static const uint8_t precision[] = { 32, 80, 64, 80 };
    extF80_roundingPrecision = precision[(FPU_CTRLWORD >> 8) & 3];
}

static inline void arithmetic_end(void)
{
    extF80_roundingPrecision = 80;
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
#if defined(__aarch64__) && defined(__clang__)
    // RBIT puts the four low SoftFloat flags in x87 order. Leave bit 1
    // (denormal operand) untouched and map invalid separately to bit 0.
    _Static_assert(softfloat_flag_inexact == 1 && softfloat_flag_underflow == 2 &&
                   softfloat_flag_overflow == 4 && softfloat_flag_infinite == 8 &&
                   FP_PE_FLAG == 32 && FP_UE_FLAG == 16 && FP_OE_FLAG == 8 && FP_ZE_FLAG == 4,
                   "Review the SoftFloat to x87 flag order");
    unsigned reversed = __builtin_bitreverse32(flags);
    FPU_STATUSWORD |= ((reversed >> 26) & 0x3c) | ((flags & softfloat_flag_invalid) ? FP_IE_FLAG : 0);
#else
    FPU_STATUSWORD |= ((flags & softfloat_flag_invalid) ? FP_IE_FLAG : 0) |
                      ((flags & softfloat_flag_infinite) ? FP_ZE_FLAG : 0) |
                      ((flags & softfloat_flag_overflow) ? FP_OE_FLAG : 0) |
                      ((flags & softfloat_flag_underflow) ? FP_UE_FLAG : 0) |
                      ((flags & softfloat_flag_inexact) ? FP_PE_FLAG : 0);
#endif
}

static inline unsigned push(unsigned top)
{
    unsigned slot = (top + 7) & 7;
    FPU_STAT_TOP = slot;
    if (FPU_STAT.tag[slot] == TAG_Valid) FPU_STATUSWORD |= FP_C1_FLAG | FP_SF_FLAG | FP_IE_FLAG;
    else FPU_STATUSWORD &= ~FP_C1_FLAG;
    FPU_STAT.tag[slot] = TAG_Valid;
    return slot;
}

static inline void pop(unsigned top)
{
    if (FPU_STAT.tag[top] == TAG_Empty) FPU_STATUSWORD |= FP_SF_FLAG | FP_IE_FLAG;
    FPU_STATUSWORD &= ~FP_C1_FLAG;
    FPU_STAT.tag[top] = TAG_Empty;
    FPU_STAT.mmxenable = 0;
    FPU_STAT_TOP = (top + 1) & 7;
}

// Match the machine's FCOM/FUCOM implementation, including its tag
// test and distinction between signalling and quiet NaN payloads.
static inline void compare(unsigned top, unsigned other, unsigned pops)
{
    sw_extFloat80_t a = FPU_STAT.reg[top].d, b = FPU_STAT.reg[other].d;
    FPU_STATUSWORD &= ~(FP_C0_FLAG | FP_C1_FLAG | FP_C2_FLAG | FP_C3_FLAG);
    if (FPU_STAT.tag[top] > TAG_Zero || FPU_STAT.tag[other] > TAG_Zero) {
        FPU_STATUSWORD |= FP_C3_FLAG | FP_C2_FLAG | FP_C0_FLAG;
    } else if (np2a_f80_normal(a) && np2a_f80_normal(b)) {
        int order = np2a_f80_normal_order(a, b);
        if (order < 0) FPU_STATUSWORD |= FP_C0_FLAG;
        else if (order == 0) FPU_STATUSWORD |= FP_C3_FLAG;
    } else if (extF80_isSignalingNaN(a) || extF80_isSignalingNaN(b)) {
        FPU_STATUSWORD |= FP_C3_FLAG | FP_C2_FLAG | FP_C0_FLAG;
    } else if (extF80_eq(a, b)) FPU_STATUSWORD |= FP_C3_FLAG;
    else if (extF80_lt(a, b)) FPU_STATUSWORD |= FP_C0_FLAG;
    if (pops) pop(top);
    if (pops == 2) pop((top + 1) & 7);
}

static inline void unary(unsigned m, unsigned top, unsigned i)
{
    FP_REG *r = FPU_STAT.reg;
    FP_TAG *tags = FPU_STAT.tag;
    if (m < 0xc8 || m == 0xe8 || m == 0xee) {
        unsigned slot = push(top);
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
        else if (m == 0xe4) {
            r[8].d = (sw_extFloat80_t){0};
            compare(top, 8, 0);
        } else if (m != 0xfa && m != 0xfc) {
            rs_x87_trig(m);
        } else {
            softfloat_exceptionFlags = 0;
            if (m == 0xfa) {
                arithmetic_begin();
                r[top].d = np2a_f80_sqrt(r[top].d);
                arithmetic_end();
            } else {
                r[top].d = extF80_roundToInt(r[top].d, softfloat_roundingMode, true);
            }
            exceptions();
        }
    }
}

// DC/DE change the destination and the meaning of /4 vs /5 and
// /6 vs /7. Add/multiply still take the destination first (NaN payloads).
static inline bool reverse_math(unsigned group, bool to_top)
{
    return group >= 4 && ((group & 1) != !to_top);
}

static inline sw_extFloat80_t binary_op(unsigned group, sw_extFloat80_t a, sw_extFloat80_t b)
{
    arithmetic_begin();
    sw_extFloat80_t result = group == 1 ? np2a_f80_mul(a, b) :
                             group < 6 ? np2a_f80_add(a, b, group != 0) : np2a_f80_div(a, b);
    arithmetic_end();
    return result;
}

static inline void arithmetic(unsigned group, unsigned dst, unsigned src, bool reverse)
{
    sw_extFloat80_t a = FPU_STAT.reg[reverse ? src : dst].d;
    sw_extFloat80_t b = FPU_STAT.reg[reverse ? dst : src].d;
    softfloat_exceptionFlags = 0;
    FPU_STAT.reg[dst].d = binary_op(group, a, b);
    exceptions();
}

static inline void compute(const RSOp *o)
{
    unsigned top = FPU_STAT_TOP, m = o->imm;
    unsigned i = (top + m) & 7, group = (m >> 3) & 7;
    if (o->opcode == 0xd9) {
        unary(m, top, i);
        return;
    }
    if (o->opcode == 0xda || (o->opcode == 0xde && m == 0xd9)) {
        compare(top, (top + 1) & 7, 2);
        return;
    }
    if (o->opcode == 0xdd) {
        if (group >= 4) {
            compare(top, i, group - 4);
            return;
        }
        FPU_STAT.reg[i] = FPU_STAT.reg[top];
        FPU_STAT.tag[i] = FPU_STAT.tag[top];
        if (group == 3) pop(top);
        else FPU_STATUSWORD &= ~FP_C1_FLAG;
        return;
    }
    if (group == 2 || group == 3) {
        compare(top, i, group - 2);
        return;
    }
    bool to_top = o->opcode == 0xd8;
    bool reverse = reverse_math(group, to_top);
    if (o->opcode != 0xde) FPU_STATUSWORD &= ~FP_C1_FLAG;
    arithmetic(group, to_top ? top : i, to_top ? i : top, reverse);
    if (o->opcode == 0xde && (group < 6 || !(FPU_STATUSWORD & ~FPU_CTRLWORD & FP_ZE_FLAG)))
        pop(top);
}

// Use the same conversions and exception boundaries as SF_ESC0..7.
// No host floating-point operation may quiet a signalling NaN on load.
static inline __attribute__((always_inline)) void load_value(const RSOp *o, FP_REG *r, const uint8_t *p)
{
    if (o->width == 10) {
        memset(r, 0, sizeof(*r));
        memcpy(r->b, p, 10);
    } else if (o->width == 8) {
        uint64_t q;
        memcpy(&q, p, 8);
        r->d = (o->opcode & 2) ? np2a_f80_from_int((int64_t)q) : np2a_f80_from_f64(q);
    } else if (o->width == 2) {
        r->d = np2a_f80_from_int((int16_t)rs_read(p, 2));
    } else {
        uint32_t d = rs_read(p, 4);
        r->d = (o->opcode & 2) ? np2a_f80_from_int((int32_t)d) : np2a_f80_from_f32(d);
    }
}

static inline void store_value(const RSOp *o, unsigned top, uint8_t *p)
{
    sw_extFloat80_t v = FPU_STAT.reg[top].d;
    if (o->width == 10) {
        memcpy(p, FPU_STAT.reg[top].b, 10);
    } else if (o->opcode & 2) {
        softfloat_exceptionFlags = 0;
        if (o->width == 8) {
            int64_t q = np2a_f80_to_int(v, 8);
            memcpy(p, &q, 8);
        } else if (o->width == 4) {
            rs_write(p, 4, np2a_f80_to_int(v, 4));
        } else {
            rs_write(p, 2, np2a_f80_to_int(v, 2));
        }
        exceptions();
    } else if (o->width == 8) {
        uint64_t q = np2a_f80_to_real(v, true);
        memcpy(p, &q, 8);
    } else {
        rs_write(p, 4, np2a_f80_to_real(v, false));
    }
}

static inline __attribute__((always_inline)) void memory(const RSOp *o, uint8_t *p)
{
    unsigned top = FPU_STAT_TOP, group = (o->imm >> 3) & 7;
    if (!(o->opcode & 1)) {
        // The ninth slot is NP2kai's operand scratch, also visible in
        // CPU snapshots. DE with a memory operand does not pop.
        load_value(o, &FPU_STAT.reg[8], p);
        if (group == 2 || group == 3) {
            compare(top, 8, group - 2);
            return;
        }
        FPU_STATUSWORD &= ~FP_C1_FLAG;
        arithmetic(group, top, 8, reverse_math(group, true));
    } else if (rs_stores(o)) {
        store_value(o, top, p);
        if (group == 2) FPU_STATUSWORD &= ~FP_C1_FLAG;
        else pop(top);
    } else {
        load_value(o, &FPU_STAT.reg[push(top)], p);
    }
}

static inline uint8_t *operand(const RSOp *o, uint32_t offset)
{
    if (CPU_STAT_BP || CPU_STAT_BP_EVENT) return NULL;
    if (!CPU_STAT_PM && CPU_STAT_SREGBASE(o->seg) + offset > CPU_MEMWRITEMAX - o->width)
        return NULL;
    return rs_operand(o->seg, offset, o->width, rs_stores(o), false);
}

static inline void control_word(const RSOp *o, uint8_t *p)
{
    if (rs_stores(o)) {
        uint16_t cw = FPU_CTRLWORD;
        memcpy(p, &cw, sizeof cw);
    } else {
        uint16_t cw;
        memcpy(&cw, p, sizeof cw);
        // Keep the same reserved-bit treatment as SF_ESC1. Precision
        // is sampled by arithmetic_begin, not fixed for the next block.
        FPU_CTRLWORD = cw & 0x7fff;
        FPU_STAT.round = (FP_RND)((cw >> 10) & 3);
        rs_x87_select();
    }
}

bool rs_x87(const RSOp *o, uint32_t pc, uint8_t **stored)
{
    // More conservative than WAIT itself: any TS, EM or pending fault
    // stays with FPU_FWAIT, which checks MP before raising #NM.
    if (!ready(o)) return false;
    if (o->extra == RS_FP_WAIT) return true;
    if (o->dst == RS_AX) {
        // FNSTSW AX is a control instruction. Do not record it as FIP.
        FP_TOP_SET(FPU_STAT_TOP);
        CPU_AX = FPU_STATUSWORD;
        return true;
    }
    if (rs_memory(o)) {
        // Do not touch the stack or the FPU pointers until we know
        // the entire operand lives in ordinary, accessible RAM.
        uint32_t offset = rs_offset(o);
        uint8_t *p = operand(o, offset);
        if (!p) return false;
        if (o->extra == RS_FP_CONTROL) {
            control_word(o, p);
            if (rs_stores(o)) *stored = p;
            return true;
        }
        record(o, pc);
        FPU_DATAPTR_SEG = CPU_REGS_SREG(o->seg);
        FPU_DATAPTR_OFFSET = offset;
        memory(o, p);
        if (rs_stores(o)) *stored = p;
    } else {
        record(o, pc);
        compute(o);
    }
    return true;
}

// Straight-line x87 arithmetic in a mixed integer block. A control
// word that enables exceptions ends the prefix after the load. No
// interrupt windows. Do not read a later operand before a
// preceding store. Commit the exact instruction and data pointers at
// the last completed operation, including an early exit.
static inline bool series_op(const RSOp *o, unsigned mode)
{
    return o->kind == RS_X87 && o->dst != RS_AX && !((o->mode ^ mode) & RS_OP32) &&
           // FSQRT and FRNDINT use the same masked SoftFloat path as
           // individual instructions. Keep the other D9 helpers separate.
           (rs_memory(o) || o->opcode != 0xd9 || o->imm < 0xf0 ||
            o->imm == 0xfa || o->imm == 0xfc);
}

// Only plain DWORD transfers are transparent to the live x87 and
// flags banks. Do not coalesce a load with any subsequent store.
static inline bool x87_move(const RSOp *o, unsigned mode)
{
    return o->kind == RS_MOV && o->width == 4 && o->mode == mode &&
           (o->dst < 8 || o->dst == RS_MEM) && (o->src < 8 || o->src == RS_IMM || o->src == RS_MEM);
}

static inline __attribute__((always_inline)) unsigned series(const RSOp *ops, unsigned count, RSFloatRun *run, const uint8_t *code,
                              unsigned size, RSChain *chain)
{
    RSFrame *frame = chain ? &chain->frame : NULL;
    if ((FPU_CTRLWORD & 0x3f) != 0x3f || !ready(ops) || !CPU_STAT_PM || !CPU_STAT_PAGING || CPU_STAT_VM86 ||
        CPU_STAT_BP || CPU_STAT_BP_EVENT || CPU_TRAP) return 0;
    uint32_t mask = rs_sequential_mask(rs_defaults()), next = run->next;
    uint32_t data = 0;
    unsigned seg = RS_NO_SEG, n = 0;
    const RSOp *last = NULL;
    uint32_t fip = 0;
    int clocks = run->clocks;
    while (n < count) {
        const RSOp *o = ops + n;
        bool move = frame && o->kind == RS_MOV; // admitted by x87_move
        if (!move && !series_op(o, ops->mode)) break;
        if (rs_memory(o)) {
            uint32_t offset = frame ? rs_frame_offset(frame, o) : rs_offset(o);
            bool write = rs_stores(o);
            uint8_t *p;
            if (chain && chain->ram && (o->seg == RS_DS || o->seg == RS_SS) &&
                !(chain->blocked & rs_access(o->seg, write))) {
                // The user-mode link holds flat segment permissions until
                // the next side exit. Test the live tag for each access.
                p = rs_chain_address(RS_USER, chain, offset, o->width, write);
            } else {
                uint32_t addr = CPU_STAT_SREGBASE(o->seg) + offset;
                if (!rs_protected_span(o->seg, offset, addr, o->width, write)) break;
                p = cpu_rs_page(addr, write ? CPU_PAGE_WRITE_DATA : CPU_PAGE_READ_DATA);
            }
            if (!p) break;
            if (move) {
                if (write) {
                    uint32_t a = o->src == RS_IMM ? o->imm : frame->r[o->src];
                    memcpy(p, &a, 4);
                } else memcpy(frame->r + o->dst, p, 4);
            } else if (o->extra == RS_FP_CONTROL) {
                control_word(o, p);
            } else {
                data = offset;
                seg = o->seg;
                memory(o, p);
            }
            if (write && rs_aliases(p, o->width, code, size)) run->stop = true;
        } else if (move) {
            frame->r[o->dst] = o->src == RS_IMM ? o->imm : frame->r[o->src];
        } else if (o->extra != RS_FP_WAIT) {
            compute(o);
        }
        if (!move && !o->extra) {
            last = o;
            fip = next;
        }
        run->previous = next;
        next = (next + o->len) & mask;
        clocks += o->cycles;
        ++n;
        if (run->stop || clocks >= (frame ? frame->budget : CPU_REMCLOCK) ||
            (o->extra == RS_FP_CONTROL && (FPU_CTRLWORD & 0x3f) != 0x3f)) break;
    }
    if (n) {
        if (last) record(last, fip);
        if (seg != RS_NO_SEG) {
            FPU_DATAPTR_SEG = CPU_REGS_SREG(seg);
            FPU_DATAPTR_OFFSET = data;
        }
        run->clocks = clocks;
        run->next = next;
    }
    return n;
}

unsigned rs_x87_series(const RSOp *ops, unsigned count, RSFloatRun *run, const uint8_t *code, unsigned size)
{
    return series(ops, count, run, code, size, NULL);
}

// A narrow arithmetic instruction can still have an extended exponent.
// Admit only exact finite inputs, and retry in SoftFloat if ARM signals
// overflow/underflow or another exception before the delayed stores.
static inline unsigned stack_precision(void)
{
    unsigned cw = FPU_CTRLWORD & 0x0f3fu;
    // Narrow hardware arithmetic uses the live rounding control. The
    // extended integer sequences require round-to-nearest-even.
    if ((cw & 0x033f) == 0x003f) return 24;
    if ((cw & 0x033f) == 0x023f) return 53;
    return cw == 0x033f ? 64 : 0;
}

static inline unsigned stack_round(void)
{
    // RC orders down and up oppositely to AArch64 FPCR.RMode.
    unsigned rc = FPU_CTRLWORD >> 10;
    return ((rc & 1) << 1) | ((rc >> 1) & 1);
}

static inline bool stack_input(sw_extFloat80_t v, unsigned precision, uint64_t *bits)
{
    unsigned exponent = v.signExp & 0x7fff;
    unsigned sign = v.signExp >> 15;
    bool wide = precision == 53;
    if (!exponent && !v.signif) {
        *bits = (uint64_t)sign << (wide ? 63 : 31);
        return true;
    }
    unsigned bias = wide ? 0x3c00 : 0x3f80;
    if (!(v.signif >> 63) || v.signif << precision ||
        exponent - (bias + 1) >= (wide ? 0x7fe : 0xfe)) return false;
    *bits = (uint64_t)sign << (wide ? 63 : 31) |
            (uint64_t)(exponent - bias) << (precision - 1) |
            ((v.signif ^ (UINT64_C(1) << 63)) >> (64 - precision));
    return true;
}

static bool stack_run(RSChain *x, const RSBlock *b)
{
    const RSX87Plan *p = &b->plan.stack;
    RSNative leaf = p->run;
    unsigned precision = stack_precision();
    if (p->precision != precision) {
        if (!precision) return false;
        if (!b->plan.other_precision) x->fp_request = b;
        if (b->plan.other_precision != precision || !b->plan.alternate) return false;
        leaf = b->plan.alternate;
    }
    // Only the final instruction can leave the budget non-positive.
    // Every admitted instruction has a strictly positive cost.
    int minimum = p->clocks - b->op[b->plan.count-1].cycles + 1;
    if (x->frame.budget < minimum || !x->ram || !x->code || (x->blocked & p->access) ||
        !ready(b->op) || !CPU_STAT_PM ||
        !CPU_STAT_PAGING || CPU_STAT_CPL != 3 || CPU_STAT_VM86 || CPU_STAT_BP ||
        CPU_STAT_BP_EVENT || CPU_TRAP) return false;
    unsigned top = FPU_STAT_TOP;
    for (unsigned mask = p->empty; mask; mask &= mask - 1)
        if (FPU_STAT.tag[(top + __builtin_ctz(mask)) & 7] != TAG_Empty) return false;
    for (unsigned mask = p->required; mask; mask &= mask - 1) {
        unsigned slot = __builtin_ctz(mask), k = (top + slot) & 7;
        if (FPU_STAT.tag[k] != TAG_Valid) return false;
        sw_extFloat80_t v = FPU_STAT.reg[k].d;
        if (precision == 64) {
            if (!np2a_f80_normal(v) && ((v.signExp & 0x7fff) || v.signif)) return false;
            x->extended_fp[slot][0] = v.signif;
            x->extended_fp[slot][1] = v.signExp;
        } else if (!stack_input(v, precision, x->fp + slot)) return false;
    }
    x->fp_status = UINT32_MAX;
    if (precision != 64) x->fp_round = stack_round();
    leaf(x);
    if (x->fp_status == UINT32_MAX) return false;
    // Nothing below can abort. Even the values in popped registers and
    // the ninth memory operand are observable when saving this CPU.
    for (unsigned mask = p->written; mask; mask &= mask - 1) {
        unsigned slot = __builtin_ctz(mask), k = slot == 8 ? 8 : (top + slot) & 7;
        if (precision == 64)
            FPU_STAT.reg[k].d = np2a_f80_words(x->extended_fp[slot][0], (uint16_t)x->extended_fp[slot][1]);
        else FPU_STAT.reg[k].d = precision == 53 ? np2a_f80_from_f64(x->fp[slot]) :
                                                     np2a_f80_from_f32((uint32_t)x->fp[slot]);
    }
    for (unsigned mask = p->required | p->empty; mask; mask &= mask - 1) {
        unsigned slot = __builtin_ctz(mask);
        FPU_STAT.tag[(top + slot) & 7] = p->live & (1u << slot) ? TAG_Valid : TAG_Empty;
    }
    FPU_STAT_TOP = (top + p->top) & 7;
    if (p->popped) FPU_STAT.mmxenable = 0;
    if (p->clears_c1) FPU_STATUSWORD &= ~FP_C1_FLAG;
    if (p->arithmetic) softfloat_exceptionFlags = 0;
    if (x->fp_last & 16) softfloat_exceptionFlags |= softfloat_flag_inexact;
    if (x->fp_status & 16) FPU_STATUSWORD |= FP_PE_FLAG;
    const RSOp *last = b->op + p->last;
    if (p->compare) {
        if (rs_memory(last)) compare(FPU_STAT_TOP, 8, (last->imm >> 3) & 1);
        else compute(last);
    }
    record(last, x->pc + p->ip);
    if (p->data != RS_NO_SEG) {
        FPU_DATAPTR_SEG = CPU_REGS_SREG(p->data);
        FPU_DATAPTR_OFFSET = x->fp_address;
    }
    unsigned writer = 0;
    if (p->status_tail) {
        RSFrame *s = &x->frame;
        FP_TOP_SET(FPU_STAT_TOP);
        s->r[RS_AX] = (s->r[RS_AX] & 0xffff0000u) | (uint16_t)FPU_STATUSWORD;
        if (p->status_tail >= 2) {
            writer = b->plan.count - p->status_tail + 2;
            s->lhs = (uint8_t)(s->r[RS_AX] >> 8);
            s->rhs = b->op[writer-1].imm;
        }
    }
    x->frame.budget -= p->clocks;
    x->frame.iterations = rs_pack((RSProgress){.count = b->plan.count, .size = b->plan.size, .writer = writer});
    return true;
}

// A graph cannot change the x87 control word. Convert live inputs
// exactly or decline the whole graph. Keep even the values of popped
// slots in the last successful checkpoint, including after a side exit.
bool rs_x87_enter(RSChain *x, const RSRegion *g)
{
    unsigned pc = x->fp_precision = g->fp_math ? stack_precision() : g->fp_precision;
    if (g->fp_math && (!pc || (pc != g->fp_precision && pc != g->other_precision))) return false;
    if (!x->ram || (FPU_CTRLWORD & 0x3f) != 0x3f ||
        !ready(g->op + 1) ||
        !CPU_STAT_PM || !CPU_STAT_PAGING || CPU_STAT_CPL != 3 || CPU_STAT_VM86 ||
        CPU_STAT_BP || CPU_STAT_BP_EVENT || CPU_TRAP || FPU_STAT.tag[8] > TAG_Zero) return false;
    if (pc != 64) x->fp_round = stack_round();
    x->fp_id = x->fp_dirty = 0;
    x->fp_last = UINT32_MAX;
    if (g->fp_stack) {
        x->fp_status = x->fp_last = 0;
        // Keep the initial physical TOP separate from the image last
        // returned by FNSTSW, even if more pushes or pops follow it.
        x->fp_sw = (uint16_t)FPU_STATUSWORD | ((uint32_t)FPU_STAT_TOP << 16);
        x->fp_segment = RS_NO_SEG;
        static const FP_TAG empty[8] = {
            TAG_Empty, TAG_Empty, TAG_Empty, TAG_Empty, TAG_Empty, TAG_Empty, TAG_Empty, TAG_Empty
        };
        if (!memcmp(FPU_STAT.tag, empty, sizeof empty)) return true;
        for (unsigned i = 0; i < 8; ++i) {
            unsigned k = (FPU_STAT_TOP + i) & 7;
            if (FPU_STAT.tag[k] == TAG_Empty) continue;
            if (FPU_STAT.tag[k] != TAG_Valid) return false;
            sw_extFloat80_t v = FPU_STAT.reg[k].d;
            if (pc == 64) {
                if (!np2a_f80_normal(v) && ((v.signExp & 0x7fff) || v.signif)) return false;
                x->extended_fp[i][0] = v.signif;
                x->extended_fp[i][1] = v.signExp;
            } else if (!stack_input(v, pc, x->fp + i)) return false;
            x->fp_status |= 0x10001u << i; // live tags and a copy of the initial set
        }
        return true;
    }
    for (unsigned mask = g->fp_empty; mask; mask &= mask - 1)
        if (FPU_STAT.tag[(FPU_STAT_TOP + __builtin_ctz(mask)) & 7] != TAG_Empty) return false;
    _Static_assert(FP_C0_FLAG == 256 && FP_C3_FLAG == 16384 && FP_PE_FLAG == 32, "predicate ABI");
    x->fp_status = (FPU_STATUSWORD & ~(FP_C0_FLAG | FP_C1_FLAG | FP_C2_FLAG | FP_C3_FLAG | FP_TOP_FLAG)) |
                   (FPU_STAT_TOP << FP_TOP_SHIFT);
    return true;
}

void rs_x87_leave(RSChain *x, const RSRegion *g)
{
    for (unsigned mask = x->fp_dirty; mask; mask &= mask - 1) {
        unsigned slot = __builtin_ctz(mask), k = slot == 8 ? 8 : (FPU_STAT_TOP + slot) & 7;
        if (x->fp_precision == 24) FPU_STAT.reg[k].d = np2a_f80_from_f32((uint32_t)x->fp[slot]);
        else if (x->fp_precision == 53) FPU_STAT.reg[k].d = np2a_f80_from_f64(x->fp[slot]);
        else FPU_STAT.reg[k].d = np2a_f80_words(x->extended_fp[slot][0], (uint16_t)x->extended_fp[slot][1]);
    }
    if (g->fp_stack) {
        if ((uint8_t)x->fp_status != (x->fp_status >> 16)) {
            for (unsigned i = 0; i < 8; ++i)
                FPU_STAT.tag[(FPU_STAT_TOP + i) & 7] = (x->fp_status & (1u << i)) ? TAG_Valid : TAG_Empty;
        }
        FPU_STAT_TOP = (FPU_STAT_TOP + (x->fp_status >> 8)) & 7;
        FPU_STATUSWORD = (uint16_t)x->fp_sw;
        if (x->fp_status & RS_FP_POP) FPU_STAT.mmxenable = 0;
        if (x->fp_status & RS_FP_C1) FPU_STATUSWORD &= ~FP_C1_FLAG;
        if (x->fp_status & RS_FP_PE) FPU_STATUSWORD |= FP_PE_FLAG;
        if (x->fp_status & RS_FP_MATH) softfloat_exceptionFlags = 0;
        if (x->fp_last & 16) softfloat_exceptionFlags |= softfloat_flag_inexact;
    } else {
        FPU_STAT.mmxenable = 0;
        FPU_STATUSWORD = (uint16_t)x->fp_sw;
    }
    if (!g->fp_stack && x->fp_last != UINT32_MAX)
        softfloat_exceptionFlags = x->fp_last & 16 ? softfloat_flag_inexact : 0;
    const RSOp *last = g->op + x->fp_id;
    record(last, g->low + g->offset[x->fp_id]);
    unsigned seg = g->fp_stack ? x->fp_segment : last->seg;
    if (seg != RS_NO_SEG) {
        FPU_DATAPTR_SEG = CPU_REGS_SREG(seg);
        FPU_DATAPTR_OFFSET = x->fp_offset;
    }
}

static void compile_stack(RSBlock *b)
{
    RSCode code;
    RSX87Plan p;
    unsigned prec = stack_precision();
    if (prec && rs_lower_x87(b, prec, &code, &p)) {
        if (b->plan.count < 3 || (p.compare && p.status_tail == 3 && p.last < 2)) {
            b->plan.stack = p;
            return;
        }
        p.run = rs_host_publish(code.words, code.bytes);
        if (p.run) {
            b->plan.stack = p;
            b->plan.generation = rs_host_generation();
        }
    }
}

// Some callers enter the same routine with different precision controls.
// Never turn a live chain writable. Only the owner, after the last return,
// can add a leaf to the current arena generation. If publication rolled
// over, the old plan (including its region) is already stale.
void rs_x87_alternate(RSBlock *b)
{
    unsigned prec = stack_precision();
    RSPlan *plan = &b->plan;
    if (!prec || !plan->stack.run || plan->stack.precision == prec ||
        plan->other_precision || plan->generation != rs_host_generation()) return;
    plan->other_precision = prec; // also remember a failed lowering
    RSCode code;
    RSX87Plan p;
    if (!rs_lower_x87(b, prec, &code, &p)) return;
    // The alternate leaf may differ in arithmetic and operand format,
    // never in the mapping or register and flag updates at commit.
    const RSX87Plan *q = &plan->stack;
    if (p.clocks != q->clocks || p.written != q->written || p.required != q->required ||
        p.empty != q->empty || p.live != q->live || p.access != q->access || p.last != q->last ||
        p.data != q->data || p.top != q->top || p.ip != q->ip || p.status_tail != q->status_tail ||
        p.popped != q->popped || p.arithmetic != q->arithmetic || p.clears_c1 != q->clears_c1 ||
        p.compare != q->compare) return;
    p.run = rs_host_publish(code.words, code.bytes);
    if (p.run && plan->generation == rs_host_generation()) plan->alternate = p.run;
}

// A linked x87 fragment keeps GPRs and EFLAGS in the caller's frame.
// Try a checked native stack transaction before interpreting the same
// operations with SoftFloat. A failed transaction changes nothing. The
// interpreter can still retire a shorter prefix up to the fault or timer.
static void linked_x87(void *context)
{
    RSChain *x = context;
    rs_release_xmm(x);
    const RSBlock *b = x->issue;
    if (b->plan.stack.run && stack_run(x, b)) return;
    RSFloatRun run = {.next = x->pc};
    RSFrame *s = &x->frame;
    unsigned count = b->plan.count;
    unsigned done = 0, writer = 0;
    if (b->op->kind != RS_X87 || b->op->dst != RS_AX) done = series(b->op, count, &run, x->code, b->size, x);
    // FNSTSW AX is legal at a fresh block boundary as well as after
    // a compare. A denied read, code store or timer ends the old prefix.
    if (done < count && b->op[done].kind == RS_X87 && b->op[done].dst == RS_AX && !run.stop &&
        run.clocks < s->budget && ready(b->op + done)) {
        FP_TOP_SET(FPU_STAT_TOP);
        s->r[RS_AX] = (s->r[RS_AX] & 0xffff0000u) | (uint16_t)FPU_STATUSWORD;
        run.next += b->op[done].len;
        run.clocks += b->op[done++].cycles;
        if (done < count && run.clocks < s->budget) {
            // Preserve the original TEST operands for parity, sign and
            // every other condition. chain.c owns the taken branch cost.
            s->lhs = (uint8_t)(s->r[RS_AX] >> 8);
            s->rhs = b->op[done].imm;
            run.next += b->op[done].len;
            run.clocks += b->op[done++].cycles;
            writer = done;
            if (done < count && run.clocks < s->budget) {
                run.next += b->op[done].len;
                run.clocks += b->op[done++].cycles;
            }
        }
    }
    s->budget -= run.clocks;
    s->iterations = rs_pack((RSProgress){.count = done, .size = run.next - x->pc, .writer = writer});
}

// A common FP predicate pushes an operand, compares and pops it, then
// consumes the status byte. Do the two ordinary RAM probes together.
// A guard miss goes back to the serial path, which can retire just one
// of the reads. No speculative access, conversion or change to the x87
// bank can precede the guards.
static bool predicate_run(RSChain *x, const RSBlock *b)
{
    const RSOp *m = b->op;
    unsigned prefix = m->kind == RS_MOV;
    const RSOp *load = m + prefix, *test = load + 1;
    RSFrame *s = &x->frame;
    if (!x->ram || (x->blocked & b->plan.stack.access) || s->budget < b->plan.stack.clocks ||
        (FPU_CTRLWORD & 0x3f) != 0x3f || !ready(load) || !CPU_STAT_PM || !CPU_STAT_PAGING ||
        CPU_STAT_CPL != 3 || CPU_STAT_VM86 || CPU_STAT_BP || CPU_STAT_BP_EVENT || CPU_TRAP)
        return false;
    uint32_t saved = 0;
    if (prefix) {
        uint32_t v;
        if (m->src == RS_MEM) {
            const uint8_t *p = rs_chain_address(RS_USER, x, rs_frame_offset(s, m), 4, false);
            if (!p) return false;
            v = rs_read(p, 4);
        } else v = m->src == RS_IMM ? m->imm : s->r[m->src];
        saved = s->r[m->dst];
        s->r[m->dst] = v;
    }
    uint32_t a = rs_frame_offset(s, load), d = rs_frame_offset(s, test);
    uint8_t *p = rs_chain_address(RS_USER, x, a, load->width, false);
    uint8_t *q = rs_chain_address(RS_USER, x, d, test->width, false);
    if (!p || !q) {
        if (prefix) s->r[m->dst] = saved;
        return false;
    }
    // Use the same extended conversions and unordered/tag rules as a
    // split execution. The popped register and scratch remain observable.
    memory(load, p);
    memory(test, q);
    record(test, x->pc + (prefix ? m->len : 0) + load->len);
    FPU_DATAPTR_SEG = CPU_REGS_SREG(test->seg);
    FPU_DATAPTR_OFFSET = d;
    FP_TOP_SET(FPU_STAT_TOP);
    s->r[RS_AX] = (s->r[RS_AX] & 0xffff0000u) | (uint16_t)FPU_STATUSWORD;
    s->lhs = (uint8_t)(s->r[RS_AX] >> 8);
    s->rhs = load[3].imm;
    s->budget -= b->plan.stack.clocks;
    s->iterations = rs_pack((RSProgress){.count = b->plan.count, .size = b->plan.size,
                                         .writer = prefix + 4});
    return true;
}

static void linked_predicate(void *context)
{
    RSChain *x = context;
    rs_release_xmm(x);
    if (!predicate_run(x, x->issue)) linked_x87(context);
}

static bool compile_predicate(RSBlock *b)
{
    unsigned prefix = b->op->kind == RS_MOV;
    const RSOp *o = b->op + prefix;
    if (b->plan.count != 5 + prefix || (prefix && b->op->dst >= 8) ||
        o[0].kind != RS_X87 || o[0].src != RS_MEM || o[0].extra ||
        (o[0].opcode != 0xd9 && o[0].opcode != 0xdd) || (o[0].imm & 0x38) ||
        o[1].kind != RS_X87 || o[1].src != RS_MEM || o[1].extra ||
        (o[1].opcode != 0xd8 && o[1].opcode != 0xdc) || (o[1].imm & 0x38) != 0x18 ||
        o[2].kind != RS_X87 || o[2].dst != RS_AX ||
        o[3].kind != RS_TEST || o[4].kind != RS_JCC) return false;
    unsigned access = 0, clocks = 0;
    for (unsigned i = 0; i < b->plan.count; ++i) {
        const RSOp *op = b->op + i;
        if (rs_memory(op)) {
            if (op->seg != RS_DS && op->seg != RS_SS) return false;
            access |= rs_access(op->seg, false);
        }
        clocks += op->cycles;
    }
    // A load and compare require no rounding. The graph can handle
    // either operand width regardless of the active precision control.
    b->plan.stack = (RSX87Plan){.access = access, .clocks = clocks, .empty = 128,
                                .live = 128, .top = 7, .compare = true, .written = 384,
                                .last = prefix + 1, .status_tail = 3,
                                .data = o[1].seg, .clears_c1 = true};
    b->plan.native = linked_predicate;
    return true;
}

bool rs_x87_compile(RSBlock *b)
{
    if (b->mode != (RS_OP32 | RS_AS32)) return false;
    unsigned count = 0, size = 0;
    while (count < b->count && (series_op(b->op + count, b->mode) ||
                                x87_move(b->op + count, b->mode))) {
        size += b->op[count++].len;
    }
    if (count < b->count && b->op[count].kind == RS_X87 &&
        b->op[count].dst == RS_AX && b->op[count].mode == b->mode) {
        size += b->op[count++].len;
        const RSOp *test = b->op + count;
        if (count < b->count && test->kind == RS_TEST && test->mode == b->mode &&
            test->width == 1 && test->dst == RS_AX + 4 && test->src == RS_IMM) {
            size += b->op[count++].len;
            if (count < b->count && b->op[count].kind == RS_JCC && b->op[count].mode == b->mode)
                size += b->op[count++].len;
        }
    }
    if (!count || (b->op->kind == RS_MOV && count == 1)) return false;
    b->plan = (RSPlan){.path = RS_USER, .native = linked_x87, .count = count, .size = size,
                       .minimum = 1, .generation = rs_host_generation(), .visits = RS_DECLINED};
    if (count >= 3) {
        if (!compile_predicate(b)) compile_stack(b);
    } else if (rs_runtime.group) compile_stack(b);
    if (rs_runtime.group && (rs_region_predicate(b) || rs_region_stack(b))) b->plan.visits = 0;
    return true;
}

// Limit a series of same-width transfers to one segment and one
// already accessible page. A cold successor can fault on its first use.
static unsigned span(const RSOp *o, uint32_t offset, int step)
{
    uint32_t page = (CPU_STAT_SREGBASE(o->seg) + offset) & CPU_PAGE_MASK;
    if (page > (unsigned)CPU_PAGE_SIZE - o->width ||
        step > CPU_PAGE_MASK || step < -CPU_PAGE_MASK) return 0;
    uint32_t room;
    if (step > 0) {
        uint32_t limit = CPU_STAT_SREG(o->seg).u.seg.limit;
        if (!(o->mode & RS_AS32) && limit > UINT16_MAX) limit = UINT16_MAX;
        if (limit < o->width - 1u || offset > limit - (o->width - 1u)) return 0;
        room = limit - (o->width - 1u) - offset;
        uint32_t end = CPU_PAGE_SIZE - o->width - page;
        if (room > end) room = end;
    } else {
        room = offset < page ? offset : page;
    }
    return 1 + room / (unsigned)(step > 0 ? step : -step);
}

// DOS code often copies a comparison to AH, examines it and branches
// over one register operation. Keep that decision inside each iteration,
// without speculating a memory access on either side of the branch.
typedef struct {
    unsigned writes, skipped, saved;
} StatusBranch;

static bool status_branch(const RSOp *s, StatusBranch *branch)
{
    const RSOp *test = s + 1, *jump = s + 2, *body = s + 3;
    if (!((test->kind == RS_FLAG && test->opcode == 0x9e) ||
          (test->kind == RS_TEST && test->width == 1 && test->dst == 4 && test->src == RS_IMM)))
        return false;
    // SAHF leaves OF alone. The test must not consume it.
    if (jump->kind != RS_JCC || jump->cc < 2 || jump->cc > 11 || jump->imm != body->len)
        return false;
    if (body->dst >= 8 || body->width < 2 ||
        !(body->kind == RS_INC || body->kind == RS_DEC ||
          ((body->kind == RS_ADD || body->kind == RS_SUB || body->kind == RS_MOV) &&
           body->src == RS_IMM))) return false;
    unsigned fall = jump->cycles + body->cycles, taken = rs_branch_cost(jump);
    if (taken < fall) return false;
    branch->writes = (1u << RS_AX) | (1u << body->dst);
    branch->saved = taken - fall;
    return true;
}

static inline void status_step(const RSOp *s, StatusBranch *branch)
{
    FP_TOP_SET(FPU_STAT_TOP);
    CPU_AX = FPU_STATUSWORD;
    RSFlags f = { (CPU_AH & SZAPC_FLAG) | 2, 0 };
    if (s[1].kind == RS_TEST) rs_alu(RS_TEST, 1, CPU_AH, s[1].imm, &f);
    if (rs_condition(s[2].cc, f)) {
        ++branch->skipped;
    } else {
        const RSOp *body = s + 3;
        unsigned r = body->dst, w = body->width;
        rs_put(r, w, rs_alu(body->kind, w, rs_get(r, w), body->imm, &f));
    }
    CPU_FLAGL = f.low; // the final DEC overwrites OF and preserves CF
}

// Between an x87 store and the pointer steps, a consumer can read the
// just-written bytes or earlier GPR results. It may not read flags or
// change RAM. A following ADD/SUB must overwrite all arithmetic flags.
static inline bool consumer(const RSOp *o)
{
    if (o->dst >= 8 || o->src == RS_NONE || o->width < 2) return false;
    unsigned k = o->kind;
    if (rs_is_shift(k)) return o->src == RS_IMM && k != RS_RCL && k != RS_RCR;
    if (k == RS_ADD || k == RS_SUB) return o->src != RS_IMM;
    return k == RS_AND || k == RS_OR || k == RS_XOR || k == RS_MOV;
}

static inline void consume(const RSOp *o, const uint8_t *p)
{
    unsigned w = o->width;
    uint32_t a = rs_get(o->dst, w);
    uint32_t b = p ? rs_read(p, w) : o->src == RS_IMM ? o->imm : rs_get(o->src, w);
    RSFlags f = {0};
    uint32_t result = rs_is_shift(o->kind) ? rs_shift(o, a, b, &f)
                                           : rs_alu(o->kind, w, a, b, &f);
    rs_put(o->dst, w, result);
}

// [optional counter spill] [first, end) x87 operations [optional status
// branch or consumers] [updates, tail) pointer steps [DEC/JNZ or LOOP].
typedef struct {
    unsigned first, end, updates, tail;
    unsigned reg, width;
    uint32_t value;
    unsigned cost, taken;
} X87Loop;

// Within one checked RAM interval each iteration pushes a single value,
// uses only memory operands, then pops it with a store or ST(i) operation.
// With all exceptions masked, only the first push can overflow. Keep the
// slot live through the interval, including its final value under the
// empty tag. The ninth register still records the last memory operand.
static __attribute__((noinline)) bool temporary_loop(const RSOp *ops, unsigned n,
    uint8_t *const *address, const int *stride, uint32_t runs)
{
    if (runs < 2 || !(ops->opcode & 1) || (ops->imm & 0x38)) return false;
    const RSOp *last = ops + n - 1;
    unsigned end = (last->imm >> 3) & 7;
    bool reduce = last->opcode == 0xde && last->imm >= 0xc0 && (last->imm & 7) && end != 2 && end != 3;
    if (!reduce && (!address[n - 1] || !(last->opcode & 1) || end != 3)) return false;
    for (unsigned j = 1; j + 1 < n; ++j) {
        unsigned group = (ops[j].imm >> 3) & 7;
        if (!address[j] || (ops[j].opcode & 1) || group == 2 || group == 3) return false;
    }
    unsigned slot = push(FPU_STAT_TOP), other = (slot + last->imm) & 7;
    FP_REG *reg = FPU_STAT.reg;
    FPU_STATUSWORD &= ~FP_C1_FLAG;
    for (uint32_t iter = 0; iter < runs; ++iter) {
        FP_REG input;
        load_value(ops, &input, address[0] + stride[0] * (int)iter);
        sw_extFloat80_t acc = input.d;
        for (unsigned j = 1; j + 1 < n; ++j) {
            unsigned group = (ops[j].imm >> 3) & 7;
            load_value(ops + j, &input, address[j] + stride[j] * (int)iter);
            sw_extFloat80_t arg = input.d;
            reg[8].d = arg;
            bool reverse = reverse_math(group, true);
            softfloat_exceptionFlags = 0;
            acc = binary_op(group, reverse ? arg : acc, reverse ? acc : arg);
            exceptions();
        }
        reg[slot].d = acc;
        if (reduce) arithmetic(end, other, slot, reverse_math(end, false));
        else store_value(last, slot, address[n - 1] + stride[n - 1] * (int)iter);
    }
    pop(slot);
    return true;
}

// Bind addresses, never values. Every load must see all earlier stores,
// even through another segment or physical alias. There are no mapping
// changes, device accesses, traps or event callbacks in this interval.
static uint32_t ram_loop(const RSOp *ops, const X87Loop *loop, uint32_t runs,
                         const uint8_t *code, unsigned size, StatusBranch *branch)
{
    unsigned r = loop->reg, w = loop->width, n = loop->end;
    uint8_t *address[RS_MAX_OPS];
    int stride[RS_MAX_OPS];
    unsigned counter = w == 1 ? r & 3 : r;
    // A loop may advance its input and output pointers after the x87
    // work. No two updates may write the same register. Arithmetic on
    // the full 32-bit registers wraps exactly like address generation.
    uint32_t delta[RS_NONE + 1] = {0};
    delta[counter] = UINT32_MAX;
    unsigned bound = branch->writes ? n : loop->updates;
    unsigned writes = branch->writes, reads = 0;
    for (unsigned j = n; j < bound; ++j) {
        writes |= 1u << ops[j].dst;
        if (ops[j].src < 8) reads |= 1u << ops[j].src;
    }
    // The counter and pointer registers are materialized only on exit.
    if ((writes | reads) & (1u << counter)) return 0;
    for (unsigned j = loop->updates; j < loop->tail; ++j) {
        const RSOp *update = ops + j;
        if (update->dst >= 8 || delta[update->dst] || !update->imm ||
            ((writes | reads) & (1u << update->dst))) return 0;
        delta[update->dst] = update->kind == RS_ADD ? update->imm : -update->imm;
    }
    unsigned last = n;
    uint32_t offset = 0;
    // A leading spill of the counter can feed FILD/FIMUL etc.
    if (loop->first && (ops->dst != RS_MEM || ops->src != r || ops->width != w || w == 1))
        return 0;
    for (unsigned j = 0; j < bound; ++j) {
        const RSOp *o = ops + j;
        if (!rs_memory(o)) {
            address[j] = NULL;
            continue;
        }
        if (writes & ((1u << o->base) | (1u << o->index))) return 0;
        uint32_t a = rs_offset(o);
        uint8_t *p = operand(o, a);
        if (!p) return 0;
        // The counter must not wrap in the middle of an address sequence.
        if ((o->base == counter || o->index == counter) && (w == 1 || !loop->value)) return 0;
        int step = (int32_t)(delta[o->base] + (delta[o->index] << o->scale));
        if (step) {
            unsigned limit = span(o, a, step);
            if (!limit) return 0;
            if (runs > limit) runs = limit;
        }
        if (rs_stores(o)) {
            int end = (int)(runs - 1) * step;
            const uint8_t *low = end < 0 ? p + end : p;
            if (rs_aliases(low, o->width + (end < 0 ? -end : end), code, size)) return 0;
        }
        stride[j] = step;
        address[j] = p;
        if (j >= loop->first && j < n) { last = j; offset = a; }
    }
    // All operands passed the normal page and code checks above. A
    // fixed address remains valid for more iterations. Disallow pointer
    // updates, status-dependent work, consumers and multiple stores.
    if (rs_mp_count == 2 && loop->value > runs + 1 && !loop->first &&
        !branch->writes && loop->tail == n && n == bound) {
        const uint8_t *store = NULL;
        unsigned width = 0;
        bool fixed = true;
        for (unsigned j = 0; j < n; ++j) {
            if (!address[j]) continue;
            if (stride[j] || (store && rs_stores(ops + j))) {
                fixed = false;
                break;
            }
            if (rs_stores(ops + j)) {
                store = address[j];
                width = ops[j].width;
            }
        }
        if (fixed) {
            uint32_t extended = rs_mp_x87_span(loop->cost, loop->taken, loop->value - 1, store, width);
            if (extended) runs = extended;
        }
    }
    if (loop->first || branch->writes || n != bound || n < 3 || !address[0] || !address[1] ||
        !temporary_loop(ops, n, address, stride, runs)) {
        for (uint32_t iter = 0; iter < runs; ++iter) {
            if (loop->first) rs_write(address[0] + (int)iter * stride[0], w, loop->value - iter);
            for (unsigned j = loop->first; j < n; ++j) {
                if (address[j]) memory(ops + j, address[j] + (int)iter * stride[j]);
                else compute(ops + j);
            }
            if (branch->writes) status_step(ops + n, branch);
            for (unsigned j = n; j < bound; ++j) {
                consume(ops + j, address[j] ? address[j] + (int)iter * stride[j] : NULL);
            }
        }
    }
    if (last < n) {
        FPU_DATAPTR_SEG = CPU_REGS_SREG(ops[last].seg);
        FPU_DATAPTR_OFFSET = offset + (runs - 1) * stride[last];
    }
    // Only the flags of the last ADD/SUB are live. DEC preserves CF
    // and LOOP preserves all flags, including when a page cuts a run.
    for (unsigned j = loop->updates; j < loop->tail; ++j) {
        const RSOp *update = ops + j;
        unsigned dst = update->dst;
        uint32_t prev = rs_get(dst, 4) + (runs - 1) * delta[dst];
        RSFlags f = { CPU_FLAGL, CPU_OV };
        rs_put(dst, 4, rs_alu(update->kind, 4, prev, update->imm, &f));
        CPU_FLAGL = f.low;
        CPU_OV = f.ov;
    }
    return runs;
}

// Masked D8/DC arithmetic with one destination has just one live
// recurrence. TOP is fixed, every other register is invariant, and no
// store is visible outside this clock slice. Keep each rounded result
// as the next input, including ST(0) op ST(0), and update FSW per op.
static __attribute__((noinline)) bool accumulator_loop(const RSOp *ops, unsigned n, uint32_t runs)
{
    struct Step { uint8_t group, lhs, rhs; } plan[RS_MAX_OPS];
    unsigned top = FPU_STAT_TOP, dst = top;
    if (runs < 2 || !n || n > RS_MAX_OPS) return false;
    for (unsigned j = 0; j < n; ++j) {
        unsigned m = ops[j].imm, group = (m >> 3) & 7;
        bool to_top = ops[j].opcode == 0xd8;
        if ((!to_top && ops[j].opcode != 0xdc) || group == 2 || group == 3) return false;
        unsigned i = (top + m) & 7, out = to_top ? top : i;
        if (j && out != dst) return false;
        dst = out;
        bool top_first = to_top != reverse_math(group, to_top);
        plan[j] = (struct Step){group, top_first ? top : i, top_first ? i : top};
    }
    FP_REG *reg = FPU_STAT.reg;
    sw_extFloat80_t acc = reg[dst].d;
    FPU_STATUSWORD &= ~FP_C1_FLAG;
    for (uint32_t iter = 0; iter < runs; ++iter) {
        for (unsigned j = 0; j < n; ++j) {
            struct Step op = plan[j];
            sw_extFloat80_t lhs = op.lhs == dst ? acc : reg[op.lhs].d;
            sw_extFloat80_t rhs = op.rhs == dst ? acc : reg[op.rhs].d;
            softfloat_exceptionFlags = 0;
            acc = binary_op(op.group, lhs, rhs);
            exceptions();
        }
    }
    reg[dst].d = acc;
    return true;
}

// Limit the run by the clock *before* the final branch, which may
// overdraw the budget. Handle any partial iteration one op at a time.
bool rs_x87_loop(const RSOp *ops, unsigned count, uint32_t pc, const uint8_t *code, unsigned size)
{
    if (!count || (ops[count - 1].kind != RS_JCC && ops[count - 1].kind != RS_LOOP)) return false;
    unsigned first = ops->kind == RS_MOV;
    if (count < first + 2 || (FPU_CTRLWORD & 0x3f) != 0x3f || !ready(ops + first)) return false;
    unsigned n = first, cost = first ? ops->cycles : 0, mask = rs_sequential_mask(rs_defaults());
    uint32_t at = (pc + (first ? ops->len : 0)) & mask, last = pc;
    bool ram = first;
    while (n < count && ops[n].kind == RS_X87 && ops[n].dst >= 8) {
        if (ops[n].extra || ((ops[n].mode ^ ops[first].mode) & RS_OP32)) return false;
        ram |= rs_memory(ops + n);
        cost += ops[n].cycles;
        last = at;
        at = (at + ops[n++].len) & mask;
    }
    if (n == first || n == count) return false;
    StatusBranch branch = {0};
    unsigned updates = n;
    if (ops[n].kind == RS_X87) {
        if (ops[n].dst != RS_AX || ((ops[n].mode ^ ops[first].mode) & RS_OP32) ||
            count < n + 6 || !status_branch(ops + n, &branch)) return false;
        ram = true;
        updates += 4;
        for (unsigned j = n; j < updates; ++j) {
            cost += ops[j].cycles;
            at = (at + ops[j].len) & mask;
        }
        // Reserve the more expensive path and refund any unused clocks.
        if (at > CPU_STAT_CS_LIMIT || at > rs_ip_mask(ops[n + 2].mode)) return false;
        cost += branch.saved;
    } else if (ram) {
        while (updates < count && consumer(ops + updates)) {
            cost += ops[updates].cycles;
            at = (at + ops[updates++].len) & mask;
        }
    }
    unsigned tail = updates;
    while (ram && tail < count && tail < updates + 2 && ops[tail].width == 4 &&
           ops[tail].src == RS_IMM && (ops[tail].kind == RS_ADD || ops[tail].kind == RS_SUB)) {
        cost += ops[tail].cycles;
        at = (at + ops[tail++].len) & mask;
    }
    if (!branch.writes && updates > n && tail == updates) return false;
    unsigned r, w;
    const RSOp *br = ops + count - 1;
    bool dec = br->kind == RS_JCC;
    if (dec && count == tail + 2 && br->cc == 5 && ops[tail].kind == RS_DEC && ops[tail].dst < 8) {
        r = ops[tail].dst;
        w = ops[tail].width;
        cost += ops[tail].cycles;
        at = (at + ops[tail].len) & mask;
    } else if (!branch.writes && count == tail + 1 && br->kind == RS_LOOP && br->cc == 2) {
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
    if (!ram && rs_mp_count == 2 && last_taken > runs) {
        uint32_t extended = rs_mp_x87_span(cost + taken, taken, last_taken, NULL, 0);
        if (extended) runs = extended;
    }
    if (ram) {
        const X87Loop loop = { first, n, updates, tail, r, w, value, cost + taken, taken };
        runs = ram_loop(ops, &loop, runs, code, size, &branch);
        if (!runs) return false;
    } else if (!accumulator_loop(ops, n, runs)) {
        for (uint32_t iter = 0; iter < runs; iter++) {
            for (unsigned j = 0; j < n; j++) compute(ops + j);
        }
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
    uint32_t saved = (runs - branch.skipped) * branch.saved;
    CPU_WORKCLOCK(runs * (cost + taken) - (end ? 0 : taken - br->cycles) - saved);
    rs_runtime.scalar += runs * count - branch.skipped;
    return true;
}
#else
void rs_x87_select(void) {}
bool rs_x87_enter(RSChain *x, const RSRegion *g) { x->fp_precision = 0; return false; }
void rs_x87_leave(RSChain *x, const RSRegion *g) {}
unsigned rs_x87_series(const RSOp *ops, unsigned count, RSFloatRun *run, const uint8_t *code, unsigned size)
{ return 0; }
bool rs_x87_compile(RSBlock *b) { return false; }
void rs_x87_alternate(RSBlock *b) { (void)b; }
bool rs_x87(const RSOp *o, uint32_t pc, uint8_t **stored) { return false; }
bool rs_x87_loop(const RSOp *ops, unsigned count, uint32_t pc, const uint8_t *code, unsigned size)
{ return false; }
#endif
