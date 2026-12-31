/* Glide 2.1 LFB controls. Read and write have separate selectors.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
enum { PITCH21 = ND2_LFB_PITCH21 };
static WORD read21[PITCH21 * 768];

// Older drivers support a snapshot on Begin or explicit reselection.
// Once returned, the pointer must stay fixed across selector changes.
static WORD *read_view21(void)
{
    return g.lfb21.reader ? g.lfb21.view.pBits : read21;
}

// The third physical page is either an auxiliary plane or the other
// back buffer. The old depth, alpha and triple names alias that page.
static BOOL extra21(unsigned buffer)
{
    return buffer >= AUX_BUFFER && g.pp.BackBufferCount == 2;
}

static unsigned target21(unsigned buffer)
{
    if (buffer <= BACK) return buffer;
    return extra21(buffer) ? BACK : AUX_BUFFER;
}

static BOOL present21(unsigned buffer)
{
    return g.dev && buffer <= 5 && (buffer != FRONT || g.pages) &&
           (buffer < AUX_BUFFER || (extra21(buffer) ? g.pages :
            g.pp.EnableAutoDepthStencil && g.pp.AutoDepthStencilFormat == D3DFMT_D16_LOCKABLE));
}

static BOOL bind21(void)
{
    if (!g.lfb21.active || !g.lfb21.writing || g.linear_texture) return TRUE;
    unsigned name = g.lfb21.write, buffer = target21(name);
    unsigned format = buffer == AUX_BUFFER ? LFB_ZA16 : g.lfb21.format;
    Mapping2 view = {.size = sizeof view};
    g.lfb21.extra = extra21(name);
    BOOL ok = grLfbLock(WRITE_BUFFER, buffer, format, g.lfb21.origin, TRUE, &view);
    g.lfb21.extra = FALSE;
    return ok;
}

static void unbind21(void)
{
    if (g.linear_texture) unlock_surface();
}

static BOOL read_region21(unsigned x, unsigned y, unsigned w, unsigned h, void *data, int pitch)
{
    unsigned name = g.lfb21.read, buffer = target21(name);
    unbind21();
    g.lfb21.extra = extra21(name);
    BOOL ok = begin_lfb(READ_BUFFER, buffer, buffer == AUX_BUFFER ? LFB_ZA16 : 0, FALSE);
    g.lfb21.extra = FALSE;
    if (ok) {
        for (unsigned j = 0; j < h; ++j) {
            unsigned line = g.lfb21.origin ? g.state.height - 1 - (y + j) : y + j;
            const WORD *src = (const WORD *)((const BYTE *)g.rect.pBits + line * g.rect.Pitch) + x;
            BYTE *dest = (BYTE *)data + (int)j * pitch;
            lfb_copy(dest, src, w);
            if (buffer == AUX_BUFFER || !(g.state.order & 1)) continue;
            for (unsigned i = 0; i < w; ++i) {
                WORD v;
                __builtin_memcpy(&v, dest + i * 2, 2);
                v = lfb_swap_rb(v);
                __builtin_memcpy(dest + i * 2, &v, 2);
            }
        }
        ok = unlock_surface();
    }
    return bind21() && ok;
}

static BOOL snapshot21(void)
{
    return read_region21(0, 0, g.state.width, g.state.height, read_view21(), 2 * PITCH21);
}

void WINAPI grLfbBegin(void)
{
    if (g.lfb21.active || !end_scene() || !available()) return;
    if (g.lfb21.reading && !snapshot21()) return;
    g.lfb21.active = TRUE;
    bind21();
}

void WINAPI grLfbEnd(void)
{
    unbind21();
    g.lfb21.active = FALSE;
}

void *WINAPI grLfbGetReadPtr(unsigned buffer)
{
    if (!present21(buffer)) return NULL;
    if (!g.lfb21.reading) {
        unbind21();
        if (!end_scene() || !available()) return NULL;
        reserve_linear21(TRUE);
    }
    g.lfb21.read = buffer;
    g.lfb21.reading = TRUE;
    if (g.lfb21.active && !snapshot21()) return NULL;
    return read_view21();
}

void *WINAPI grLfbGetWritePtr(unsigned buffer)
{
    if (!present21(buffer)) return NULL;
    if (!g.lfb21.window && (!end_scene() || !available() || !reserve_linear21(FALSE))) return NULL;
    if (buffer != g.lfb21.write) unbind21();
    g.lfb21.write = buffer;
    g.lfb21.writing = TRUE;
    return bind21() ? g.lfb21.mapping.pBits : NULL;
}

void WINAPI grLfbWriteMode(unsigned mode)
{
    if (!nd2_lfb_size(mode) || g.lfb21.format == mode) return;
    unbind21();
    g.lfb21.format = mode;
    bind21();
}

void WINAPI grLfbOrigin(unsigned origin)
{
    if (origin > 1 || g.lfb21.origin == origin) return;
    unbind21();
    g.lfb21.origin = origin;
    if (g.lfb21.active && g.lfb21.reading) snapshot21();
    else bind21();
}

void WINAPI grLfbBypassMode(unsigned bypass)
{
    if (bypass > 1 || g.lfb21.bypass == bypass) return;
    unbind21();
    g.lfb21.bypass = bypass;
    bind21();
}

void WINAPI guFbReadRegion(unsigned x, unsigned y, unsigned w, unsigned h, void *data, int pitch)
{
    if (!data || !present21(g.lfb21.read) || !rectangle_ok(x, y, w, h, pitch, 2)) return;
    read_region21(x, y, w, h, data, pitch);
}

void WINAPI guFbWriteRegion(unsigned x, unsigned y, unsigned w, unsigned h, const void *data, int pitch)
{
    unsigned buffer = g.lfb21.write;
    unsigned bytes = target21(buffer) == AUX_BUFFER ? 2 : nd2_lfb_size(g.lfb21.format);
    if (!data || !present21(buffer) || !bytes || !rectangle_ok(x, y, w, h, pitch, bytes)) return;
    BOOL start = !g.lfb21.active;
    if (start) grLfbBegin();
    if (!g.lfb21.active) return;
    BYTE *out = grLfbGetWritePtr(buffer);
    if (out) for (unsigned j = 0; j < h; ++j)
        lfb_copy(out + ((y + j) * PITCH21 + x) * bytes,
                 (const BYTE *)data + (int)j * pitch, w * (bytes / 2));
    if (start) grLfbEnd();
}
