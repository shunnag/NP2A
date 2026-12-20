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

static inline int16_t signed_word(int32_t value)
{
    return value < INT16_MIN ? INT16_MIN : value > INT16_MAX ? INT16_MAX : (int16_t)value;
}

static void apply38(unsigned sub, unsigned size, unsigned n, RSVector *d, const RSVector *s)
{
    // Keep both operands intact for self-aliasing and horizontal pairs.
    RSVector z = {0};
    if (sub == 0) {
        for (unsigned i = 0; i < n; i++) {
            unsigned index = s->lane[i];
            z.lane[i] = index & 128 ? 0 : d->lane[index & (n-1)];
        }
    } else if (sub == 0x41) {
        uint32_t min = UINT16_MAX, index = 0;
        for (unsigned i = 0; i < 8; i++) {
            uint32_t value = (uint32_t)lane(s->lane + 2*i, 2);
            if (value < min) { min = value; index = i; }
        }
        uint32_t pair = min | (index << 16);
        memcpy(z.lane, &pair, 4);
    } else for (unsigned i = 0; i < n; i += size) {
        uint64_t x = lane(d->lane+i, size), y = lane(s->lane+i, size);
        uint64_t result = 0;
        switch (sub) {
        case 1: case 2: case 3: case 5: case 6: case 7: {
            const uint8_t *p = (i < n/2 ? d : s)->lane + (2*i % n);
            uint64_t a = lane(p, size), b = lane(p + size, size);
            if (sub == 3 || sub == 7)
                result = signed_word((int16_t)a + (sub == 3 ? (int16_t)b : -(int16_t)b));
            else result = sub <= 3 ? a + b : a - b;
            break;
        }
        case 4: result = signed_word(d->lane[i] * (int8_t)s->lane[i] +
                                     d->lane[i+1] * (int8_t)s->lane[i+1]); break;
        case 8: case 9: case 10:
            result = !y ? 0 : y & (1u << (8*size-1)) ? -x : x;
            break;
        case 11:
            result = (uint32_t)((int16_t)x * (int16_t)y + 0x4000) >> 15;
            break;
        case 0x1c: case 0x1d: case 0x1e:
            result = y & (1u << (8*size-1)) ? -y : y;
            break;
        case 0x28: result = (int64_t)(int32_t)x * (int32_t)y; break;
        case 0x29: result = -(uint64_t)(x == y); break;
        case 0x2b: {
            const uint8_t *p = (i < n/2 ? d : s)->lane + (2*i % n);
            int32_t a = (int32_t)lane(p, 4);
            result = a < 0 ? 0 : a > 65535 ? 65535 : a;
            break;
        }
        case 0x37: result = -(uint64_t)((int64_t)x > (int64_t)y); break;
        case 0x38: case 0x39: case 0x3c: case 0x3d:
            result = (signed_lane((uint32_t)x, 8*size) < signed_lane((uint32_t)y, 8*size))
                     == (sub < 0x3c) ? x : y;
            break;
        case 0x3a: case 0x3b: case 0x3e: case 0x3f:
            result = (x < y) == (sub < 0x3c) ? x : y;
            break;
        case 0x40: result = x * y; break;
        }
        memcpy(z.lane + i, &result, size);
    }
    memcpy(d->lane, z.lane, n);
}

void rs_packed_apply(const RSOp *o, RSVector *dst, const RSVector *src)
{
    unsigned k = o->cc, n = o->width, size = 1u << o->extra;
    if (k >= RSV_MAP38) {
        apply38(k & 0x7f, size, n, dst, src);
        return;
    }
    if (rs_shuffle(k)) {
        // Snapshot both sources. A shuffle is a parallel assignment.
        RSVector z = {0};
        unsigned control = o->imm;
        if (k == RSV_ALIGNR) {
            for (unsigned i = 0; i < n; i++) {
                unsigned pos = i + control;
                if (pos < n) z.lane[i] = src->lane[pos];
                else if (pos < 2*n) z.lane[i] = dst->lane[pos-n];
            }
        } else {
            unsigned bytes = k == RSV_SHUFPD ? 8 : k >= RSV_SHUFD ? 4 : 2;
            unsigned base = k == RSV_SHUFHW ? 8 : 0;
            unsigned bits = bytes == 8 ? 1 : 2;
            unsigned count = 1u << bits;
            memcpy(z.lane, src->lane, n);
            for (unsigned i = 0; i < count; ++i) {
                const RSVector *x = k >= RSV_SHUFPS && i < count/2 ? dst : src;
                unsigned lane = (control >> (i*bits)) & (count-1);
                memcpy(z.lane + base + bytes*i, x->lane + base + bytes*lane, bytes);
            }
        }
        memcpy(dst->lane, z.lane, n);
        return;
    }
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
