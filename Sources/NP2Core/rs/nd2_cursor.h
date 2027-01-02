// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The NPDISP 0.3 Windows 2000 pointer protocol. Included by nd2.c.
// All pointer pixels are separate from the linear framebuffer. A GDI
// screen-to-memory copy must never pick up our mouse pointer.
#ifndef NP2A_RS_ND2_CURSOR_H
#define NP2A_RS_ND2_CURSOR_H

enum { SET_SHAPE = 1, MOVE = 2, HIDE = 3, CLEAR = 4, SET_ALPHA = 5 };
enum { ALPHA = 0x2000, MONO = 0x0101, BGR24 = 0x1801, BGRX = 0x2001 };

typedef struct {
    uint32_t version, size, command, operation;
    int32_t x, y;
    uint32_t offset, bytes;
} PointerCommand;
_Static_assert(sizeof(PointerCommand) == 32 && sizeof(ND2Pointer) == 16,
               "review NPDISP pointer ABI");

// The AND plane and monochrome XOR rows are padded to whole words.
// Colour XOR rows are padded to DWORDs. Only alpha uses the wire pitch.
static inline unsigned mask_pitch(unsigned width)
{
    return (width + 15) / 16 * 2;
}

static inline unsigned xor_pitch(const ND2Pointer *p)
{
    if (p->format == MONO) return mask_pitch(p->width);
    return (p->width * (p->format >> 8) + 31) / 32 * 4;
}

unsigned nd2_pointer_size(const ND2Pointer *p)
{
    unsigned w = p->width, h = p->height;
    if (!w || w > 256 || !h || h > 256 || p->hot_x >= w || p->hot_y >= h) return 0;
    if (p->format == ALPHA) return p->pitch == w * 4 ? w * h * 4 : 0;
    if (p->format != MONO && p->format != BGR24 && p->format != BGRX) return 0;
    return (mask_pitch(w) + xor_pitch(p)) * h;
}

static void move_pointer(ND2 *d, unsigned x, unsigned y)
{
    ND2Pointer *p = &d->cursor;
    if (p->x == x && p->y == y) return;
    p->x = (uint16_t)x;
    p->y = (uint16_t)y;
    if (d->shape) d->dirty = true;
}

static unsigned pointer_command(ND2 *d, unsigned command)
{
    PointerCommand q;
    uint32_t address = d->state.address;
    if (!d->pointer) return UNSUPPORTED;
    if (!fetch(d, address, &q, sizeof q) || q.version != COMMAND_VERSION || q.command != command ||
        q.size < sizeof q || q.size - 1 > UINT32_MAX - address) return INVALID;
    if (q.operation == SET_SHAPE || q.operation == SET_ALPHA) {
        // The 12-byte shape header begins at hot_x. Snapshot the entire
        // payload before retiring the old shape, even across page faults.
        ND2Pointer next = {.x = UINT16_MAX, .y = UINT16_MAX};
        if (q.x >= 0) {
            unsigned limit = q.operation == SET_ALPHA ? UINT16_MAX - 1 : UINT16_MAX;
            if ((unsigned)q.x > limit || (unsigned)q.y > limit) return INVALID;
            next.x = (uint16_t)q.x;
            next.y = (uint16_t)q.y;
        }
        if (q.offset < sizeof q || q.offset > q.size || q.bytes > q.size - q.offset ||
            (q.operation == SET_ALPHA && q.bytes != q.size - q.offset) ||
            q.bytes < 12 || !fetch(d, address + q.offset, (uint8_t *)&next + 4, 12)) return INVALID;
        unsigned bytes = nd2_pointer_size(&next);
        if (!bytes || (q.operation == SET_ALPHA) != (next.format == ALPHA)) return UNSUPPORTED;
        if (q.bytes != 12 + bytes) return INVALID;
        uint8_t *shape = malloc(bytes);
        if (!shape) return UNSUPPORTED;
        for (unsigned i = 0; i < bytes; i += ND2_PAGE) {
            unsigned n = bytes - i < ND2_PAGE ? bytes - i : ND2_PAGE;
            if (!fetch(d, address + q.offset + 12 + i, shape + i, n)) {
                free(shape);
                return INVALID;
            }
        }
        free(d->shape);
        d->shape = shape;
        d->cursor = next;
        d->dirty = true;
        return OK;
    }
    if (q.size != sizeof q) return INVALID;
    switch (q.operation) {
    case MOVE:
        if ((uint32_t)q.x > UINT16_MAX || (uint32_t)q.y > UINT16_MAX) return INVALID;
        move_pointer(d, q.x, q.y);
        break;
    case HIDE:
        move_pointer(d, UINT16_MAX, UINT16_MAX);
        break;
    case CLEAR:
        free(d->shape);
        d->shape = NULL;
        d->cursor = (ND2Pointer){0};
        d->dirty = true;
        break;
    default: return UNSUPPORTED;
    }
    return OK;
}

