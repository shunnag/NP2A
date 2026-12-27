/* Linear framebuffer access. A lock ends all queued draws. Never keep
 * a Direct3D surface beyond unlock, reset or device destruction.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "lfb.h"

static union {
    WORD narrow[1024 * 768];
    uint32_t wide[1024 * 768];
} linear;

void WINAPI grLfbWriteColorFormat(unsigned order)
{
    if (!g.locked && order <= LFB_ORDER) g.state.lfb = (g.state.lfb & ~LFB_ORDER) | order;
}

void WINAPI grLfbWriteColorSwizzle(BOOL bytes, BOOL words)
{
    if (!g.locked) g.state.lfb = (g.state.lfb & LFB_ORDER) |
                                 (bytes ? LFB_BYTES : 0) | (words ? LFB_WORDS : 0);
}

static unsigned mapped_offset(unsigned y)
{
    return g.state.width * (g.lock_origin ? g.state.height - 1 - y : y);
}

// The three modes have even widths, so exchanging a pair of 16-bit
// pixels never crosses a row. Keep the ordinary 565 lock zero-copy.
static void map_linear(BOOL commit)
{
    unsigned w = g.state.width, layout = g.lock_layout, format = g.lock_format;
    unsigned swap = lfb_pair_swap(layout);
    for (unsigned y = 0; y < g.state.height; ++y) {
        WORD *screen = (WORD *)((BYTE *)g.rect.pBits + y * g.rect.Pitch);
        unsigned offset = mapped_offset(y);
        if (format >= 4) {
            uint32_t *row = linear.wide + offset;
            if (commit) {
                for (unsigned x = 0; x < w; ++x) screen[x] = lfb_decode32(row[x], layout);
            } else {
                for (unsigned x = 0; x < w; ++x) row[x] = lfb_encode32(screen[x], layout, format);
            }
        } else {
            WORD *row = linear.narrow + offset;
            if (!format && !layout) {
                if (commit) memcpy(screen, row, w * 2);
                else memcpy(row, screen, w * 2);
            } else if (commit) {
                for (unsigned x = 0; x < w; ++x)
                    screen[x] = lfb_merge16(screen[x], row[x ^ swap], layout, format);
            } else {
                for (unsigned x = 0; x < w; ++x)
                    row[x ^ swap] = lfb_encode16(screen[x], layout, format);
            }
        }
    }
}

static BOOL unlock_surface(void)
{
    if (!g.locked) return FALSE;
    if (g.lock_type == WRITE_BUFFER && (g.lock_origin || g.lock_format || g.lock_layout))
        map_linear(TRUE);
    BOOL ok = success(IDirect3DSurface8_UnlockRect(g.locked));
    IDirect3DSurface8_Release(g.locked);
    g.locked = NULL;
    g.rect = (D3DLOCKED_RECT){0};
    return ok;
}

static BOOL lock_surface(unsigned mode, unsigned buffer, unsigned format, unsigned origin,
                         unsigned layout, Mapping2 *out)
{
    if (!out || out->size < sizeof *out || mode > 1 || buffer > BACK || origin > 1 ||
        format == 3 || format > 5 || (buffer == FRONT && !g.pages) || !end_scene() ||
        !available() || !select_page(buffer == FRONT)) return FALSE;
    IDirect3DSurface8 *surface = NULL;
    if (!success(IDirect3DDevice8_GetBackBuffer(g.dev, 0, D3DBACKBUFFER_TYPE_MONO, &surface))) return FALSE;
    if (!success(IDirect3DSurface8_LockRect(surface, &g.rect, NULL, mode ? 0 : D3DLOCK_READONLY))) {
        IDirect3DSurface8_Release(surface);
        return FALSE;
    }
    unsigned w = g.state.width, h = g.state.height;
    if (!g.rect.pBits || g.rect.Pitch < (int)(w * 2) || (g.rect.Pitch & 1) ||
        (unsigned)g.rect.Pitch > 0x7fffffffu / h) {
        IDirect3DSurface8_UnlockRect(surface);
        IDirect3DSurface8_Release(surface);
        return FALSE;
    }
    g.locked = surface;
    g.lock_type = mode;
    g.lock_target = buffer;
    g.lock_origin = origin;
    g.lock_format = format;
    g.lock_layout = layout;
    *out = (Mapping2){sizeof *out, g.rect.pBits, g.rect.Pitch, format, origin};
    if (origin || format || layout) {
        map_linear(FALSE);
        out->pixels = format >= 4 ? (void *)linear.wide : (void *)linear.narrow;
        out->stride = (format >= 4 ? 4 : 2) * w;
    }
    return TRUE;
}

BOOL WINAPI grLfbLock(unsigned type, unsigned buffer, unsigned format, unsigned origin,
                      BOOL pipeline, Mapping2 *out)
{
    GLIDE_EVENT("lock %x %u %x %u %d", type, buffer, format, origin, pipeline);
    unsigned mode = type & ~16u;
    // Read locks always expose native 565. No write path uses the
    // optional pixel pipeline on this adapter.
    if (mode == READ_BUFFER) return lock_surface(mode, buffer, 0, origin, 0, out);
    return !pipeline && lock_surface(mode, buffer, format == 0xff ? 0 : format,
                                     origin, g.state.lfb, out);
}

BOOL WINAPI grLfbUnlock(unsigned type, unsigned buffer)
{
    GLIDE_EVENT("unlock %x %u", type, buffer);
    return g.lock_type == (type & ~16u) && g.lock_target == buffer && unlock_surface();
}

static BOOL rectangle_ok(unsigned x, unsigned y, unsigned w, unsigned h, int pitch, unsigned bytes)
{
    if (!w || !h || x >= g.state.width || y >= g.state.height ||
        w > g.state.width - x || h > g.state.height - y) return FALSE;
    unsigned step = pitch < 0 ? 0u - (unsigned)pitch : (unsigned)pitch;
    return h == 1 || (step >= bytes * w && step <= 0x7fffffffu / h);
}

BOOL WINAPI grLfbWriteRegion(unsigned buffer, unsigned x, unsigned y, unsigned format,
                            unsigned w, unsigned h,
#ifdef RS_GLIDE3
                            BOOL pipeline,
#endif
                            int pitch, const void *data)
{
#ifdef RS_GLIDE3
    if (pipeline) return FALSE;
#endif
    GLIDE_EVENT("write %u %u %u %u %u %u %d", buffer, x, y, format, w, h, pitch);
    Mapping2 view = {.size = sizeof view};
    unsigned bytes = format >= 4 ? 4 : 2;
    // Convert only the requested rectangle. A raw surface lock avoids
    // applying the selected colour order and swizzle a second time.
    if (!data || format == 3 || format > 5 || !rectangle_ok(x, y, w, h, pitch, bytes) ||
        !lock_surface(WRITE_BUFFER, buffer, 0, 0, 0, &view)) return FALSE;
    unsigned layout = g.state.lfb, swap = lfb_pair_swap(layout);
    for (unsigned j = 0; j < h; ++j) {
        WORD *out = (WORD *)((BYTE *)view.pixels + (y + j) * view.stride);
        const BYTE *row = (const BYTE *)data + (int)j * pitch;
        if (!format && !layout) memcpy(out + x, row, w * 2);
        else if (format <= 2) {
            for (unsigned i = 0; i < w; ++i) {
                uint16_t v;
                __builtin_memcpy(&v, row + 2*i, 2);
                out[(x + i) ^ swap] = lfb_decode16(v, layout, format);
            }
        } else {
            for (unsigned i = 0; i < w; ++i) {
                uint32_t pixel;
                __builtin_memcpy(&pixel, row + 4*i, 4);
                out[x+i] = lfb_decode32(pixel, layout);
            }
        }
    }
    return grLfbUnlock(WRITE_BUFFER, buffer);
}

BOOL WINAPI grLfbReadRegion(unsigned buffer, unsigned x, unsigned y, unsigned w, unsigned h,
                           unsigned pitch, void *data)
{
    Mapping2 view = {.size = sizeof view};
    if (!data || pitch > 0x7fffffffu || !rectangle_ok(x, y, w, h, pitch, 2) ||
        !grLfbLock(READ_BUFFER, buffer, 0, 0, FALSE, &view)) return FALSE;
    for (unsigned j = 0; j < h; ++j)
        memcpy((BYTE *)data + j * pitch, (BYTE *)view.pixels + (y + j) * view.stride + x * 2, w * 2);
    return grLfbUnlock(READ_BUFFER, buffer);
}
