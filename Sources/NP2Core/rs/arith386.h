// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Arithmetic observed on the 80386EX. These flags are not a contract
// made by other IA-32 processors. All inputs are unsigned bit patterns.
#ifndef NP2A_RS_ARITH386_H
#define NP2A_RS_ARITH386_H
#include "integer.h"

// A single low-byte arithmetic operation sets OF/SF/ZF/PF. AAA and
// AAS then mask AL, carrying into AH even if the correction wrapped.
static inline uint16_t rs_adjust_386(unsigned opcode, uint16_t ax, RSFlags *f)
{
    unsigned al = ax & 255;
    bool sub = opcode & 8, ascii = opcode & 16;
    bool low = (al & 15) > 9 || (f->low & RS_AF);
    bool high = ascii ? low : (al > 0x99 || (f->low & RS_CF));
    unsigned step = (low ? 6 : 0) + (high ? (ascii ? 256 : 96) : 0);
    unsigned out = rs_alu(sub ? RS_SUB : RS_ADD, 1, al, step & 255, f);
    bool borrow = sub && low && al < 6;
    f->low = (f->low & ~(RS_AF | RS_CF)) | (low ? RS_AF : 0) | (high || borrow);
    if (ascii) return (uint16_t)((sub ? ax - step : ax + step) & 0xff0f);
    return (uint16_t)((ax & 0xff00) | out);
}

// Only ZF is defined by the ISA. On the recorded 386 the other
// flags reflect the last increment, or the initial negation with
// carry and overflow from the scan. Zero leaves the GPR untouched.
static inline unsigned rs_scan_386(unsigned w, bool reverse, uint32_t v, RSFlags *f)
{
    *f = (RSFlags){RS_ZF | RS_PF, 0};
    if (!v) return 0;
    unsigned bit = reverse ? 31 - __builtin_clz(v) : __builtin_ctz(v);
    if (!reverse && bit) {
        rs_alu(RS_ADD, w, bit - 1, 1, f);
    } else {
        rs_alu(RS_SUB, w, 0, v, f);
        uint32_t aligned = v << (31 - bit);
        unsigned cf = reverse ? (aligned >> 30) & 1 : (v >> 1) & 1;
        f->low = (f->low & ~RS_CF) | cf;
        // At the bottom of a reverse scan there is no lower bit.
        f->ov = reverse ? (!bit || ((cf ^ (aligned >> 29)) & 1)) : !!(v & rs_sign(w));
    }
    return bit;
}

// The final non-restoring step determines even the flags pushed
// during #DE. Keep its sign separately from the narrow partial value.
// This is NOT a two's complement wrap at a width one bit larger.
// rem and d stay below 2^34 in magnitude, even for a dword divisor.
static inline bool rs_divide_386(unsigned w, bool sign, uint32_t hi, uint32_t lo,
                                 uint32_t src, uint32_t *q, uint32_t *r, RSFlags *f)
{
    uint32_t mask = rs_mask(w), top = rs_sign(w);
    unsigned bits = w * 8;
    bool negative = sign && (hi & top);
    bool opposite = negative != (sign && (src & top));
    int64_t d = sign ? (int32_t)rs_sext(src, w) : (int64_t)src;
    if (d < 0) d = -d;
    int64_t rem;
    bool ok = rs_divide(w, sign, hi, lo, src, q, r);
    if (ok) {
        // A successful host division gives the final partial value
        // without emulating the individual shifts. An exact negative
        // dividend has not yet received its last correction.
        if (sign) rem = negative && !*r ? -d : (int32_t)rs_sext(*r, w);
        else rem = (*q & 1) ? *r : (int64_t)*r - d;
    } else {
        rem = sign ? (int32_t)rs_sext(hi, w) : (int64_t)hi - d;
        int64_t span = INT64_C(1) << (bits - sign);
        uint32_t quotient = 0;
        // Unsigned overflow stops one bit earlier. Signed division
        // completes the recurrence before checking the quotient.
        for (unsigned i = bits; i > (unsigned)!sign;) {
            --i;
            rem = rem * 2 + ((lo >> i) & 1) + (rem < 0 ? d : -d);
            quotient = (quotient << 1) | ((rem < 0) == negative);
            if (i) rem = (rem & (span - 1)) - (rem < 0 ? span : 0);
        }
        if (sign && ((rem < 0) != negative)) rem += negative ? -d : d;
        // Intel386 DX specification update 002. On 386EX the
        // truncated intermediate can yield the representable -128
        // instead of #DE. Only the byte form is evidenced here.
        if (w == 1 && sign && opposite && d) {
            bool exact = negative && rem == -d;
            if (quotient + exact == top) {
                *q = top;
                *r = exact ? 0 : (uint32_t)rem & mask;
                ok = true;
            }
        }
    }
    uint32_t left = (uint32_t)(sign ? rem : rem + d) & mask;
    rs_alu(opposite ? RS_ADD : RS_SUB, w, left, src, f);
    return ok;
}

#endif
