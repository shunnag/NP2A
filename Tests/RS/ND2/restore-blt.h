// NP2A-RS | Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
// The DirectDraw runtime may have cached capabilities before a state
// was moved to an older core. A declined blit is eligible for local
// execution only if a required feature has actually gone away.
#ifndef NP2A_RS_RESTORE_BLT_H
#define NP2A_RS_RESTORE_BLT_H

static bool missing_blt_feature(const ND2Rect *q, unsigned seven, unsigned eight)
{
    if ((q->operation & (ND2_RECT_MIRROR_X | ND2_RECT_MIRROR_Y)) &&
        !nd2_features7(seven, ND2_DD_MIRROR)) return true;
    if (q->width >> 16 && !nd2_features7(seven, ND2_DD_STRETCH)) return true;
    if (nd2_dual_key(q->version)) return !nd2_features8(eight, ND2_DD_DUAL_KEY);
    if (q->version == ND2_RECT_DEST_KEYED || q->version == ND2_RECT_DD_SCALE_DEST)
        return !nd2_features8(eight, ND2_DD_DEST_KEY);
    if (q->version == ND2_RECT_KEYED || q->version == ND2_RECT_DD_SCALE_KEYED)
        return !nd2_features7(seven, ND2_DD_SOURCE_KEY);
    return false;
}

static inline uint32_t blt_value(const uint8_t *p, unsigned step)
{
    uint32_t v = 0;
    if (step == 2) __builtin_memcpy(&v, p, 2);
    else __builtin_memcpy(&v, p, 4);
    return v;
}

// Called under rs_blt's lock, after video_surface has checked both
// allocations and crops. Only equal-size, unreflected copies may overlap.
// Preserve X on writes but ignore it in both RGB comparisons.
static bool restore_blt(uint8_t *out, const uint8_t *in, const ND2Rect *q,
                        unsigned step, unsigned second)
{
    unsigned w = q->width & 65535u, h = q->height & 65535u;
    unsigned sw = q->width >> 16, sh = q->height >> 16;
    if (!w || !h || w > ND2_GPU_LARGE_EDGE || h > ND2_GPU_LARGE_EDGE ||
        sw > ND2_GPU_LARGE_EDGE || sh > ND2_GPU_LARGE_EDGE || (!sw != !sh) ||
        (step != 2 && step != 4)) return false;
    unsigned mx = q->operation & ND2_RECT_MIRROR_X, my = q->operation & ND2_RECT_MIRROR_Y;
    bool dual = nd2_dual_key(q->version);
    bool src = dual || q->version == ND2_RECT_KEYED || q->version == ND2_RECT_DD_SCALE_KEYED;
    bool dst = dual || q->version == ND2_RECT_DEST_KEYED || q->version == ND2_RECT_DD_SCALE_DEST;
    unsigned mask = step == 2 ? 0xffffu : 0xffffffu;
    unsigned key = q->color & mask, bg = dual ? second & mask : key;
    bool reverse = !sw && !mx && !my && q->source.base == q->target.base && out > in;
    for (unsigned row = 0; row < h; ++row) {
        unsigned y = reverse ? h-1-row : row;
        unsigned iy = sh ? nd2_dd_sample(y, sh, h, mx || my, 0) : y;
        const uint8_t *s = in + iy * q->source.pitch;
        uint8_t *d = out + (my ? h-1-y : y) * q->target.pitch;
        for (unsigned col = 0; col < w; ++col) {
            unsigned x = reverse ? w-1-col : col;
            unsigned ix = sw ? nd2_dd_sample(x, sw, w, mx || my, 1) : x;
            const uint8_t *from = s + ix * step;
            uint8_t *to = d + (mx ? w-1-x : x) * step;
            uint32_t v = blt_value(from, step);
            if (src && (v & mask) == key) continue;
            if (dst && (blt_value(to, step) & mask) != bg) continue;
            if (step == 2) __builtin_memcpy(to, &v, 2);
            else __builtin_memcpy(to, &v, 4);
        }
    }
    return true;
}

#endif
