/* Linear framebuffer access. A lock ends all queued draws. Never keep
 * a Direct3D surface beyond unlock, reset or device destruction.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static WORD linear[1024 * 768];

static WORD to565(WORD x)
{
    return (WORD)(((x << 1) & 0xffc0) | ((x >> 4) & 0x20) | (x & 31));
}

static BOOL unlock_surface(void)
{
    if (!g.locked) return FALSE;
    if (g.lock_type == WRITE_BUFFER && (g.lock_origin || g.lock_format)) {
        unsigned w = g.state.width, h = g.state.height;
        for (unsigned y = 0; y < h; ++y) {
            WORD *out = (WORD *)((BYTE *)g.rect.pBits + y * g.rect.Pitch);
            const WORD *row = linear + w * (g.lock_origin ? h - 1 - y : y);
            if (!g.lock_format) memcpy(out, row, w * 2);
            else for (unsigned x = 0; x < w; ++x) out[x] = to565(row[x]);
        }
    }
    BOOL ok = success(IDirect3DSurface8_UnlockRect(g.locked));
    IDirect3DSurface8_Release(g.locked);
    g.locked = NULL;
    g.rect = (D3DLOCKED_RECT){0};
    return ok;
}

BOOL WINAPI grLfbLock(unsigned type, unsigned buffer, unsigned format, unsigned origin,
                      BOOL pipeline, Mapping2 *out)
{
    GLIDE_EVENT("lock %x %u %x %u %d", type, buffer, format, origin, pipeline);
    unsigned mode = type & ~16u;
    if (format == 0xff) format = 0;
    if (!out || out->size < sizeof *out || mode > 1 || buffer > BACK || origin > 1 ||
        format > 2 || pipeline || (buffer == FRONT && !g.pages) || !end_scene() ||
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
    *out = (Mapping2){sizeof *out, g.rect.pBits, g.rect.Pitch, format, origin};
    if (origin || format) {
        for (unsigned y = 0; y < h; ++y) {
            const WORD *row = (const WORD *)((BYTE *)g.rect.pBits + y * g.rect.Pitch);
            WORD *dst = linear + w * (origin ? h - y - 1 : y);
            if (!format) memcpy(dst, row, w * 2);
            else for (unsigned x = 0; x < w; ++x)
                dst[x] = ((row[x] >> 1) & 0x7fe0) | (row[x] & 31) | (format == 2 ? 32768 : 0);
        }
        out->pixels = linear;
        out->stride = 2 * w;
    }
    return TRUE;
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
    if (!data || format == 3 || format > 5 || !rectangle_ok(x, y, w, h, pitch, bytes) ||
        !grLfbLock(WRITE_BUFFER, buffer, 0, 0, FALSE, &view)) return FALSE;
    for (unsigned j = 0; j < h; ++j) {
        WORD *out = (WORD *)((BYTE *)view.pixels + (y + j) * view.stride) + x;
        const BYTE *row = (const BYTE *)data + (int)j * pitch;
        if (!format) memcpy(out, row, w * 2);
        else if (format <= 2) {
            for (unsigned i = 0; i < w; ++i) out[i] = to565(row[2*i] | (row[2*i+1] << 8));
        } else {
            for (unsigned i = 0; i < w; ++i) {
                uint32_t pixel;
                __builtin_memcpy(&pixel, row + 4*i, 4);
                out[i] = pixel565(pack_color(g.state.order, pixel));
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
