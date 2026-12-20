// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Shared by the decoder, portable lane arithmetic and Arm64 emitter.
// Packed operations never consume integer flags or touch MXCSR.
#ifndef NP2A_RS_PACKED_H
#define NP2A_RS_PACKED_H
#include "isa.h"

enum {
    RSV_UNSUPPORTED, RSV_MOVE, RSV_ADD, RSV_SUB, RSV_AND, RSV_ANDN, RSV_OR, RSV_XOR,
    RSV_EQ, RSV_GT, RSV_AVG, RSV_UMIN, RSV_UMAX, RSV_SMIN, RSV_SMAX,
    RSV_MUL, RSV_MULH, RSV_MULHU, RSV_MADD, RSV_ZIPL, RSV_ZIPH,
    RSV_UADD, RSV_USUB, RSV_SADD, RSV_SSUB
};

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
    if (!table[second].code) return false;
    bool xmm = ((op->mode ^ defaults) & RS_OP32) != 0;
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

typedef struct { uint8_t lane[16]; } RSVector;
void rs_packed_apply(const RSOp *, RSVector *dst, const RSVector *src);
#endif
