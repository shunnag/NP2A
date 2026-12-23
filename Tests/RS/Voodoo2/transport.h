/* Test producer: register and memory packets in the uppermost 64 KiB of each FBI.
 * No ROMs, guest-provided offsets or application entry points.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_TRANSPORT_H
#define RS_V2_TRANSPORT_H
#include "scene.h"

enum { V2_RING_BASE = 0x3f0000, V2_RING_WORDS = 0x10000 / 4 };

static void v2_fifo_setup(V2Stream *out, bool manual)
{
    out->n = 0;
    v2_push(out, V2_CMD_BASE, (1023u << 16) | (V2_RING_BASE >> 12));
    v2_push(out, V2_CMD_READ, V2_RING_BASE);
    v2_push(out, V2_CMD_MIN, V2_RING_BASE - 4);
    v2_push(out, V2_CMD_MAX, V2_RING_BASE - 4);
    v2_push(out, V2_CMD_DEPTH, 0);
    v2_push(out, V2_CMD_HOLES, 0);
    v2_push(out, V2_INIT7, V2_EN | V2_OFFSCREEN | (manual ? V2_MANUAL : 0));
}

/* Preserve ordering. Use packet 1 for contiguous registers, 4 for gaps
   within a 14-register window and 5 for pixel and texel spans. */
static unsigned v2_pack(V2Stream *out, const V2Stream *draw, bool manual)
{
    v2_fifo_setup(out, manual);
    unsigned ptr = 0;
    for (unsigned i = 0; i < draw->n;) {
        const V2Write *w = draw->words + i;
        unsigned base = w->offset, n = 1, mask = 1;
        bool memory = base >= V2_LFB;
        if (base & 3) abort();
        if (memory) {
            unsigned limit = base >= V2_TEX ? 2 * V2_TEX : V2_TEX;
            if (base >= limit) abort();
            while (i + n < draw->n && n < V2_RING_WORDS - 3 && w[n].offset == base + 4*n &&
                   w[n].offset < limit) n++;
        } else {
            if (base >= 0x4000) abort();
            while (i + n < draw->n && w[n].offset > w[n-1].offset && w[n].offset - base < 14*4) {
                mask |= 1u << ((w[n].offset - base) / 4);
                n++;
            }
        }
        if (ptr + n + 2 + memory > V2_RING_WORDS) {
            v2_push(out, V2_CMD + ptr*4, (V2_RING_BASE << 4) | 0x18); /* local jump */
            if (manual) v2_push(out, V2_CMD_BUMP, ptr + 1);
            ptr = 0;
        }
        if (memory) {
            uint32_t space = base >= V2_TEX ? 3 : 2;
            v2_push(out, V2_CMD + (ptr++)*4, (space << 30) | (n << 3) | 5);
            v2_push(out, V2_CMD + (ptr++)*4, base);
        } else {
            uint32_t packet = mask == (1u << n) - 1 ? (n << 16) | 0x8001 : (mask << 15) | 4;
            v2_push(out, V2_CMD + (ptr++)*4, packet | (base << 1));
        }
        for (unsigned j = 0; j < n; ++j) v2_push(out, V2_CMD + (ptr++)*4, w[j].value);
        i += n;
    }
    if (manual && ptr) v2_push(out, V2_CMD_BUMP, ptr);
    v2_push(out, V2_INIT7, 0);
    return V2_RING_BASE + ptr*4;
}

#endif
