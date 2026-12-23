// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Legacy SSE and SSE2 encodings in the RS profile. Exact-width transfers
// and staged writes preserve the old destination on an exception.
#include "machine.h"
#include "block.h"
#include "runtime.h"
#include "simd.h"
#include <np2a_sse41.h>

static void check_xmm(unsigned width)
{
    uint32_t feature = width == 8 ? CPU_FEATURE_SSE2 : CPU_FEATURE_SSE;
    if (!(i386cpuid.cpu_feature & feature) || (CPU_CR0 & CPU_CR0_EM) ||
        !(CPU_CR4 & CPU_CR4_OSFXSR)) { EXCEPTION(UD_EXCEPTION, 0); }
    if (CPU_CR0 & CPU_CR0_TS) { EXCEPTION(NM_EXCEPTION, 0); }
}

static void status(uint32_t flags)
{
    SSE_MXCSR |= flags;
    if (flags & ~(SSE_MXCSR >> 7)) {
        if (CPU_CR4 & CPU_CR4_OSXMMEXCPT) { EXCEPTION(XF_EXCEPTION, 0); }
        else { EXCEPTION(UD_EXCEPTION, 0); }
    }
}

// Legacy CVT{,T}, CMP, COMI and SSE4.1 ROUND. Source and destination
// widths can differ. Do not read another lane from a short memory form,
// even when crossing a mapped page would usually be harmless.
static bool numeric(const RSOp *op, unsigned sub, bool p66)
{
    bool f2 = op->rep == 0xf2, f3 = op->rep == 0xf3, rep = f2 || f3;
    bool comi = sub == 0x2e || sub == 0x2f;
    bool round = sub >= 0x108 && sub <= 0x10b;
    bool cmp = sub == 0xc2;
    bool gpr_in = sub == 0x2a, gpr_out = sub == 0x2c || sub == 0x2d;
    if (!(gpr_in || gpr_out || comi || cmp || round || sub == 0x5a ||
          sub == 0x5b || sub == 0xe6)) return false;
    // CVTPI and CVT*PI interact with the x87/MMX stack.
    if ((gpr_in || gpr_out) && !rep) return false;
    if ((p66 && rep) || (comi && rep) || (sub == 0x5b && f2) ||
        (sub == 0xe6 && !rep && !p66) ||
        (round && (!p66 || !(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_SSE4_1)))) {
        EXCEPTION(UD_EXCEPTION, 0);
    }
    unsigned m = rs_octet(), reg = (m >> 3) & 7;
    uint32_t offset = m < 0xc0 ? rs_ea(m) : 0;
    unsigned imm = round || cmp ? rs_octet() : 0;
    unsigned w = round ? (sub & 1 ? 8 : 4) : (p66 || f2 ? 8 : 4);
    bool scalar = round ? sub >= 0x10a : rep || comi;
    RSConversion v = {w, w, scalar ? 1 : 16 / w, RSF_CURRENT};
    switch (sub) {
    case 0x2a: v.from = RSF_I32; break;
    case 0x2c: case 0x2d:
        v.to = RSF_I32;
        if (sub == 0x2c) v.rc = 3;
        break;
    case 0x5a: v.to = 12 - w; v.lanes = rep ? 1 : 2; break;
    case 0x5b:
        v = (RSConversion){p66 || f3 ? RSF_F32 : RSF_I32,
                            p66 || f3 ? RSF_I32 : RSF_F32, 4, f3 ? 3 : RSF_CURRENT};
        break;
    case 0xe6:
        v = (RSConversion){f3 ? RSF_I32 : RSF_F64, f3 ? RSF_F64 : RSF_I32,
                            2, p66 ? 3 : RSF_CURRENT};
        break;
    default: if (round) v.rc = imm & 15;
    }
    check_xmm(sub == 0x5a || sub == 0x5b || sub == 0xe6 || round ? 8 : w);
    CPU_WORKCLOCK(2);
    RSFloat x, y = {0};
    memcpy(&x, &SSE_XMMREG(reg), 16);
    if (m < 0xc0) {
        unsigned size = (v.from ? v.from : 4) * v.lanes;
        RSOperand mem = rs_prepare(offset, size, size == 16 ? 16 : 1, false);
        rs_transfer(mem, y.byte, 0, size, false);
    } else if (gpr_in) y.d[0] = CPU_REGS_DWORD(m & 7);
    else memcpy(&y, &SSE_XMMREG(m & 7), 16);
    if (comi || cmp) {
        unsigned pred = cmp ? imm & 7 : sub == 0x2f ? RSF_SIGNAL : RSF_QUIET;
        status(rs_fp_compare(&x, &y, w, scalar, pred, SSE_MXCSR));
    } else status(rs_fp_convert(&x, &y, v, SSE_MXCSR));
    if (comi) {
        CPU_FLAGL = (CPU_FLAGL & ~(RS_CF | RS_AF | RS_PF | RS_ZF | RS_SF)) | x.d[0];
        CPU_OV = 0;
    } else if (gpr_out) CPU_REGS_DWORD(reg) = x.d[0];
    else memcpy(&SSE_XMMREG(reg), &x, 16);
    return true;
}

