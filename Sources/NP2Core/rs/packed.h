// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Shared by the decoder, portable lane arithmetic and Arm64 emitter.
// Integer and floating vector operations share the XMM register bank.
#ifndef NP2A_RS_PACKED_H
#define NP2A_RS_PACKED_H
#include "isa.h"
#include "floating.h"

enum {
    RSV_UNSUPPORTED, RSV_MOVE, RSV_ADD, RSV_SUB, RSV_AND, RSV_ANDN, RSV_OR, RSV_XOR,
    RSV_EQ, RSV_GT, RSV_AVG, RSV_UMIN, RSV_UMAX, RSV_SMIN, RSV_SMAX,
    RSV_MUL, RSV_MULH, RSV_MULHU, RSV_MADD, RSV_ZIPL, RSV_ZIPH,
    RSV_UADD, RSV_USUB, RSV_SADD, RSV_SSUB,
    RSV_ALIGNR, RSV_SHUFW, RSV_SHUFLW, RSV_SHUFHW, RSV_SHUFD, RSV_SHUFPS, RSV_SHUFPD,
    RSV_LSRI, RSV_ASRI, RSV_LSLI,
    // 40h..7fh are legacy SSE encodings for the RS floating-point path.
    RSV_UNALIGNED = 0x40, RSV_ALIGNED, RSV_MEDIA38, RSV_MEDIA3A,
    RSV_LOW64, RSV_HIGH64, RSV_MOVMSK, RSV_COMPARE,
    RSV_LOAD32, RSV_STORE32, RSV_CONVERT32,
    RSV_BYTE_MASK,
    RSV_ANDPS = 0x54, RSV_ANDNPS, RSV_ORPS, RSV_XORPS,
    RSV_MAP38 = 0x80
};

static inline bool rs_xmm_encoding(unsigned cc)
{
    return cc >= RSV_UNALIGNED && cc < RSV_MAP38;
}

static inline bool rs_vector_shift(unsigned cc)
{
    return cc >= RSV_LSRI && cc <= RSV_LSLI;
}

static inline bool rs_shuffle(unsigned cc)
{
    return cc >= RSV_ALIGNR && cc <= RSV_SHUFPD;
}

// Direct opcodes with two XMM operands use the ordinary vector
// bank in a mixed chain. The loop compiler still admits only RS_PACK.
static inline bool rs_chain_vector(const RSOp *o)
{
    return o->kind == RS_PACK || (o->kind == RS_XMM_DIRECT &&
           (o->cc == RSF_RCP || o->cc == RSF_RSQRT || o->cc == RSV_COMPARE ||
            o->cc == RSV_CONVERT32));
}

static inline bool rs_chain_math(const RSOp *o)
{
    return (o->kind == RS_PACK && rs_fp_arithmetic(o->cc)) ||
           (o->kind == RS_XMM_DIRECT && (o->cc == RSV_COMPARE || o->cc == RSV_CONVERT32));
}

static inline bool rs_xmm_aligned(const RSOp *op)
{
    return op->width == 16 && (!op->rep || op->cc == RSV_CONVERT32 ||
                              rs_fp_horizontal_op(op->cc) || rs_shuffle(op->cc)) &&
           op->cc != RSV_UNALIGNED;
}

// Code is the last byte of 0F 38 or 0x100 plus that of 0F 3A.
// Memory widening reads only 2, 4 or 8 bytes. Insertion from memory
// reads just 4 bytes. They stay on the sized bus path.
static inline bool rs_media_short(unsigned code)
{
    unsigned base = code & ~0x10u;
    return (base >= 0x20 && base <= 0x25) || code == 0x121;
}

static inline bool rs_media_masked(unsigned code)
{
    return code == 0x10 || code == 0x14 || code == 0x15;
}

static inline bool rs_media_vector(unsigned code)
{
    return rs_media_masked(code) || rs_media_short(code) ||
           (code >= 0x10c && code <= 0x10e) || code == 0x142 || code == 0x2a;
}

static inline bool rs_decode_media(RSOp *op, unsigned code, unsigned defaults, unsigned m)
{
    if (!rs_media_vector(code) || op->rep || !((op->mode ^ defaults) & RS_OP32)) return false;
    if (m < 0xc0 ? rs_media_short(code) : code == 0x2a) return false;
    op->cc = code < 0x100 ? RSV_MEDIA38 : RSV_MEDIA3A;
    op->extra = code & 255;
    op->width = 16;
    op->kind = RS_PACK;
    return true;
}

