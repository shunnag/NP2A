/* Video cable between the 2D card and the monitor. The lab wires
 * fbiInit0[0]=0 to the 2D input as in the default Glide CVG setup.
 * Only the primary may drive the output. No DAC, PLL or analogue timing.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_MONITOR_H
#define RS_V2_MONITOR_H
#include "raster.h"

typedef struct {
    uint32_t pixels[1024 * 768]; /* little-endian BGRX for the Mac port */
    unsigned width, height, stride, words, front;
    uint64_t generation[2];
    bool dirty, resized;
} V2Monitor;

/* 1: show the SLI pair, 0: keep using the original 2D output,
 * -1: resume 2D and force the port to publish even a static desktop. */
static int v2_monitor(V2Monitor *m, const V2Card *a)
{
    V2Surface s;
    m->dirty = m->resized = false;
    if (!a || !(a->reg[V2_INIT0/4] & V2_3D) ||
        (a->reg[V2_INIT1/4] & (V2_OUTPUT | V2_VIDEO_RESET | V2_VIDEO_BLANK)) != V2_OUTPUT ||
        (a[1].reg[V2_INIT1/4] & V2_OUTPUT) || !v2_linked(a, a+1) ||
        !v2_surface(a, &s) || s.height > 768) {
        bool restore = m->width != 0;
        m->width = m->height = 0;
        return restore ? -1 : 0;
    }
    m->resized = s.width != m->width || s.height != m->height;
    /* FIFO, texture, Z-only and hidden colour writes can span several
       refreshes. They never invalidate the visible buffer by themselves. */
    if (!m->resized && m->front == a->front && m->stride == s.stride && m->words == s.words &&
        m->generation[0] == a[0].generation[a->front] &&
        m->generation[1] == a[1].generation[a->front]) return 1;
    m->dirty = true;
    m->front = a->front;
    m->stride = s.stride;
    m->words = s.words;
    for (unsigned i = 0; i < 2; ++i) m->generation[i] = a[i].generation[a->front];
    m->width = s.width;
    m->height = s.height;
    /* Read the live front buffers in scan order, not the LFB that
       the guest used for the separate 800x600 GDI check. */
    for (unsigned y = 0; y < s.height; ++y) {
        const V2Card *c = a + (y & 1);
        const uint16_t *row = c->frame + v2_index(&s, c->front, 0, y);
        uint32_t *dst = m->pixels + y * s.width;
        for (unsigned x = 0; x < s.width; ++x) {
            unsigned r = row[x] >> 11, g = (row[x] >> 5) & 63, b = row[x] & 31;
            dst[x] = (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) |
                     (b << 3) | (b >> 2);
        }
    }
    return 1;
}
#endif
