/* Glide 3 palette extension. The hardware table has 24 bits per index.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stdint.h>

// Pack the upper six bits of each ARGB input channel in A:R:G:B order.
// Keep the physical words even when a partial upload changes formats.
static inline uint32_t palette_pack6(uint32_t color)
{
    return ((color & 0xfc000000u) >> 8) | ((color & 0x00fc0000u) >> 6) |
           ((color & 0x0000fc00u) >> 4) | ((color & 0x000000fcu) >> 2);
}

static inline uint32_t palette_expand6(uint32_t word)
{
    uint32_t hi = ((word & 0xfc0000u) << 8) | ((word & 0x03f000u) << 6) |
                  ((word & 0x000fc0u) << 4) | ((word & 0x00003fu) << 2);
    return hi | ((hi >> 6) & 0x03030303u);
}