// Size the operand after decoding the map, and validate both pages
// before updating guest state. The pure register operations are shared
// with the independent correction for the Core i preset.
bool rs_media(const RSOp *op, unsigned code, bool p66)
{
    bool extract = np2a_media_extract(code);
    bool insert = np2a_media_insert_gpr(code);
    if (!rs_media_vector(code) && !extract && !insert && code != 0x17) return false;
    if (op->rep || !p66 || !rs_extensions(2)) { EXCEPTION(UD_EXCEPTION, 0); }
    unsigned m = rs_octet(), reg = (m >> 3) & 7, n = np2a_media_size(code);
    if (code == 0x2a && m >= 0xc0) { EXCEPTION(UD_EXCEPTION, 0); }
    uint32_t offset = m < 0xc0 ? rs_ea(m) : 0;
    unsigned imm = code >= 0x100 ? rs_octet() : 0;
    check_xmm(8);
    CPU_WORKCLOCK(2);
    NP2AMedia x, y = {0}, mask;
    memcpy(&x, &SSE_XMMREG(reg), 16);
    if (extract) {
        y.d[0] = np2a_media_lane(x, code, imm);
        if (m >= 0xc0) CPU_REGS_DWORD(m & 7) = y.d[0];
        else rs_transfer(rs_prepare(offset, n, 1, true), y.b, 0, n, true);
        return true;
    }
    if (m < 0xc0) {
        if (code == 0x121) imm &= 63;
        rs_transfer(rs_prepare(offset, n, n == 16 ? 16 : 1, false), y.b, 0, n, false);
    } else if (insert) y.d[0] = CPU_REGS_DWORD(m & 7);
    else memcpy(&y, &SSE_XMMREG(m & 7), 16);
    if (code == 0x17) {
        CPU_FLAG = (CPU_FLAG & ~0x8d5u) | np2a_ptest(x, y);
        CPU_OV = 0;
    } else {
        memcpy(&mask, &SSE_XMMREG(0), 16);
        x = np2a_media_vector(x, y, mask, code, imm);
        memcpy(&SSE_XMMREG(reg), &x, 16);
    }
    return true;
}

static void xmm_result(RSFloat *x, const RSFloat *y, unsigned sub, unsigned width, bool scalar)
{
    if (sub == RSF_RCP || sub == RSF_RSQRT) {
        if (rs_runtime.jit) rs_recip_arm(x, y, sub == RSF_RSQRT, scalar);
        else rs_recip_soft(x, y, sub == RSF_RSQRT, scalar);
    } else if (sub >= RSV_ANDPS && sub <= RSV_XORPS) {
        for (unsigned i = 0; i < 2; i++) {
            if (sub == RSV_ANDPS) x->q[i] &= y->q[i];
            else if (sub == RSV_ANDNPS) x->q[i] = ~x->q[i] & y->q[i];
            else if (sub == RSV_ORPS) x->q[i] |= y->q[i];
            else x->q[i] ^= y->q[i];
        }
    } else {
        uint32_t csr = SSE_MXCSR;
        bool native = rs_runtime.afp && (csr & RSF_MASKS) == RSF_MASKS;
        uint32_t flags = native ? rs_fp_arm(x, y, sub, width, scalar, csr)
                                : rs_fp_soft(x, y, sub, width, scalar, csr);
        rs_runtime.afp_runs += native;
        status(flags);
    }
}

static uint32_t sign_mask(unsigned src, bool pd)
{
    RSFloat y;
    memcpy(&y, &SSE_XMMREG(src), sizeof(y));
    if (pd) return (y.d[1] >> 31) | ((y.d[3] >> 31) << 1);
    return (y.d[0] >> 31) | ((y.d[1] >> 31) << 1) |
           ((y.d[2] >> 31) << 2) | ((y.d[3] >> 31) << 3);
}