static inline bool rs_decode_horizontal(RSOp *op, unsigned sub, bool p66)
{
    // The F2 prefix here selects packed single precision, not a scalar.
    if (sub == 0x140 || sub == 0x141) {
        if (!p66 || op->rep) return false;
        op->cc = RSF_DOT;
        op->extra = sub & 1;
    } else {
        if (p66 ? op->rep != 0 : op->rep != 0xf2) return false;
        if (sub == 0x7c) op->cc = RSF_HADD;
        else if (sub == 0x7d) op->cc = RSF_HSUB;
        else if (sub == 0xd0) op->cc = RSF_ADDSUB;
        else return false;
        op->extra = p66;
    }
    op->width = 16;
    op->kind = RS_PACK;
    return true;
}

static inline bool rs_half_move(unsigned sub)
{
    // MOVLPS/PD, MOVHPS/PD and the two single-precision register forms.
    return sub == 0x12 || sub == 0x13 || sub == 0x16 || sub == 0x17;
}

static inline bool rs_decode_xmm(RSOp *op, unsigned sub, unsigned defaults)
{
    bool arithmetic = rs_fp_arithmetic(sub);
    bool prefix66 = (op->mode ^ defaults) & RS_OP32;
    if ((sub == RSF_RCP || sub == RSF_RSQRT) && !prefix66 && (!op->rep || op->rep == 0xf3)) {
        op->cc = sub;
        op->kind = RS_XMM_DIRECT;
        op->width = 16;
        op->extra = 0;
        return true;
    }
    if (sub == 0xc2 && !(op->rep && prefix66)) {
        op->cc = RSV_COMPARE;
        op->extra = prefix66 || op->rep == 0xf2;
        op->width = 16;
        op->kind = RS_XMM_DIRECT;
        return true;
    }
    if (!arithmetic && !(sub >= 0x54 && sub <= 0x57) &&
        (sub & ~1u) != 0x10 && (sub & ~1u) != 0x28) return false;
    if (op->rep && (prefix66 || (!arithmetic && (sub & ~1u) != 0x10))) return false;
    op->cc = sub < 0x20 ? RSV_UNALIGNED : sub < 0x40 ? RSV_ALIGNED : sub;
    op->extra = prefix66 || op->rep == 0xf2;
    op->width = 16;
    op->kind = RS_PACK;
    return true;
}

static inline bool rs_packed(RSOp *op, unsigned second, unsigned defaults)
{
    static const struct { uint8_t code, log_lane; } table[256] = {
        [0x60] = {RSV_ZIPL, 0}, [0x61] = {RSV_ZIPL, 1}, [0x62] = {RSV_ZIPL, 2},
        [0x64] = {RSV_GT, 0}, [0x65] = {RSV_GT, 1}, [0x66] = {RSV_GT, 2},
        [0x68] = {RSV_ZIPH, 0}, [0x69] = {RSV_ZIPH, 1}, [0x6a] = {RSV_ZIPH, 2},
        [0x6c] = {RSV_ZIPL, 3}, [0x6d] = {RSV_ZIPH, 3}, [0x6f] = {RSV_MOVE, 0},
        [0x74] = {RSV_EQ, 0}, [0x75] = {RSV_EQ, 1}, [0x76] = {RSV_EQ, 2},
        [0x7f] = {RSV_MOVE, 0}, [0xd4] = {RSV_ADD, 3}, [0xd5] = {RSV_MUL, 1},
        [0xd8] = {RSV_USUB, 0}, [0xd9] = {RSV_USUB, 1}, [0xda] = {RSV_UMIN, 0},
        [0xdb] = {RSV_AND, 0}, [0xdc] = {RSV_UADD, 0}, [0xdd] = {RSV_UADD, 1},
        [0xde] = {RSV_UMAX, 0}, [0xdf] = {RSV_ANDN, 0}, [0xe0] = {RSV_AVG, 0},
        [0xe3] = {RSV_AVG, 1}, [0xe4] = {RSV_MULHU, 1}, [0xe5] = {RSV_MULH, 1},
        [0xe8] = {RSV_SSUB, 0}, [0xe9] = {RSV_SSUB, 1}, [0xea] = {RSV_SMIN, 1},
        [0xeb] = {RSV_OR, 0}, [0xec] = {RSV_SADD, 0}, [0xed] = {RSV_SADD, 1},
        [0xee] = {RSV_SMAX, 1}, [0xef] = {RSV_XOR, 0}, [0xf5] = {RSV_MADD, 1},
        [0xf8] = {RSV_SUB, 0}, [0xf9] = {RSV_SUB, 1}, [0xfa] = {RSV_SUB, 2},
        [0xfb] = {RSV_SUB, 3}, [0xfc] = {RSV_ADD, 0}, [0xfd] = {RSV_ADD, 1},
        [0xfe] = {RSV_ADD, 2},
    };
    bool xmm = ((op->mode ^ defaults) & RS_OP32) != 0;
    if ((second == 0x14 || second == 0x15) && !op->rep) {
        // UNPCKL/HPS and UNPCKL/HPD are bit permutations. Use the
        // same portable and AArch64 ZIP paths as PUNPCK on dwords and qwords.
        op->kind = RS_PACK;
        op->width = 16;
        op->cc = second == 0x14 ? RSV_ZIPL : RSV_ZIPH;
        op->extra = xmm ? 3 : 2;
        return true;
    }
    if (second == 0x70 || second == 0xc6 || second == 0x10f) {
        if (op->rep && (xmm || second != 0x70)) return false;
        op->kind = RS_PACK;
        op->width = xmm || op->rep || second == 0xc6 ? 16 : 8;
        if (second == 0x10f) op->cc = RSV_ALIGNR;
        else if (second == 0xc6) op->cc = xmm ? RSV_SHUFPD : RSV_SHUFPS;
        else op->cc = xmm ? RSV_SHUFD : op->rep == 0xf2 ? RSV_SHUFLW :
                      op->rep == 0xf3 ? RSV_SHUFHW : RSV_SHUFW;
        return true;
    }
    if (second >= 256 || !table[second].code) return false;
    if (op->rep) {
        if (op->rep != 0xf3 || xmm || table[second].code != RSV_MOVE) return false;
        xmm = true; // MOVDQU
    }
    if (!xmm && (second == 0x6c || second == 0x6d)) return false;
    op->kind = RS_PACK;
    op->width = xmm ? 16 : 8;
    op->cc = table[second].code;
    op->extra = table[second].log_lane;
    return true;
}

