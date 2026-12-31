/* GL_MESA_ycbcr_texture storage on little-endian NT5. Keep the
 * GL_UNSIGNED_SHORT_8_8_MESA representation (UYVY) at every level.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stdint.h>
#include "../../../Sources/NP2Core/rs/voodoo2/channels8.h"

static inline unsigned rs_ycbcr_color(const uint8_t *row, unsigned width, unsigned x)
{
    unsigned i = 2*(x & ~1u);
    // An unpaired sample has no Cr. Use neutral red chroma instead
    // of fetching from the next row (or past the end of the level).
    unsigned cr = (x | 1u) < width ? row[i+2] : 128;
    return rs8_yuv_rgb(row[2*x+1], row[i], cr);
}

// The two low bytes of a pair represent different colour channels.
// Average Y over one footprint, and each chroma channel over two.
static inline void rs_ycbcr_mip(unsigned w, unsigned h, const uint8_t *src,
                                unsigned dw, unsigned dh, uint8_t *dst)
{
    unsigned x, y;
    for (y = 0; y < dh; ++y) {
        const uint8_t *a = src + 2*w*(2*y);
        const uint8_t *b = h > 1 ? a + 2*w : a;
        for (x = 0; x < dw; ++x) {
            unsigned y0 = 4*x+1, y1 = w > 1 ? y0+2 : y0;
            unsigned c0 = 4*(x & ~1u) + 2*(x & 1), c1 = c0+4 < 2*w ? c0+4 : c0;
            *dst++ = (uint8_t)((a[c0] + a[c1] + b[c0] + b[c1] + 2)/4);
            *dst++ = (uint8_t)((a[y0] + a[y1] + b[y0] + b[y1] + 2)/4);
        }
    }
}
