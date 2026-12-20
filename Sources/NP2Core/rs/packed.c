// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Portable little-endian reference for both MMX and XMM register files.
// All wraparound is unsigned, including the 0x8000 * 0x8000 PMADDWD case.
#include "packed.h"
#include <string.h>

static inline uint64_t lane(const uint8_t *p, unsigned bytes)
{
    uint64_t v = 0;
    memcpy(&v, p, bytes);
    return v;
}

static inline int32_t signed_lane(uint32_t x, unsigned bits)
{
    uint32_t sign = 1u << (bits - 1);
    return (int32_t)((x ^ sign) - sign);
}

static inline uint64_t calc(unsigned op, unsigned bits, uint64_t x, uint64_t y)
{
    switch (op) {
    case RSV_ADD: return x + y;
    case RSV_SUB: return x - y;
    case RSV_EQ: return -(uint64_t)(x == y);
    case RSV_GT: return -(uint64_t)(signed_lane(x, bits) > signed_lane(y, bits));
    case RSV_AVG: return (x + y + 1) >> 1;
    case RSV_UMIN: return x < y ? x : y;
    case RSV_UMAX: return x > y ? x : y;
    case RSV_SMIN: return (int16_t)x < (int16_t)y ? x : y;
    case RSV_SMAX: return (int16_t)x > (int16_t)y ? x : y;
    case RSV_MUL: return x * y;
    case RSV_MULH: return (uint32_t)((int16_t)x * (int16_t)y) >> 16;
    case RSV_MULHU: return (x * y) >> 16;
    case RSV_MADD: return (uint32_t)((int16_t)x * (int16_t)y)
                         + (uint32_t)((int16_t)(x >> 16) * (int16_t)(y >> 16));
    case RSV_UADD: return x + y >= (1u << bits) ? UINT64_MAX : x + y;
    case RSV_USUB: return x < y ? 0 : x - y;
    case RSV_SADD: case RSV_SSUB: {
        int a = signed_lane(x, bits), b = signed_lane(y, bits);
        int v = op == RSV_SADD ? a + b : a - b, limit = 1 << (bits - 1);
        return v < -limit ? -limit : v >= limit ? limit - 1 : v;
    }
    case RSV_AND: return x & y;
    case RSV_ANDN: return ~x & y;
    case RSV_OR: return x | y;
    case RSV_XOR: return x ^ y;
    default: return y;
    }
}

void rs_packed_apply(const RSOp *o, RSVector *dst, const RSVector *src)
{
    unsigned k = o->cc, n = o->width, size = 1u << o->extra;
    if (k == RSV_ZIPL || k == RSV_ZIPH) {
        unsigned off = k == RSV_ZIPH ? n / 2 : 0;
        RSVector out;
        for (unsigned i = 0; i < n / 2; i += size) {
            memcpy(out.lane + 2 * i, dst->lane + off + i, size);
            memcpy(out.lane + 2 * i + size, src->lane + off + i, size);
        }
        memcpy(dst->lane, out.lane, n);
        return;
    }
    if (k == RSV_MOVE || (k >= RSV_AND && k <= RSV_XOR)) size = 8;
    if (k == RSV_MADD) size = 4;
    for (unsigned i = 0; i < n; i += size) {
        uint64_t result = calc(k, 8 * size, lane(dst->lane + i, size), lane(src->lane + i, size));
        memcpy(dst->lane + i, &result, size);
    }
}