// MOVHLPS and MOVLHPS always copy opposite halves, including for
// equal operands. A memory form preserves the other half on a load.
static void half_move(unsigned dst, unsigned src, bool high, uint8_t *memory)
{
    unsigned offset = high ? 8 : 0;
    uint8_t *to = dst == RS_MEM ? memory : rs_simd_register(dst, 16) + offset;
    const uint8_t *from = src == RS_MEM ? memory :
        rs_simd_register(src, 16) + (dst == RS_MEM ? offset : 8 - offset);
    memcpy(to, from, 8);
}

// In a mixed block a short string of packed instructions can fall out
// of the trace compiler. Only register destinations and ordinary RAM
// reads are allowed here. Their addresses and the full cycle budget
// are proven before changing either host FP register.
unsigned rs_xmm_series(const RSOp *o, unsigned count, RSFloatRun *run, unsigned mask)
{
#if defined(__APPLE__) && defined(__aarch64__)
    if (!rs_runtime.afp || !rs_modern() || !CPU_STAT_PM || CPU_STAT_VM86 ||
        !CPU_STAT_PAGING || CPU_STAT_BP || CPU_STAT_BP_EVENT || CPU_TRAP ||
        (SSE_MXCSR & RSF_MASKS) != RSF_MASKS || !rs_simd_ready(16)) return 0;
    RSFStep work[RS_MAX_OPS];
    unsigned done = 0, ops = 0, bytes = 0;
    int cycles = run->clocks;
    while (done < count && done < RS_MAX_OPS && cycles < CPU_REMCLOCK) {
        const RSOp *a = &o[done];
        if (a->kind != RS_PACK || a->rep || a->extra || a->width != 16 || a->dst >= 8) break;
        uint64_t tag;
        if (a->cc == RSF_MUL) tag = RSF_STEP_MUL;
        else if (a->cc == RSF_ADD) tag = RSF_STEP_ADD;
        else if (a->cc == RSF_SUB) tag = RSF_STEP_SUB;
        else if (a->cc == RSV_ALIGNED || a->cc == RSV_UNALIGNED) tag = RSF_STEP_MOVE;
        else if (a->cc == RSF_MIN) tag = RSF_STEP_MIN;
        else if (a->cc == RSF_MAX) tag = RSF_STEP_MAX;
        else break;
        const void *from;
        if (a->src == RS_MEM) {
            unsigned at = rs_offset(a);
            if (rs_xmm_aligned(a) && ((CPU_STAT_SREGBASE(a->seg) + at) & 15)) break;
            from = rs_operand(a->seg, at, 16, false, false);
            if (!from) break;
        } else if (a->src < 8) from = &SSE_XMMREG(a->src);
        else break;
        work[done++] = (RSFStep){&SSE_XMMREG(a->dst), from, tag};
        ops += tag != RSF_STEP_MOVE;
        cycles += a->cycles;
        bytes += a->len;
    }
    if (ops < 2) return 0;
    SSE_MXCSR |= rs_fp_arm_series(work, done, SSE_MXCSR);
    rs_runtime.afp_runs += ops;
    run->clocks = cycles;
    run->next = (run->next + bytes) & mask;
    run->previous = (run->next - o[done - 1].len) & mask;
    return done;
#else
    (void)o; (void)count; (void)run; (void)mask;
    return 0;
#endif
}

// Only commit after proving the complete memory operand. Rejected
// reads/writes, including a cross-page DWORD, restart in the helper.
static bool decoded_dword(const RSOp *op, uint8_t **stored)
{
    bool out = op->cc == RSV_STORE32;
    unsigned bytes = op->extra ? 16 : 8;
    uint8_t *p = NULL;
    if (rs_memory(op)) {
        p = rs_operand(op->seg, rs_offset(op), 4, out, false);
        if (!p) return false;
    }
    if (bytes == 8) rs_mmx_tags();
    uint8_t *v = rs_simd_register(out ? op->src : op->dst, bytes);
    uint32_t value;
    if (out) {
        memcpy(&value, v, 4);
        if (p) {
            memcpy(p, &value, 4);
            *stored = p;
        } else rs_put(op->dst, 4, value);
    } else {
        if (p) memcpy(&value, p, 4);
        else value = rs_get(op->src, 4);
        memset(v + 4, 0, bytes - 4);
        memcpy(v, &value, 4);
    }
    return true;
}

