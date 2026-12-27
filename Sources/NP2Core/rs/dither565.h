// CVG RGB565 quantization for triangles and linear framebuffer writes.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include <stdint.h>
#include <stdbool.h>

// The 4x4 dither recovers all eight input bits on a flat patch. Scale
// into 0..31 and 0..63 *before* adding the threshold so white cannot wrap.
// See also MAME's hardware measurements in video/voodoo_render.h.
static inline uint16_t v2_dither(uint32_t rgb, unsigned x, unsigned y, bool small)
{
    static const uint8_t threshold[16] = {0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5};
    // The 2x2 mode uses its own thresholds (MAME's Voodoo video RAM
    // tests), not the upper left quadrant of the 4x4 Bayer matrix.
    static const uint8_t fine[4] = {8, 10, 11, 9};
    unsigned n = small ? fine[(x & 1) + 2 * (y & 1)]
                       : threshold[(x & 3) + 4 * (y & 3)];
    unsigned r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    r = (r * 2 - r / 16 + r / 128 + n) / 16;
    b = (b * 2 - b / 16 + b / 128 + n) / 16;
    g = (g * 4 - g / 16 + g / 64 + n) / 16;
    return (uint16_t)((r << 11) | (g << 5) | b);
}