// Keep the 0F 38 opcode in the low seven bits. Only include forms with
// a full-width source, no immediate, no implicit register and no flags.
static inline bool rs_packed38(RSOp *op, unsigned sub, unsigned defaults)
{
    bool xmm = ((op->mode ^ defaults) & RS_OP32) != 0;
    if (op->rep) return false;
    if (!(sub <= 0x0b || (sub >= 0x1c && sub <= 0x1e) ||
          (xmm && (sub == 0x28 || sub == 0x29 || sub == 0x2b ||
                   (sub >= 0x37 && sub <= 0x41))))) return false;
    static const uint8_t lanes[0x42] = {
        [1]=1, [2]=2, [3]=1, [4]=1, [5]=1, [6]=2, [7]=1, [9]=1, [10]=2, [11]=1,
        [0x1d]=1, [0x1e]=2, [0x28]=3, [0x29]=3, [0x2b]=1, [0x37]=3,
        [0x39]=2, [0x3a]=1, [0x3b]=2, [0x3d]=2, [0x3e]=1, [0x3f]=2, [0x40]=2, [0x41]=1
    };
    op->kind = RS_PACK;
    op->width = xmm ? 16 : 8;
    op->cc = RSV_MAP38 | sub;
    op->extra = lanes[sub];
    return true;
}

static inline unsigned rs_vector_extension(unsigned cc)
{
    if (cc == RSV_ALIGNR) return 1;
    if (cc == RSV_MEDIA38 || cc == RSV_MEDIA3A) return 2;
    if (rs_fp_horizontal_op(cc)) return cc == RSF_DOT ? 2 : 8;
    if (cc < RSV_MAP38) return 0;
    unsigned op = cc & 0x7f;
    return op <= 0x1e ? 1 : op == 0x37 ? 4 : 2; // SSSE3, SSE4.2, SSE4.1
}

static inline bool rs_saturating(unsigned cc)
{
    if (cc < RSV_MAP38) return cc >= RSV_UADD && cc <= RSV_SSUB;
    unsigned op = cc & 0x7f;
    return op == 3 || op == 4 || op == 7 || op == 0x2b;
}

typedef struct { uint8_t lane[16]; } RSVector;
unsigned rs_byte_mask(const uint8_t *, unsigned width);
void rs_packed_step(const RSOp *, uint8_t *dst, const uint8_t *src);
void rs_packed_apply(const RSOp *, RSVector *dst, const RSVector *src);
#endif