// XMM stores are either 4, 8 or 16 bytes. Keep the sizes explicit so
// the short forms neither issue a wide transfer nor call memmove.
static inline void move_xmm(void *to, const void *from, unsigned n)
{
    if (n == 16) memcpy(to, from, 16);
    else if (n == 8) memcpy(to, from, 8);
    else memcpy(to, from, 4);
}

// Already decoded legacy XMM instructions inside a mixed block. Only
// touch hot ordinary RAM. An unresolved address or unmasked arithmetic
// exception must go back through the instruction's full restart path.
bool rs_xmm_decoded(const RSOp *op, uint8_t **stored)
{
    if (!rs_runtime.jit || !rs_modern() || !CPU_STAT_PM || CPU_STAT_VM86 ||
        !CPU_STAT_PAGING || CPU_STAT_BP || CPU_STAT_BP_EVENT || CPU_TRAP ||
        !rs_simd_ready(16)) return false;
    unsigned cc = op->cc;
    if (cc >= RSV_LSRI && cc <= RSV_LSLI) {
        if (op->width == 8) rs_mmx_tags();
        rs_shift_immediate(op, rs_simd_register(op->dst, op->width));
        return true;
    }
    if (cc == RSV_BYTE_MASK) {
        // Do not change the inherited MMX tag policy on a pure read.
        const uint8_t *v = rs_simd_register(op->src, op->width);
        rs_put(op->dst, 4, rs_byte_mask(v, op->width));
        return true;
    }
    if (cc == RSV_LOAD32 || cc == RSV_STORE32) return decoded_dword(op, stored);
    if (cc == RSV_CONVERT32) {
        if ((SSE_MXCSR & RSF_MASKS) != RSF_MASKS) return false;
        RSFloat x = {0}, y;
        if (op->src == RS_MEM) {
            unsigned off = rs_offset(op);
            if ((CPU_STAT_SREGBASE(op->seg) + off) & 15) return false;
            const void *p = rs_operand(op->seg, off, 16, false, false);
            if (!p) return false;
            memcpy(&y, p, 16);
        } else memcpy(&y, &SSE_XMMREG(op->src), 16);
        bool to_int = op->extra || op->rep;
        RSConversion cvt = {to_int ? RSF_F32 : RSF_I32, to_int ? RSF_I32 : RSF_F32,
                            4, op->rep ? 3 : RSF_CURRENT};
        SSE_MXCSR |= rs_fp_packed32(&x, &y, cvt, SSE_MXCSR);
        memcpy(&SSE_XMMREG(op->dst), &x, 16);
        return true;
    }
    bool move = cc == RSV_ALIGNED || cc == RSV_UNALIGNED;
    bool logic = cc >= RSV_ANDPS && cc <= RSV_XORPS;
    if (cc == RSV_MOVMSK) {
        rs_put(op->dst, 4, sign_mask(op->src, op->extra));
        return true;
    }
    bool half = cc == RSV_LOW64 || cc == RSV_HIGH64;
    if (!move && !logic && !half && cc != RSF_RCP && cc != RSF_RSQRT &&
        ((!rs_fp_arithmetic(cc) && cc != RSV_COMPARE) || (SSE_MXCSR & RSF_MASKS) != RSF_MASKS)) return false;
    unsigned width = op->extra ? 8 : 4;
    unsigned size = half ? 8 : op->rep ? width : 16;
    uint8_t *p = NULL;
    if (rs_memory(op)) {
        uint32_t offset = rs_offset(op);
        if (rs_xmm_aligned(op) && ((CPU_STAT_SREGBASE(op->seg) + offset) & 15)) return false;
        p = rs_operand(op->seg, offset, size, rs_stores(op), false);
        if (!p) return false;
        if (op->dst == RS_MEM) *stored = p;
    }
    if (half) {
        half_move(op->dst, op->src, cc == RSV_HIGH64, p);
        return true;
    }
    if (op->dst == RS_MEM) {
        move_xmm(p, &SSE_XMMREG(op->src), size);
        return true;
    }
    RSFloat y = {0}, x;
    if (p) move_xmm(&y, p, size);
    else memcpy(&y, &SSE_XMMREG(op->src), 16);
    if (move) {
        move_xmm(&SSE_XMMREG(op->dst), &y, p ? 16 : size);
    } else {
        memcpy(&x, &SSE_XMMREG(op->dst), 16);
        if (cc == RSV_COMPARE)
            SSE_MXCSR |= rs_fp_compare(&x, &y, width, op->rep != 0, op->imm & 7, SSE_MXCSR);
        else xmm_result(&x, &y, cc, width, op->rep != 0);
        memcpy(&SSE_XMMREG(op->dst), &x, 16);
    }
    return true;
}

