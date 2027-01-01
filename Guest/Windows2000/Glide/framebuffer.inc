/* Linear framebuffer access. A lock ends all queued draws. Release
 * the selected colour and depth surfaces at every unlock.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "lfb.h"
#include "linear.inc"

#ifdef RS_GLIDE3
// Window clients can extend beyond a desktop edge. Texture surfaces
// retain their separate 1024 by 1024 limit in buffer3.h.
enum { LFB_COLS = ND2_WINDOW_COLUMNS, LFB_ROWS = ND2_WINDOW_ROWS };
#else
enum { LFB_COLS = 1024, LFB_ROWS = 768 };
#endif

static union {
    WORD narrow[LFB_COLS * LFB_ROWS];
    uint32_t wide[LFB_COLS * LFB_ROWS];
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

// Stage only one row in guest RAM. Unmodified rows need no write to
// the video aperture. The ordinary top-down 565 lock is zero-copy.
#ifdef RS_GLIDE3
#include "rgba.inc"
#endif
static void map_linear(BOOL commit)
{
    static LfbTable table;
    _Alignas(16) static WORD screen[LFB_COLS], depth[LFB_COLS];
    unsigned w = g.state.width, layout = g.lock_layout, format = g.lock_format;
    if (g.locked_z) lfb_prepare(&table, layout & LFB_ORDER, format - LFB_Z565);
    else if (format || layout) lfb_prepare(&table, layout, format);
    for (unsigned y = 0; y < g.state.height; ++y) {
        WORD *video = (WORD *)((BYTE *)g.rect.pBits + y * g.rect.Pitch);
        unsigned offset = mapped_offset(y);
        if (g.locked_z) {
            WORD *z = (WORD *)((BYTE *)g.rect_z.pBits + y * g.rect_z.Pitch);
            lfb_copy(screen, video, w);
            lfb_copy(depth, z, w);
            unsigned dirty = lfb_combined_row(&table, screen, depth, linear.wide + offset, w, layout, commit);
            if (dirty & LFB_COLOR_DIRTY) lfb_copy(video, screen, w);
            if (dirty & LFB_DEPTH_DIRTY) lfb_copy(z, depth, w);
            continue;
        }
        if (!format && !layout) {
            if (commit) lfb_copy(video, linear.narrow + offset, w);
            else lfb_copy(linear.narrow + offset, video, w);
            continue;
        }
        void *row = format >= 4 ? (void *)(linear.wide + offset) : (void *)(linear.narrow + offset);
        lfb_copy(screen, video, w);
        if (lfb_row(&table, screen, row, w, commit)) lfb_copy(video, screen, w);
    }
}

static BOOL release_mapping(IDirect3DSurface8 *surface)
{
    BOOL ok = success(IDirect3DSurface8_UnlockRect(surface));
    IDirect3DSurface8_Release(surface);
    return ok;
}

static BOOL unlock_surface(void)
{
    if (!g.locked) return FALSE;
    BOOL ok = TRUE;
    if (g.linear_texture) ok = linear_end();
#ifdef RS_GLIDE3
    else if (g.rgba) {
        if (g.lock_type == WRITE_BUFFER && g.rgba_mapped) {
            if (g.locked_z) map_pair32(TRUE);
            else if (g.lock_target == AUX_BUFFER) map_aux(TRUE);
            else map_rgba(TRUE);
        }
        g.rgba_mapped = FALSE;
    }
#endif
    else if (g.lock_type == WRITE_BUFFER && (g.lock_origin || g.lock_format || g.lock_layout))
        map_linear(TRUE);
#ifdef RS_GLIDE3
    if (g.aux_staged && g.lock_type == WRITE_BUFFER) {
        // No colour surface may remain locked when changing render targets.
        IDirect3DSurface8 *stage = g.locked_z ? g.locked_z : g.locked;
        if (g.locked_z && !release_mapping(g.locked)) ok = FALSE;
        if (!success(IDirect3DSurface8_UnlockRect(stage))) ok = FALSE;
        if (ok) ok = aux_linear(stage, FALSE);
        IDirect3DSurface8_Release(stage);
    } else
#endif
    {
        if (g.locked_z && !release_mapping(g.locked_z)) ok = FALSE;
        if (!release_mapping(g.locked)) ok = FALSE;
    }
    g.locked = g.locked_z = NULL;
    g.rect = g.rect_z = (D3DLOCKED_RECT){0};
    if (!ok || g.lost) {
        if (g.pixel_stats && g.lock_type == WRITE_BUFFER) g.stats_incomplete = TRUE;
        invalidate_linear();
    }
    return ok;
}

static IDirect3DSurface8 *acquire_mapping(BOOL depth, unsigned mode, D3DLOCKED_RECT *view)
{
    IDirect3DSurface8 *surface = NULL;
#ifdef RS_GLIDE3
    if (!depth && g.tb.color_on) {
        if (!success(IDirect3DDevice8_GetRenderTarget(g.dev, &surface)) || !surface) return NULL;
    } else if (g.rgba && depth) {
        surface = aux_snapshot();
        if (!surface) return NULL;
    } else
#endif
    {
        HRESULT hr = depth ? IDirect3DDevice8_GetDepthStencilSurface(g.dev, &surface) :
                             IDirect3DDevice8_GetBackBuffer(g.dev, 0, D3DBACKBUFFER_TYPE_MONO, &surface);
        if (!success(hr) || !surface) return NULL;
    }
    if (!success(IDirect3DSurface8_LockRect(surface, view, NULL, mode ? 0 : D3DLOCK_READONLY))) {
        IDirect3DSurface8_Release(surface);
        return NULL;
    }
    unsigned bytes = 2;
#ifdef RS_GLIDE3
    if (g.rgba) bytes = 4;
#endif
    if (!view->pBits || view->Pitch < (int)(g.state.width * bytes) || (view->Pitch & (bytes-1)) ||
        (unsigned)view->Pitch > 0x7fffffffu / g.state.height) {
        release_mapping(surface);
        return NULL;
    }
    return surface;
}

// The auxiliary buffer is shared by both pages. A depth-only lock must
// leave the front/back association alone. Acquire both mappings before
// exposing or editing either one for a combined write.
static BOOL begin_lfb_area(unsigned mode, unsigned buffer, unsigned format, BOOL pipeline, const D3DRECT *area)
{
    unsigned w = g.state.width, h = g.state.height;
#ifndef RS_GLIDE3
    (void)area;
    static const D3DFORMAT depth_format = D3DFMT_D16_LOCKABLE;
#else
    D3DFORMAT depth_format = g.rgba ? D3DFMT_D24S8 : D3DFMT_D16_LOCKABLE;
    if (format == LFB_Z32 && !g.rgba) return FALSE;
#endif
    BOOL pair = lfb_combined(format) || (pipeline && buffer != AUX_BUFFER &&
                                        g.pp.EnableAutoDepthStencil &&
                                        (g.state.depth || g.state.write_z || use_aux_alpha(&g.state)));
    if (mode > 1 || !lfb_write_format(buffer, format) || (buffer == FRONT && !g.pages) ||
        ((pair || buffer == AUX_BUFFER) && (!g.pp.EnableAutoDepthStencil ||
         g.pp.AutoDepthStencilFormat != depth_format)) ||
        !w || !h || w > LFB_COLS ||
#ifdef RS_GLIDE3
        // Narrow lane swaps require a partner for the last pixel.
        ((w & 1) && (!g.pp.Windowed || (mode == WRITE_BUFFER && (format < 4 || format == LFB_ZA16) &&
                                       lfb_pair_swap(g.state.lfb)))) ||
#else
        (w & 1) ||
#endif
        h > LFB_ROWS || g.locked ||
        !end_scene() || !available() || (buffer != AUX_BUFFER && !select_page(buffer == FRONT)))
        return FALSE;
    D3DLOCKED_RECT color = {0}, depth = {0};
    IDirect3DSurface8 *surface, *second;
#ifdef RS_GLIDE3
    if (buffer == AUX_BUFFER && (g.tb.color_on || g.tb.depth_on) && !select_page(g.state.front))
        return FALSE;
    g.aux_area = (D3DRECT){0};
    if (area && g.rgba && !pipeline && (buffer == AUX_BUFFER || pair) &&
        display_query(RS8_GLIDE_AUX_RECT_QUERY) == RS8_GLIDE_AUX_RECT_REPLY) {
        g.aux_area = *area;
        // ZA16 swaps adjacent lanes. Snapshot their partners as well
        // so the untouched lane can be restored at either end.
        if (format == LFB_ZA16 && lfb_pair_swap(g.state.lfb)) {
            g.aux_area.x1 &= ~1;
            g.aux_area.x2 = (g.aux_area.x2 + 1) & ~1;
        }
    }
    if (g.rgba && pipeline) {
        // The monitored write window never stages depth. Keep the
        // selected page mapped even when the input only carries Z.
        if (buffer == AUX_BUFFER && !select_page(g.state.front)) return FALSE;
        surface = acquire_mapping(FALSE, mode, &color);
        if (!surface) return FALSE;
        second = NULL;
    } else if (g.rgba && pair) {
        // Snapshot Z before locking colour. Taking the snapshot
        // temporarily switches the device's active target.
        second = acquire_mapping(TRUE, mode, &depth);
        if (!second) return FALSE;
        surface = acquire_mapping(FALSE, mode, &color);
        if (!surface) {
            release_mapping(second);
            return FALSE;
        }
    } else
#endif
    {
        surface = acquire_mapping(buffer == AUX_BUFFER, mode, &color);
        if (!surface) return FALSE;
        second = pair ? acquire_mapping(TRUE, mode, &depth) : NULL;
        if (pair && !second) {
            release_mapping(surface);
            return FALSE;
        }
    }
#ifdef RS_GLIDE3
    g.aux_staged = g.rgba && !pipeline && (buffer == AUX_BUFFER || pair);
#endif
    g.locked = surface;
    g.locked_z = second;
    g.rect = color;
    g.rect_z = depth;
    g.lock_type = mode;
    g.lock_target = buffer;
    g.lock_origin = g.lock_format = g.lock_layout = 0;
    return TRUE;
}

static BOOL begin_lfb(unsigned mode, unsigned buffer, unsigned format, BOOL pipeline)
{
    return begin_lfb_area(mode, buffer, format, pipeline, NULL);
}

static BOOL lock_surface(unsigned type, unsigned buffer, unsigned format, unsigned origin,
                         BOOL pipeline, Mapping2 *out)
{
    unsigned mode = type & ~16u;
    pipeline = mode == WRITE_BUFFER && pipeline;
    if (!out || out->size < sizeof *out || origin > 1 || (pipeline && !linear_supported())) return FALSE;
    if (mode == READ_BUFFER || format == 0xff) {
        format = buffer == AUX_BUFFER ? LFB_ZA16 : 0;
#ifdef RS_GLIDE3
        if (g.argb1555 && buffer != AUX_BUFFER) format = 2;
        if (g.rgba) format = buffer == AUX_BUFFER ? LFB_Z32 : 5;
#endif
    }
#ifdef RS_GLIDE3
    // Try monitoring Z stores before taking an AUX snapshot. A previous
    // driver or host can decline. Release the page before staging Z.
    if (g.rgba && !pipeline && mode == WRITE_BUFFER && (buffer == AUX_BUFFER || lfb_combined(format)) &&
        g.pixel_stats && !g.stats_incomplete && linear_supported() &&
        begin_lfb(mode, buffer, format, TRUE)) {
        if (linear_begin(format, origin, out, TRUE)) return TRUE;
        if (!unlock_surface() || g.lost) return FALSE;
    }
#endif
    if (!begin_lfb(mode, buffer, format, pipeline)) return FALSE;
    if (pipeline) {
        if (linear_begin(format, origin, out, FALSE)) return TRUE;
        unlock_surface();
        return FALSE;
    }
#ifndef RS_GLIDE21
#ifdef RS_GLIDE3
    if (g.argb1555 && mode == WRITE_BUFFER) {
        // The host exposes initialized bytes in the requested packing,
        // including constant alpha, combined Z and lane swaps.
        if (linear_begin(format, origin, out, TRUE)) return TRUE;
        if (g.lost || (buffer != AUX_BUFFER && (format != 2 || g.state.lfb))) {
            unlock_surface();
            return FALSE;
        }
        g.stats_incomplete = g.pixel_stats;
    }
    if (g.rgba) {
        // Colour-only locks can reuse this mapping after a refusal.
        if (mode == WRITE_BUFFER && buffer != AUX_BUFFER && format <= 5 &&
            g.pixel_stats && !g.stats_incomplete) {
            if (linear_begin(format, origin, out, TRUE)) return TRUE;
            if (g.lost) {
                unlock_surface();
                return FALSE;
            }
        }
        unsigned layout = mode == WRITE_BUFFER ? g.state.lfb : 0;
        *out = (Mapping2){sizeof *out, g.rect.pBits, g.rect.Pitch, format, origin};
        if (mode == WRITE_BUFFER) g.stats_incomplete = g.pixel_stats;
        BOOL aux = buffer == AUX_BUFFER;
        if (aux) layout &= ~LFB_ORDER;
        if (origin || format != (aux ? LFB_Z32 : 5) || layout || (aux && mode == READ_BUFFER)) {
            g.lock_origin = origin;
            g.lock_format = format;
            g.lock_layout = layout;
            g.rgba_mapped = TRUE;
            if (g.locked_z) map_pair32(FALSE);
            else if (aux) map_aux(FALSE);
            else map_rgba(FALSE);
            BOOL narrow = format < 4 || format == LFB_ZA16;
            out->pixels = narrow ? (void *)linear.narrow : (void *)linear.wide;
            out->stride = (narrow ? 2 : 4) * g.state.width;
        }
        return TRUE;
    }
#endif
    if (mode == WRITE_BUFFER && g.pixel_stats && !g.stats_incomplete) {
        if (linear_begin(format, origin, out, TRUE)) return TRUE;
        if (g.lost) {
            unlock_surface();
            return FALSE;
        }
        // Low video memory must not break an otherwise valid lock.
        // Until reset we cannot report an exact count for this interval.
        g.stats_incomplete = TRUE;
    }
#endif
    unsigned layout = mode == WRITE_BUFFER ? g.state.lfb : 0;
    // ZA16 is a native 16-bit word. Ignore RGB channel order, but
    // honour both byte reversal and half-word swapping on writes.
    g.lock_origin = origin;
    g.lock_format = buffer == AUX_BUFFER ? 0 : format;
#ifdef RS_GLIDE3
    // A native read is just a row copy, also for a lower-left origin.
    if (g.argb1555) g.lock_format = 0;
#endif
    g.lock_layout = buffer == AUX_BUFFER ? layout & ~LFB_ORDER : layout;
    *out = (Mapping2){sizeof *out, g.rect.pBits, g.rect.Pitch, format, origin};
    if (origin || g.lock_format || g.lock_layout) {
        map_linear(FALSE);
        BOOL wide = g.lock_format >= 4;
        out->pixels = wide ? (void *)linear.wide : (void *)linear.narrow;
        out->stride = (wide ? 4 : 2) * g.state.width;
    }
    return TRUE;
}

BOOL WINAPI grLfbLock(unsigned type, unsigned buffer, unsigned format, unsigned origin,
                      BOOL pipeline, Mapping2 *out)
{
    GLIDE_EVENT("lock %x %u %x %u %d", type, buffer, format, origin, pipeline);
#ifdef RS_GLIDE3
    unsigned request = buffer;
    if (!select_lfb3(&buffer)) return FALSE;
    if (!lock_surface(type, buffer, format, origin, pipeline, out)) {
        restore_lfb3();
        return FALSE;
    }
    g.tb.request = request;
    return TRUE;
#else
    return lock_surface(type, buffer, format, origin, pipeline, out);
#endif
}

BOOL WINAPI grLfbUnlock(unsigned type, unsigned buffer)
{
    GLIDE_EVENT("unlock %x %u", type, buffer);
#ifdef RS_GLIDE3
    if (!g.locked || g.lock_type != (type & ~16u) || g.tb.request != buffer) return FALSE;
    BOOL ok = unlock_surface();
    restore_lfb3();
    return ok;
#else
    return g.lock_type == (type & ~16u) && g.lock_target == buffer && unlock_surface();
#endif
}

static BOOL rectangle_ok(unsigned x, unsigned y, unsigned w, unsigned h, int pitch, unsigned bytes)
{
    if (!w || !h || x >= g.state.width || y >= g.state.height ||
        w > g.state.width - x || h > g.state.height - y) return FALSE;
    unsigned step = pitch < 0 ? 0u - (unsigned)pitch : (unsigned)pitch;
    return h == 1 || (step >= bytes * w && step <= 0x7fffffffu / h);
}

static BOOL write_region(unsigned buffer, unsigned x, unsigned y, unsigned format,
                         unsigned w, unsigned h, BOOL pipeline, int pitch, const void *data)
{
    unsigned bytes = format >= 4 && format != LFB_ZA16 ? 4 : 2;
    if (!data || !rectangle_ok(x, y, w, h, pitch, bytes) || !lfb_write_format(buffer, format)) return FALSE;
    if (pipeline) {
        Mapping2 view = {.size = sizeof view};
        if (!lock_surface(WRITE_BUFFER, buffer, format, 0, TRUE, &view)) return FALSE;
        for (unsigned j = 0; j < h; ++j)
            lfb_copy((BYTE *)view.pixels + (y + j) * view.stride + x * bytes,
                     (const BYTE *)data + (int)j * pitch, w * (bytes / 2));
        return unlock_surface();
    }
    // Convert only the requested rectangle. A raw surface lock avoids
    // applying the selected colour order and swizzle a second time.
    D3DRECT area = {x, y, x+w, y+h};
    if (!begin_lfb_area(WRITE_BUFFER, buffer, format, FALSE, &area)) return FALSE;
    unsigned layout = g.state.lfb;
    if (buffer == AUX_BUFFER) {
#ifdef RS_GLIDE3
        if (!g.rgba)
#endif
            format = 0;
        layout &= ~LFB_ORDER;
    }
    unsigned swap = lfb_pair_swap(layout);
    for (unsigned j = 0; j < h; ++j) {
        WORD *out = (WORD *)((BYTE *)g.rect.pBits + (y + j) * g.rect.Pitch);
        const BYTE *row = (const BYTE *)data + (int)j * pitch;
#ifdef RS_GLIDE3
        if (g.argb1555 && buffer != AUX_BUFFER) {
            ND2Lfb p = {.layout=layout, .format=format, .alpha=g.state.lfb_alpha};
            WORD *z = g.locked_z ? (WORD *)((BYTE *)g.rect_z.pBits + (y + j) * g.rect_z.Pitch) : NULL;
            if (format == 2 && !layout) lfb_copy(out + x, row, w);
            else for (unsigned i = 0; i < w; ++i) {
                uint32_t pixel = 0;
                __builtin_memcpy(&pixel, row + bytes*i, bytes);
                if (bytes == 4) pixel = lfb_shuffle32(pixel, layout);
                else if (layout & LFB_BYTES) pixel = __builtin_bswap16((uint16_t)pixel);
                ND2LfbSample s = nd2_lfb_decode(&p, pixel);
                unsigned target = bytes == 2 ? (x + i) ^ swap : x + i;
                out[target] = (WORD)v2_pack_1555(s.rgb, s.alpha, 0, 0, 0);
                if (z) z[target] = (WORD)s.z;
            }
            continue;
        }
        if (g.rgba) {
            DWORD *dest = (DWORD *)out;
            if (g.locked_z) {
                DWORD *z = (DWORD *)((BYTE *)g.rect_z.pBits + (y + j) * g.rect_z.Pitch);
                for (unsigned i = 0; i < w; ++i) {
                    uint32_t v;
                    __builtin_memcpy(&v, row + i*4, 4);
                    LfbPair32 p = lfb_pair32_decode((LfbPair32){0}, v, layout, format,
                                                   g.state.lfb_alpha, FALSE);
                    dest[x+i] = p.color;
                    z[x+i] = p.depth;
                }
            } else if (format == 5 && !layout) lfb_copy(dest + x, row, 2*w);
            else for (unsigned i = 0; i < w; ++i) {
                DWORD v;
                if (bytes == 4) __builtin_memcpy(&v, row + 4*i, 4);
                else { WORD t; __builtin_memcpy(&t, row + 2*i, 2); v = t; }
                unsigned target = (x + i) ^ (bytes == 2 ? swap : 0);
                if (format == LFB_Z32) dest[target] = lfb_shuffle32(v, layout);
                else if (format == LFB_ZA16)
                    dest[target] = lfb_depth24(layout & LFB_BYTES ? __builtin_bswap16((WORD)v) : (WORD)v);
                else dest[target] = lfb_rgba_decode(v, layout, format, g.state.lfb_alpha);
            }
            continue;
        }
#endif
        if (!format && !layout) lfb_copy(out + x, row, w);
        else if (format <= 2) {
            for (unsigned i = 0; i < w; ++i) {
                uint16_t v;
                __builtin_memcpy(&v, row + 2*i, 2);
                out[(x + i) ^ swap] = lfb_decode16(v, layout, format);
            }
        } else if (g.locked_z) {
            WORD *depth = (WORD *)((BYTE *)g.rect_z.pBits + (y + j) * g.rect_z.Pitch);
            for (unsigned i = 0; i < w; ++i) {
                uint32_t pixel;
                __builtin_memcpy(&pixel, row + 4*i, 4);
                pixel = lfb_shuffle32(pixel, layout);
                out[x+i] = lfb_decode16((uint16_t)pixel, layout & LFB_ORDER, format - LFB_Z565);
                depth[x+i] = (WORD)(pixel >> 16);
            }
        } else {
            for (unsigned i = 0; i < w; ++i) {
                uint32_t pixel;
                __builtin_memcpy(&pixel, row + 4*i, 4);
                out[x+i] = lfb_decode32(pixel, layout);
            }
        }
    }
    if (!unlock_surface()) return FALSE;
    // This direct rectangle never enters the mapped pixel pipeline.
    if (g.pixel_stats) g.raw_writes += w*h;
    return TRUE;
}

#if !defined(RS_GLIDE21) && !defined(RS_GLIDE3)
int WINAPI guEncodeRLE16(void *dest, const void *src, unsigned width, unsigned height)
{
    return lfb_encode_rle16(dest, src, width, height);
}
#endif

static BOOL write_lfb(unsigned buffer, unsigned x, unsigned y, unsigned format,
                      unsigned w, unsigned h, BOOL pipeline, int pitch, const void *data)
{
    if (format != LFB_RLE16)
        return write_region(buffer, x, y, format, w, h, pipeline, pitch, data);

    // No row stride in an RLE stream. Decode first, then submit an
    // ordinary 565 write with the same channel order and pipeline.
    if (!data || g.locked || buffer > BACK || (buffer == FRONT && !g.pages) ||
        !rectangle_ok(x, y, w, h, 2*w, 2)) return FALSE;
    unsigned pixels = w*h;
    WORD *image = HeapAlloc(GetProcessHeap(), 0, 2*pixels);
    if (!image) return FALSE;
    BOOL ok = lfb_expand_rle16(image, pixels, data, pixels) &&
              write_region(buffer, x, y, 0, w, h, pipeline, 2*w, image);
    HeapFree(GetProcessHeap(), 0, image);
    return ok;
}

BOOL WINAPI grLfbWriteRegion(unsigned buffer, unsigned x, unsigned y, unsigned format,
                            unsigned w, unsigned h,
#ifdef RS_GLIDE3
                            BOOL pipeline,
#endif
                            int pitch, const void *data)
{
    GLIDE_EVENT("write %u %u %u %u %u %u %d", buffer, x, y, format, w, h, pitch);
#ifdef RS_GLIDE3
    if (!select_lfb3(&buffer)) return FALSE;
    BOOL ok = write_lfb(buffer, x, y, format, w, h, pipeline, pitch, data);
    restore_lfb3();
    return ok;
#else
    return write_lfb(buffer, x, y, format, w, h, FALSE, pitch, data);
#endif
}

static BOOL read_lfb(unsigned buffer, unsigned x, unsigned y, unsigned w, unsigned h,
                     unsigned pitch, void *data)
{
    Mapping2 view = {.size = sizeof view};
    unsigned bytes = 2;
#ifdef RS_GLIDE3
    if (g.rgba) bytes = 4;
#endif
    if (!data || pitch > 0x7fffffffu || !rectangle_ok(x, y, w, h, pitch, bytes)) return FALSE;
#ifdef RS_GLIDE3
    if (g.rgba && buffer == AUX_BUFFER) {
        // Mesa reads individual rows. Convert only the requested span.
        D3DRECT area = {x, y, x+w, y+h};
        if (!begin_lfb_area(READ_BUFFER, buffer, LFB_Z32, FALSE, &area)) return FALSE;
        for (unsigned j = 0; j < h; ++j)
            lfb_aux32_read((BYTE *)data + j * pitch,
                           (const BYTE *)g.rect.pBits + (y + j) * g.rect.Pitch + x * 4, w);
        return unlock_surface();
    }
#endif
    if (!lock_surface(READ_BUFFER, buffer, 0, 0, FALSE, &view)) return FALSE;
    for (unsigned j = 0; j < h; ++j)
        lfb_copy((BYTE *)data + j * pitch, (BYTE *)view.pixels + (y + j) * view.stride + x * bytes, w * (bytes / 2));
    return unlock_surface();
}

BOOL WINAPI grLfbReadRegion(unsigned buffer, unsigned x, unsigned y, unsigned w, unsigned h,
                           unsigned pitch, void *data)
{
#ifdef RS_GLIDE3
    if (!select_lfb3(&buffer)) return FALSE;
    BOOL ok = read_lfb(buffer, x, y, w, h, pitch, data);
    restore_lfb3();
    return ok;
#else
    return read_lfb(buffer, x, y, w, h, pitch, data);
#endif
}
