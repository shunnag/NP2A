// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_INTEGER_H
#define NP2A_RS_INTEGER_H
#include "isa.h"

// Keep overflow separate. The machine's save ABI represents an arithmetic
// overflow by the sign bit of the active width, not a normalized boolean.
typedef struct { uint32_t low, ov; } RSFlags;

static inline bool rs_condition(unsigned cc, RSFlags f)
{
    bool yes;
    switch (cc >> 1) {
    case 0: yes = f.ov != 0; break;
    case 1: yes = f.low & RS_CF; break;
    case 2: yes = f.low & RS_ZF; break;
    case 3: yes = f.low & (RS_CF | RS_ZF); break;
    case 4: yes = f.low & RS_SF; break;
    case 5: yes = f.low & RS_PF; break;
    case 6: yes = !!(f.low & RS_SF) != !!f.ov; break;
    default: yes = (f.low & RS_ZF) || (!!(f.low & RS_SF) != !!f.ov); break;
    }
    return yes != (cc & 1);
}

// A LOOP predicate uses the old counter. Its decrement remains a
// separate commit so a taken branch can fault before modifying it.
static inline bool rs_take(const RSOp *o, RSFlags flags, uint32_t cx)
{
    if (o->kind == RS_JCC) return rs_condition(o->cc, flags);
    if (o->kind == RS_JCXZ) return !cx;
    if (o->kind == RS_LOOP)
        return cx != 1 && (o->cc == 2 || !!(flags.low & RS_ZF) == o->cc);
    return true;
}

static inline unsigned rs_szp(uint32_t r, unsigned width)
{
    uint32_t x = (r ^ (r >> 4)) & 15;
    unsigned parity = (0x9669u >> x) & 1;
    return (!r ? RS_ZF : 0) | ((r & rs_sign(width)) ? RS_SF : 0) | (parity << 2);
}

// Return the complete product. Overflow is represented as in the
// machine save file (the extension above the destination, biased for
// signed results). Keep all shifts in unsigned types.
static inline uint64_t rs_product(unsigned w, bool sign, uint32_t a, uint32_t b, RSFlags *f)
{
    uint64_t product;
    if (sign) {
        int64_t v = (int64_t)(int32_t)rs_sext(a, w) * (int32_t)rs_sext(b, w);
        product = (uint64_t)v;
        uint64_t biased = product + rs_sign(w);
        f->ov = w < 4 ? (uint32_t)biased & ~rs_mask(w) : (uint32_t)(biased >> 32);
    } else {
        product = (uint64_t)a * b;
        f->ov = (uint32_t)(product >> (w * 8));
    }
    f->low = (f->low & (RS_ZF | RS_SF | RS_AF | RS_PF)) | !!f->ov;
    return product;
}

// Test before committing either result. In particular, signed division
// of INT64_MIN by -1 cannot even be evaluated in C.
static inline bool rs_divide(unsigned w, bool sign, uint32_t high, uint32_t low,
                             uint32_t divisor, uint32_t *quotient, uint32_t *remainder)
{
    uint64_t value = ((uint64_t)high << (w * 8)) | low;
    if (!sign) {
        if (divisor <= high) return false;
        *quotient = (uint32_t)(value / divisor);
        *remainder = (uint32_t)(value % divisor);
    } else {
        int64_t v = w == 4 ? (int64_t)value : (int32_t)rs_sext((uint32_t)value, 2 * w);
        int32_t d = (int32_t)rs_sext(divisor, w);
        if (!d || (v == INT64_MIN && d == -1)) return false;
        int64_t q = v / d, bound = rs_sign(w);
        if (q < -bound || q >= bound) return false;
        *quotient = (uint32_t)q & rs_mask(w);
        *remainder = (uint32_t)(v % d) & rs_mask(w);
    }
    return true;
}