// Windows SPS_ALPHA and AC_SRC_ALPHA supply premultiplied BGRA.
static inline unsigned blend_pointer(unsigned src, unsigned dst, unsigned scale)
{
    unsigned v = (src & 255) + ((dst & 255) * scale + 127) / 255;
    return v > 255 ? 255 : v;
}

static unsigned pointer_pixel(const ND2 *d, unsigned x, unsigned y, uint32_t bg)
{
    const ND2Pointer *p = &d->cursor;
    const uint8_t *bits = d->shape;
    if (p->format == ALPHA) {
        const uint8_t *s = bits + y * p->pitch + 4 * x;
        unsigned scale = 255 - s[3];
        return blend_pointer(s[0], bg, scale) |
               (blend_pointer(s[1], bg >> 8, scale) << 8) |
               (blend_pointer(s[2], bg >> 16, scale) << 16);
    }
    unsigned pitch = mask_pitch(p->width);
    unsigned mask = 128u >> (x & 7);
    unsigned value = (bits[y * pitch + x / 8] & mask) ? bg & 0xffffff : 0;
    bits += p->height * pitch + y * xor_pitch(p);
    if (p->format == MONO) return (bits[x / 8] & mask) ? value ^ 0xffffff : value;
    bits += (p->format == BGR24 ? 3 : 4) * x;
    return value ^ (bits[0] | (bits[1] << 8) | (bits[2] << 16));
}

// Approximate the SST-1 four-tap video filter in 565 code space. The
// default 08:04:08 thresholds correspond to a single step per channel.
// Anchor the window at its second pixel and don't sample beyond an edge.
// Keep the expanded low bits until the DAC lookup, even on flat fields.
static inline unsigned filter_channel(unsigned left, unsigned center, unsigned right,
                                      unsigned next, unsigned shift)
{
    // The unsigned difference is in [0,2] for center-1 through center+1.
    if (left + 1 - center > 2) left = center;
    if (right + 1 - center > 2) right = next = center;
    else if (next + 1 - center > 2) next = center;
    unsigned scale = shift == 2 ? 33 : 65;
    return ((left * scale >> shift) + (center * scale >> shift) +
            (right * scale >> shift) + (next * scale >> shift) + 2) >> 2;
}

static inline unsigned video_word(const uint8_t *p)
{
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
}

static inline uint32_t filter_pixel(unsigned a, unsigned b, unsigned c, unsigned e, bool argb1555)
{
    unsigned r = argb1555 ? 10 : 11, mask = argb1555 ? 31 : 63;
    unsigned red = filter_channel((a >> r) & 31, (b >> r) & 31, (c >> r) & 31, (e >> r) & 31, 2);
    unsigned green = filter_channel((a >> 5) & mask, (b >> 5) & mask,
                                    (c >> 5) & mask, (e >> 5) & mask, argb1555 ? 2 : 4);
    unsigned blue = filter_channel(a & 31, b & 31, c & 31, e & 31, 2);
    return (red << 16) | (green << 8) | blue;
}

