/* Wide linear framebuffer mappings. Depth has no colour alias.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "rgba.h"

static void map_rgba(BOOL commit)
{
    unsigned format = g.lock_format, layout = g.lock_layout;
    unsigned flip = format < 4 ? lfb_pair_swap(layout) : 0;
    for (unsigned y = 0; y < g.state.height; ++y) {
        DWORD *video = (DWORD *)((BYTE *)g.rect.pBits + y * g.rect.Pitch);
        unsigned row = mapped_offset(y);
        for (unsigned x = 0; x < g.state.width; ++x) {
            unsigned i = row + (x ^ flip);
            DWORD before = lfb_rgba_encode(video[x], layout, format);
            if (!commit) {
                if (format >= 4) linear.wide[i] = before;
                else linear.narrow[i] = (WORD)before;
            } else {
                DWORD now = format >= 4 ? linear.wide[i] : linear.narrow[i];
                if (now != before) video[x] = lfb_rgba_decode(now, layout, format, g.state.lfb_alpha);
            }
        }
    }
}