bool rs_xmm(const RSOp *op, unsigned sub, bool prefix66)
{
    if (!op->rep && (rs_half_move(sub) || sub == 0x50)) {
        unsigned m = rs_octet(), reg = (m >> 3) & 7;
        bool store = sub & 1;
        if (sub == 0x50 ? m < 0xc0 : m >= 0xc0 && (store || prefix66)) {
            EXCEPTION(UD_EXCEPTION, 0);
        }
        uint32_t offset = m < 0xc0 ? rs_ea(m) : 0;
        check_xmm(prefix66 ? 8 : 4);
        CPU_WORKCLOCK(2);
        if (sub == 0x50) rs_put(reg, 4, sign_mask(m & 7, prefix66));
        else if (m >= 0xc0) half_move(reg, m & 7, sub & 4, NULL);
        else {
            RSOperand mem = rs_prepare(offset, 8, 1, store);
            rs_transfer(mem, rs_simd_register(reg, 16) + (sub & 4 ? 8 : 0), 0, 8, store);
        }
        return true;
    }
    if (sub == 0x7c || sub == 0x7d || sub == 0xd0 || sub == 0x140 || sub == 0x141) {
        RSOp v = *op;
        if (!rs_decode_horizontal(&v, sub, prefix66) || !rs_extensions(rs_vector_extension(v.cc))) {
            EXCEPTION(UD_EXCEPTION, 0);
        }
        unsigned m = rs_octet(), reg = (m >> 3) & 7;
        uint32_t offset = m < 0xc0 ? rs_ea(m) : 0;
        unsigned mask = v.cc == RSF_DOT ? rs_octet() : 0;
        check_xmm(8);
        CPU_WORKCLOCK(2);
        RSFloat x, y;
        memcpy(&x, &SSE_XMMREG(reg), 16);
        if (m < 0xc0) {
            RSOperand mem = rs_prepare(offset, 16, 16, false);
            rs_transfer(mem, y.byte, 0, 16, false);
        } else memcpy(&y, &SSE_XMMREG(m & 7), 16);
        status(rs_fp_horizontal(&x, &y, v.cc, v.extra ? 8 : 4, mask, SSE_MXCSR));
        memcpy(&SSE_XMMREG(reg), &x, 16);
        return true;
    }
    bool estimate = sub == RSF_RCP || sub == RSF_RSQRT;
    if (estimate && (!rs_modern() || prefix66 || (op->rep && op->rep != 0xf3))) return false;
    bool arithmetic = estimate || rs_fp_arithmetic(sub);
    bool move = (sub & ~1u) == 0x10 || (sub & ~1u) == 0x28 || sub == 0x2b;
    bool logic = sub >= 0x54 && sub <= 0x57;
    if (!arithmetic && !move && !logic) return numeric(op, sub, prefix66);
    bool scalar = op->rep != 0;
    if (scalar && (prefix66 || (!arithmetic && (sub & ~1u) != 0x10))) {
        EXCEPTION(UD_EXCEPTION, 0);
    }
    unsigned width = (prefix66 || op->rep == 0xf2) ? 8 : 4;
    unsigned m = rs_octet(), reg = (m >> 3) & 7;
    if (sub == 0x2b && m >= 0xc0) { EXCEPTION(UD_EXCEPTION, 0); }
    check_xmm(width);
    CPU_WORKCLOCK(2);
    unsigned size = scalar ? width : 16;
    bool store = move && (sub & 1);
    unsigned dst = store && m >= 0xc0 ? m & 7 : reg;
    RSFloat x, y = {0};
    memcpy(&x, &SSE_XMMREG(dst), 16);
    if (m >= 0xc0) memcpy(&y, &SSE_XMMREG(store ? reg : (m & 7)), 16);
    else {
        unsigned align = scalar || (sub & ~1u) == 0x10 ? 1 : 16;
        RSOperand mem = rs_prepare(rs_ea(m), size, align, store);
        if (store) {
            rs_transfer(mem, x.byte, 0, size, true);
            return true;
        }
        rs_transfer(mem, y.byte, 0, size, false);
    }
    if (move) {
        // Only scalar loads from memory clear the upper part.
        memcpy(x.byte, y.byte, m >= 0xc0 ? size : 16);
    } else xmm_result(&x, &y, sub, width, scalar);
    memcpy(&SSE_XMMREG(dst), &x, 16);
    return true;
}
