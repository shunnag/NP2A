// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Scalar extensions for the virtual IA-32 profile. All shifts have
// explicit domains, including counts of zero and out-of-range indexes.
#ifndef NP2A_RS_BITS_H
#define NP2A_RS_BITS_H
#include "integer.h"
#if defined(__aarch64__) && defined(__ARM_FEATURE_CRC32)
#include <arm_acle.h>
#endif

static inline uint32_t rs_low_bits(unsigned n)
{
    return n >= 32 ? UINT32_MAX : (1u << n) - 1;
}

static inline uint32_t rs_bextr(uint32_t input, uint32_t control)
{
    unsigned start = control & 255;
    return start >= 32 ? 0 : (input >> start) & rs_low_bits((control >> 8) & 255);
}

static inline uint32_t rs_bzhi(uint32_t input, uint32_t index)
{
    return input & rs_low_bits(index & 255);
}

static inline uint32_t rs_permute(uint32_t x, uint32_t mask, bool deposit)
{
    if (!mask) return 0;
    // A contiguous field only needs a mask and a shift.
    unsigned bit = __builtin_ctz(mask);
    uint32_t field = mask >> bit;
    if (!(field & (field + 1))) return deposit ? (x << bit) & mask : (x >> bit) & field;
    uint32_t value = 0, to = 1;
    do {
        uint32_t from = mask & (0u - mask);
        if (deposit) value |= (x & to) ? from : 0;
        else value |= (x & from) ? to : 0;
        to <<= 1;
        mask &= mask - 1;
    } while (mask);
    return value;
}

static inline uint32_t rs_count(unsigned op, uint32_t value, unsigned w, RSFlags *flags)
{
    unsigned n;
    if (op == 0xb8) n = __builtin_popcount(value);
    else if (!value) n = 8 * w;
    else if (op == 0xbc) n = __builtin_ctz(value);
    else n = __builtin_clz(value) - (32 - 8 * w);
    flags->low = (!n ? RS_ZF : 0) | (op != 0xb8 && !value ? RS_CF : 0);
    flags->ov = 0;
    return n;
}

static inline uint32_t rs_adx(uint32_t x, uint32_t y, bool of, RSFlags *flags)
{
    uint64_t sum = (uint64_t)x + y + (of ? !!flags->ov : flags->low & RS_CF);
    if (of) flags->ov = (uint32_t)(sum >> 32);
    else flags->low = (flags->low & ~RS_CF) | (uint32_t)(sum >> 32);
    return (uint32_t)sum;
}

static inline uint32_t rs_crc32c(uint32_t crc, uint32_t x, unsigned w)
{
#if defined(__aarch64__) && defined(__ARM_FEATURE_CRC32)
    if (w == 4) return __crc32cw(crc, x);
    if (w == 2) return __crc32ch(crc, (uint16_t)x);
    return __crc32cb(crc, (uint8_t)x);
#else
    crc ^= x & rs_mask(w);
    for (unsigned i = 0; i < w * 8; ++i)
        crc = (crc >> 1) ^ ((0u - (crc & 1)) & 0x82f63b78u);
    return crc;
#endif
}
#endif