static void smooth16(uint32_t *restrict out, const uint8_t *restrict src, const ND2Ramp *ramp,
                     unsigned first, unsigned last, unsigned width, unsigned count, bool argb1555)
{
    // A byte store can also affect the two pixels before it and one
    // after it. Clamp the taps at the ends of each physical scanline.
    if (first >= last) return;
    first = first > 2 ? first - 2 : 0;
    if (last < count) ++last;
    unsigned i = first;
    for (unsigned row = first / width * width; row < last; row += width) {
        unsigned end = row + width;
        unsigned stop = last < end ? last : end;
        if (i == row) {
            const uint8_t *p = src + 2 * i;
            out[i++] = filter_pixel(video_word(p), video_word(p), video_word(p + 2), video_word(p + 4), argb1555);
        }
        // Keep contiguous taps independent of the optional DAC lookup.
        unsigned limit = stop < end - 2 ? stop : end - 2;
        for (; i < limit; ++i) {
            const uint8_t *p = src + 2 * i;
            out[i] = filter_pixel(video_word(p - 2), video_word(p), video_word(p + 2), video_word(p + 4), argb1555);
        }
        for (; i < stop; ++i) {
            const uint8_t *p = src + 2 * i;
            unsigned edge = video_word(src + 2 * (end - 1));
            out[i] = filter_pixel(video_word(p - 2), video_word(p), edge, edge, argb1555);
        }
    }
    if (ramp) for (unsigned j = first; j < last; ++j) {
        unsigned p = out[j];
        out[j] = (ramp->red[p >> 16] << 16) | (ramp->green[(p >> 8) & 255] << 8) | ramp->blue[p & 255];
    }
}

// Overlay after filtering and gamma. Each update starts with the old
// pointer area restored from the page that is actually on screen.
static const uint32_t *overlay_pointer(ND2 *d, unsigned w, unsigned h)
{
    if (!d->shape) {
        d->left = d->right = d->top = d->bottom = 0;
        return d->output;
    }
    ND2Pointer p = d->cursor;
    int x0 = p.x - p.hot_x, y0 = p.y - p.hot_y;
    d->left = clamp_axis(x0, w);
    d->right = clamp_axis(x0 + p.width, w);
    d->top = clamp_axis(y0, h);
    d->bottom = clamp_axis(y0 + p.height, h);
    for (unsigned y = d->top; y < d->bottom; ++y) {
        for (unsigned x = d->left; x < d->right; ++x) {
            unsigned pos = y * w + x, bg = d->output[pos];
            d->output[pos] = (bg & 0xff000000u) | pointer_pixel(d, x - x0, y - y0, bg);
        }
    }
    return d->output;
}

