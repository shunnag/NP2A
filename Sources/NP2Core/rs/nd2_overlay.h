// RS-GPU packed video overlay. The scanout mixer sees one surface in
// the local DirectDraw heap. Neither Lock nor a blit reads its pixels
// back from the primary. Copyright (c) 2027 shunnag. MIT licence.
#pragma once

bool nd2_overlay_valid(const ND2State *s, uint32_t base, const ND2Overlay *p)
{
    if (!nd2_scan_valid(s, base) || p->size != sizeof *p || !nd2_rect_yuv(p->format) ||
        !p->width || !p->height || (p->width & 1) || p->width > ND2_OVERLAY_EDGE ||
        p->height > ND2_OVERLAY_EDGE || (p->base & 3) || p->base < ND2_DD_FIRST ||
        (p->pitch & 3) || p->pitch < 2*p->width ||
        !p->columns || p->columns > p->width || p->left > p->width - p->columns ||
        !p->rows || p->rows > p->height || p->top > p->height - p->rows ||
        !p->dest_width || p->dest_width > ND2_OVERLAY_EDGE ||
        !p->dest_height || p->dest_height > ND2_OVERLAY_EDGE ||
        (p->flags & ~ND2_OVERLAY_DEST_KEY) ||
        p->key > (p->flags ? (s->active == ND2_RGB565 ? 0xffff : 0xffffff) : 0)) return false;
    uint64_t end = p->base + (uint64_t)p->height*p->pitch;
    Size m = modes[s->mode];
    unsigned bytes = m.width * m.height * (s->active == ND2_RGB565 ? 2 : 4);
    return end <= ND2_DD_END && (end <= base || p->base >= base + bytes);
}

static unsigned overlay_command(ND2 *d, unsigned op)
{
    if (!d->gpu || !d->output || !nd2_paged(d->state.active)) return UNSUPPORTED;
    ND2Overlay p = {0};
    if (op == ND2_SET_OVERLAY) {
        if (!d->accelerate) return UNSUPPORTED;
        if (d->argb1555 || d->lfb.window || d->swap.request ||
            !nd2_request(d, &p, sizeof p) || !nd2_overlay_valid(&d->state, d->scan_base, &p))
            return INVALID;
        nd2_sync(d);
    } else if (!d->overlay.format) return OK;
    d->overlay = p;
    // Rebuild the old footprint on a move, format change or hide.
    d->composited = false;
    d->dirty = true;
    return OK;
}

static void video_plane(ND2 *d, uint32_t base, unsigned w, unsigned h)
{
    const ND2Overlay *p = &d->overlay;
    if (!p->format) return;
    unsigned x0 = clamp_axis(p->x, w), x1 = clamp_axis((int64_t)p->x + p->dest_width, w);
    unsigned y0 = clamp_axis(p->y, h), y1 = clamp_axis((int64_t)p->y + p->dest_height, h);
    if (x0 >= x1 || y0 >= y1) return;
    // Preserve the original pixel centres when one edge is clipped.
    ScaleTap columns[ND2_OVERLAY_EDGE];
    for (unsigned x = x0; x < x1; ++x)
        columns[x-x0] = scale_tap(x - p->x, p->columns, p->dest_width, true);
    const uint8_t *raw = (const uint8_t *)d->pixels + base;
    const uint8_t *src = (const uint8_t *)d->pixels + p->base + p->top*p->pitch;
    unsigned bytes = d->state.active == ND2_RGB565 ? 2 : 4;
    const ND2Ramp *r = d->ramp;
    for (unsigned y = y0; y < y1; ++y) {
        ScaleTap t = scale_tap(y - p->y, p->rows, p->dest_height, true);
        const uint8_t *a = src + t.first*p->pitch, *b = src + t.second*p->pitch;
        for (unsigned x = x0; x < x1; ++x) {
            unsigned pos = y*w + x;
            if (p->flags & ND2_OVERLAY_DEST_KEY) {
                unsigned bg = 0;
                memcpy(&bg, raw + pos*bytes, bytes);
                if ((bg & 0xffffff) != p->key) continue;
            }
            ScaleTap s = columns[x-x0];
            unsigned l = p->left+s.first, u = p->left+s.second;
            unsigned v = yuv_pixel(a, l, p->format);
            if (s.weight || t.weight)
                v = scale_packed(v, yuv_pixel(a, u, p->format), yuv_pixel(b, l, p->format),
                               yuv_pixel(b, u, p->format), s.weight, t.weight,
                               2*p->dest_width, 2*p->dest_height, 32);
            if (r) v = (r->red[(v>>16)&255] << 16) | (r->green[(v>>8)&255] << 8) | r->blue[v&255];
            d->output[pos] = (d->output[pos] & 0xff000000u) | (v & 0xffffff);
        }
    }
}
