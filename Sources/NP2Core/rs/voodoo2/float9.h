// CPU and NT5 offscreen floating-point colour handling.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include <stdint.h>
#include <string.h>
#include "stream.h"

// Expand binary16 directly, including signed zero and subnormals. A
// declaration may be unaligned and must not require a native half type.
static inline float rs8_half(uint16_t h)
{
    unsigned sign = (h & 0x8000u) << 16, exponent = h >> 10 & 31;
    unsigned fraction = h & 1023;
    if (!exponent) return (float)fraction * (sign ? -0x1p-24f : 0x1p-24f);
    unsigned e = exponent == 31 ? 255 : exponent + 112;
    uint32_t bits = sign | (e << 23) | (fraction << 13);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static inline float rs8_read_channel(const uint8_t *src, unsigned size)
{
    if (size == 2) {
        uint16_t half;
        memcpy(&half, src, 2);
        return rs8_half(half);
    }
    float value;
    memcpy(&value, src, 4);
    return value;
}

static inline void rs8_write_channel(uint8_t *dst, unsigned size, float value)
{
    if (size == 2) {
        uint32_t word;
        memcpy(&word, &value, 4);
        uint16_t half = rs8_pack_half(word);
        memcpy(dst, &half, 2);
    } else memcpy(dst, &value, 4);
}