// RGB565 belongs only to the RS miniport. Preserve both guest buffers
// across flips. Expand just the changed words (including byte stores).
static const uint32_t *rgb565_scanout(ND2 *d, unsigned base, unsigned width, unsigned count)
{
    if (d->composited && !d->dirty && !d->resized) return d->output;
    unsigned first = 0, last = count;
    if (d->composited && !d->resized && !d->overlay.format) {
        if (d->changed_start > base) first = (d->changed_start - base) / 2;
        if (d->changed_end < base + count * 2)
            last = d->changed_end <= base ? 0 : (d->changed_end - base + 1) / 2;
        if (d->left < d->right && d->top < d->bottom) {
            unsigned top = d->top * width + d->left;
            unsigned end = (d->bottom - 1) * width + d->right;
            if (first > top) first = top;
            if (last < end) last = end;
        }
    }
    const uint8_t *src = (const uint8_t *)d->pixels + base;
    if (d->smooth) {
        smooth16(d->output, src, d->ramp, first, last, width, count, d->argb1555);
    } else if (d->argb1555) {
        // Preserve bit 15 in video memory. The DAC sees only RGB.
        const ND2Ramp *ramp = d->ramp;
        for (unsigned i = first; i < last; ++i) {
            unsigned p = video_word(src + i*2);
            unsigned r = ((p >> 10) & 31) * 33 >> 2;
            unsigned g = ((p >> 5) & 31) * 33 >> 2;
            unsigned b = (p & 31) * 33 >> 2;
            d->output[i] = ramp ? (ramp->red[r] << 16) | (ramp->green[g] << 8) | ramp->blue[b] :
                                  (r << 16) | (g << 8) | b;
        }
    } else if (d->ramp) {
        uint32_t r[32], g[64], b[32];
        for (unsigned i = 0; i < 32; ++i) {
            r[i] = d->ramp->red[i * 33 >> 2] << 16;
            b[i] = d->ramp->blue[i * 33 >> 2];
        }
        for (unsigned i = 0; i < 64; ++i) g[i] = d->ramp->green[i * 65 >> 4] << 8;
        for (unsigned i = first; i < last; ++i) {
            uint16_t p;
            memcpy(&p, src + i * 2, 2);
            d->output[i] = r[p >> 11] | g[(p >> 5) & 63] | b[p & 31];
        }
    } else for (unsigned i = first; i < last; ++i) {
        uint16_t p;
        memcpy(&p, src + i * 2, 2);
        unsigned r = p >> 11, g = (p >> 5) & 63, b = p & 31;
        d->output[i] = ((r * 33 >> 2) << 16) | ((g * 65 >> 4) << 8) | (b * 33 >> 2);
    }
    d->composited = true;
    d->changed_start = ND2_SIZE;
    d->changed_end = 0;
    video_plane(d, base, width, count / width);
    return overlay_pointer(d, width, count / width);
}

// A static desktop needs only the previous cursor rectangle restored
// and the new one painted. Keep a separate dirty range for VRAM writes.
const uint32_t *nd2_scanout(ND2 *d)
{
    unsigned w, h;
    if (!nd2_geometry(d, &w, &h)) return NULL;
    // During a cooperative wait all transfers still target hidden
    // pages. A guest access to VRAM will fence before modifying either.
    // A queued transfer may update the video plane as well as the
    // primary. Consume both planes from the same completed frame.
    if (d->overlay.format) nd2_sync(d);
    unsigned base = d->scan_base;
    if (d->fence && d->fence->flipped) {
        if (d->fence->carried) base = d->fence->previous;
        else nd2_sync(d);
    }
    if (d->state.active == ND2_RGB565) return rgb565_scanout(d, base, w, w * h);
    const uint32_t *src = d->pixels + base / 4;
    const ND2Ramp *r = d->state.active == ND2_XRGB ? d->ramp : NULL;
    if (!r && !d->overlay.format && (!d->shape || (d->state.active == ND2_XRGB && d->cursor.x == UINT16_MAX))) {
        d->composited = false;
        return src;
    }
    if (d->composited && !d->dirty && !d->resized) return d->output;
    unsigned bytes = w * h * 4;
    if (r) {
        for (unsigned i = 0; i < w*h; ++i) {
            uint32_t p = src[i];
            d->output[i] = (p & 0xff000000u) | (r->red[(p >> 16) & 255] << 16) |
                           (r->green[(p >> 8) & 255] << 8) | r->blue[p & 255];
        }
    } else if (!d->composited || d->resized || d->overlay.format) {
        memcpy(d->output, src, bytes);
    } else {
        unsigned end = d->changed_end < base + bytes ? d->changed_end : base + bytes;
        unsigned start = d->changed_start > base ? d->changed_start : base;
        if (start < end)
            memcpy((uint8_t *)d->output + (start - base), (uint8_t *)d->pixels + start, end - start);
        for (unsigned y = d->top; y < d->bottom; ++y) {
            unsigned off = y * w + d->left;
            memcpy(d->output + off, src + off, (d->right - d->left) * 4);
        }
    }
    d->composited = true;
    d->changed_start = ND2_SIZE;
    d->changed_end = 0;
    video_plane(d, base, w, h);
    return overlay_pointer(d, w, h);
}
#endif
