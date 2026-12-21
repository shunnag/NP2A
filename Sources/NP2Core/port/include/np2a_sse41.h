// NP2A | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Intel SDM Vol. 2. Non-arithmetic SSE4.1 data movement, logical tests
// and byte differences. 0x0xx = 0F 38 xx, 0x1xx = 0F 3A xx. Only the
// 32-bit forms. Inputs by value keep overlapping operands independent.
#ifndef NP2A_SSE41_H
#define NP2A_SSE41_H
#include <stdint.h>
#include <string.h>

typedef union {
    uint8_t b[16];
    uint16_t w[8];
    uint32_t d[4];
    uint64_t q[2];
} NP2AMedia;

static inline int np2a_media_expand(unsigned code)
{
    unsigned op = code & ~0x10u;
    return op >= 0x20 && op <= 0x25;
}

static inline int np2a_media_extract(unsigned code)
{
    return code >= 0x114 && code <= 0x117;
}

static inline int np2a_media_insert_gpr(unsigned code)
{
    return code == 0x120 || code == 0x122;
}

// Never read a second byte for PINSRB, or a full vector for PMOVZX.
// INSERTPS has a 4-byte memory source and a selectable register lane.
static inline unsigned np2a_media_size(unsigned code)
{
    if (np2a_media_expand(code)) {
        static const uint8_t size[6] = {8,4,2,8,4,8};
        return size[code & 7];
    }
    if (code == 0x114 || code == 0x120) return 1;
    if (code == 0x115) return 2;
    if (code == 0x116 || code == 0x117 || code == 0x121 || code == 0x122) return 4;
    return 16;
}

static inline unsigned np2a_ptest(NP2AMedia x, NP2AMedia y)
{
    unsigned z = !((x.q[0] & y.q[0]) | (x.q[1] & y.q[1]));
    unsigned c = !((~x.q[0] & y.q[0]) | (~x.q[1] & y.q[1]));
    return (z << 6) | c;
}

static inline uint32_t np2a_media_lane(NP2AMedia x, unsigned code, unsigned imm)
{
    if (code == 0x114) return x.b[imm & 15];
    if (code == 0x115) return x.w[imm & 7];
    return x.d[imm & 3];
}

static inline NP2AMedia np2a_media_vector(NP2AMedia x, NP2AMedia y, NP2AMedia mask,
                                         unsigned code, unsigned imm)
{
    if (np2a_media_expand(code)) {
        unsigned op = code & 7;
        unsigned from = op < 3 ? 1 : op < 5 ? 2 : 4;
        unsigned to = from * (16 / np2a_media_size(code));
        uint64_t sign = (code & 0x10) ? 0 : 1u << (8 * from - 1);
        for (unsigned i = 0; i < 16 / to; i++) {
            uint64_t v = 0;
            memcpy(&v, y.b + i*from, from);
            v = (v ^ sign) - sign;
            memcpy(x.b + i*to, &v, to);
        }
    } else if (code == 0x142) { // MPSADBW
        NP2AMedia result;
        unsigned a = imm & 4, b = (imm & 3) * 4;
        for (unsigned i = 0; i < 8; i++) {
            unsigned sum = 0;
            for (unsigned j = 0; j < 4; j++) {
                int delta = (int)x.b[a+i+j] - y.b[b+j];
                sum += delta < 0 ? -delta : delta;
            }
            result.w[i] = (uint16_t)sum;
        }
        return result;
    } else if (code == 0x120) x.b[imm & 15] = y.b[0];
    else if (code == 0x122) x.d[imm & 3] = y.d[0];
    else if (code == 0x121) {
        x.d[(imm >> 4) & 3] = y.d[(imm >> 6) & 3];
        for (unsigned i = 0; i < 4; i++) if (imm & (1u << i)) x.d[i] = 0;
    } else if (code == 0x2a) return y; // MOVNTDQA
    else {
        unsigned bytes = code == 0x10 ? 1 : code == 0x10e ? 2 :
                         code == 0x14 || code == 0x10c ? 4 : 8;
        for (unsigned i = 0; i < 16 / bytes; i++) {
            unsigned take = code < 0x100 ? mask.b[(i+1)*bytes-1] >> 7 : (imm >> i) & 1;
            if (take) memcpy(x.b + i*bytes, y.b + i*bytes, bytes);
        }
    }
    return x;
}
#endif
