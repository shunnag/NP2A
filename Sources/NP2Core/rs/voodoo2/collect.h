// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Only active while executing a single cmdFifoBump on the core thread.
// A link can share one submission only when both cards produce identical
// setup results. Their framebuffers remain physically separate.
#ifndef RS_V2_COLLECT_H
#define RS_V2_COLLECT_H
#include "metal.h"
#include <stddef.h>

typedef struct {
    RSv2Surface surface;
    unsigned count, expected;
    bool cleared;
    uint8_t saved[2][offsetof(V2Card, frame)];
    RSv2Triangle tris[RS_V2_TRIANGLES];
    RSv2Color colors[RS_V2_TRIANGLES];
    uint16_t texels[RS_V2_TEXELS];
} V2Work;

static V2Work *v2_collect;

// A batch must use one immutable RGB565 image. A card can map it
// across the end of either TMU. A differing SLI copy needs the CPU.
static bool v2_collect_texels(V2Work *w, const V2Card *c, RSv2Surface *target)
{
    if (c->trex[0][1] & (1u << 18)) return false; // readback diagnostic
    unsigned unit = (c->mode[0] & 0x001ff000) == 0;
    target->texture_mode = c->mode[unit];
    if ((target->texture_mode & 0xf00) != V2_565 || c->texbase[unit] >= V2_WORDS ||
        !v2_square_base(c->lod[unit]) || (c->lod[unit] & 63)) return false;
    unsigned off = 0, from = c->texbase[unit];
    while (off < RS_V2_TEXELS) {
        unsigned n = RS_V2_TEXELS - off;
        if (n > V2_WORDS - from) n = V2_WORDS - from;
        const uint16_t *src = c->texture[unit] + from;
        if (w->expected) {
            if (memcmp(w->texels+off, src, n*sizeof(*src))) return false;
        } else memcpy(w->texels+off, src, n*sizeof(*src));
        off += n;
        from = 0;
    }
    return true;
}

static bool v2_record(V2Card *c, const V2Surface *s, const V2Point *v)
{
    V2Work *w = v2_collect;
    if (!v) {
        if (w->cleared) return false;
        RSv2Surface target = {s->width, s->height, s->stride, s->step, v2_rgb(c->reg[V2_COLOR1/4]),
                              (uint16_t)c->reg[V2_ZA/4], 0, (c->reg[V2_FBZ/4] >> 5) & 7u,
                              v2_modulation(c->reg[V2_COLOR_PATH/4]),
                              c->reg[V2_FBZ/4] & V2_STIPPLE_ENABLE ? ~c->reg[V2_STIPPLE/4] : 0};
        if (c->reg[V2_COLOR_PATH/4] != V2_CLAMP && !v2_collect_texels(w, c, &target)) return false;
        if (w->expected && memcmp(&w->surface, &target, sizeof target)) return false;
        w->cleared = true;
        w->surface = target;
        return true;
    }
    if (!w->cleared || w->count == RS_V2_TRIANGLES) return false;
    for (int j = 0; j < 3; ++j) {
        if ((unsigned)v[j].x > s->width*16 || (unsigned)v[j].y > s->height*16) return false;
    }
    RSv2Triangle tri;
    RSv2Color color;
    tri.x0 = v[0].x; tri.y0 = v[0].y;
    tri.x1 = v[1].x; tri.y1 = v[1].y;
    tri.x2 = v[2].x; tri.y2 = v[2].y;
    for (int j = 0; j < 4; ++j) {
        unsigned first = w->surface.texture_mode && j < 3 ? V2_S : V2_RED;
        const uint32_t *reg = c->reg + first/4 + j;
        tri.start[j] = (int32_t)reg[0];
        tri.dx[j] = (int32_t)reg[8];
        tri.dy[j] = (int32_t)reg[16];
        // The Metal RGB iterators use modular 32-bit arithmetic. Bound
        // their signed result at all extrema. Texture coordinates and Z use 64 bits.
        if (j < 3 && w->surface.combine) {
            const uint32_t *rgb = c->reg + V2_RED/4 + j;
            color.start[j] = (int32_t)rgb[0];
            color.dx[j] = (int32_t)rgb[8];
            color.dy[j] = (int32_t)rgb[16];
        }
        if (j < 3 && (first == V2_RED || w->surface.combine)) for (int k = 0; k < 3; ++k) {
            int64_t component = v2_raw_plane(c, V2_RED + 4*j, v[k].x - v[0].x, v[k].y - v[0].y);
            if (component < INT32_MIN || component > INT32_MAX) return false;
        }
    }
    if (w->expected) {
        if (w->count >= w->expected || memcmp(w->tris + w->count, &tri, sizeof tri)) return false;
        if (w->surface.combine && memcmp(w->colors + w->count, &color, sizeof color)) return false;
    } else {
        w->tris[w->count] = tri;
        if (w->surface.combine) w->colors[w->count] = color;
    }
    w->count++;
    return true;
}
#endif