// Operands are already truncated. All wraparound is explicitly unsigned.
// No other host condition codes or arithmetic modes leak into the guest.
static inline uint32_t rs_alu(unsigned k, unsigned w, uint32_t a, uint32_t b, RSFlags *f)
{
    uint32_t mask = rs_mask(w), r, cf = f->low & RS_CF;
    switch (k) {
    case RS_MOV: case RS_MOVZX: return b;
    case RS_NOT: return a ^ mask;
    case RS_BSWAP: return __builtin_bswap32(a);
    case RS_AND: case RS_TEST: r = a & b; break;
    case RS_OR: r = a | b; break;
    case RS_XOR: r = a ^ b; break;
    case RS_IMUL: return (uint32_t)rs_product(w, true, a, b, f) & mask;
    case RS_NEG: b = a; a = 0; // fall through
    case RS_SUB: case RS_SBB: case RS_CMP: case RS_DEC:
        if (k == RS_DEC) b = 1;
        r = (a - b - (k == RS_SBB ? cf : 0)) & mask;
        if (k != RS_DEC) cf = (a < b) | ((k == RS_SBB) & cf & (a == b));
        f->ov = (a ^ b) & (a ^ r) & rs_sign(w);
        f->low = rs_szp(r, w) | ((a ^ b ^ r) & RS_AF) | cf;
        return r;
    default: // ADD, ADC, INC
        if (k == RS_INC) b = 1;
        r = (a + b + (k == RS_ADC ? cf : 0)) & mask;
        if (k != RS_INC) cf = (r < a) | ((k == RS_ADC) & cf & (r == a));
        f->ov = ~(a ^ b) & (a ^ r) & rs_sign(w);
        f->low = rs_szp(r, w) | ((a ^ b ^ r) & RS_AF) | cf;
        return r;
    }
    f->ov = 0;
    f->low = rs_szp(r, w);
    return r;
}

static inline uint32_t rs_shift(const RSOp *op, uint32_t a, unsigned count, RSFlags *f)
{
    count &= 31;
    if (!count) return a;
    unsigned w = op->width, bits = w * 8;
    uint32_t mask = rs_mask(w), sign = rs_sign(w);
    unsigned k = op->kind;
    bool single = (op->opcode & 0xfe) == 0xd0;
    uint32_t r, c;
    if (k < RS_SHL) {
        bool left = k == RS_ROL || k == RS_RCL;
        bool carry = k == RS_RCL || k == RS_RCR;
        unsigned ring = bits + carry;
        uint64_t extended = a;
        if (carry) extended |= (uint64_t)(f->low & RS_CF) << bits;
        unsigned n = count % ring;
        unsigned rot = left ? n : ring - n;
        uint64_t value = (extended << rot) | (extended >> (ring - rot));
        r = value & mask;
        c = carry ? (value >> bits) & 1 : left ? (r & 1) : !!(r & sign);
        // A non-zero count equal to the carry ring length preserves CF
        // and the value. On a 386, OF tracks the final rotation.
        uint32_t ov = left ? (!!(r & sign) ^ c) : !!((r ^ (r << 1)) & sign);
        if (single || (op->mode & RS_386)) f->ov = ov * sign;
        else if (w == 1) f->ov = ov * (k == RS_RCR ? 0x40u : sign);
        else f->ov = count == 1 ? ov * (left ? sign : 1u) : 0;
        f->low = (f->low & ~RS_CF) | c;
        return r;
    }
    if (k == RS_SHL || k == RS_SAL) {
        r = (a << count) & mask;
        c = !!((a << (count - 1)) & sign);
    } else {
        uint32_t v = k == RS_SAR ? rs_sext(a, w) : a;
        c = (v >> (count - 1)) & 1;
        r = k == RS_SAR ? ((int32_t)v >> count) & mask : v >> count;
    }
    if (op->mode & RS_386) {
        bool left = k == RS_SHL || k == RS_SAL;
        // The 386 reuses the carry from an eight-bit shift at 16
        // and 24. The data shift and clock charge still use count.
        if (w == 1 && k != RS_SAR && !(count & 7)) c = (a >> (left ? 0 : 7)) & 1;
        f->ov = (r ^ (left ? c * sign : r << 1)) & sign;
        f->low = rs_szp(r, w) | c | RS_AF;
        return r;
    }
    if (count == 1) f->ov = (a ^ r) & sign;
    // Preserve the machine ABI's choice for architecturally undefined AF.
    unsigned aux = ((k == RS_SHR || k == RS_SAR) && !single && w != 1) ? 0 : RS_AF;
    f->low = rs_szp(r, w) | c | aux;
    return r;
}
#endif
