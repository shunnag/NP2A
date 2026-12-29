// Route each write to a temporary texture through the framebuffer
// pipeline. A write-only lock can blend the same pixel more than once.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

void WINAPI grLfbConstantAlpha(BYTE alpha)
{
    if (!g.locked) g.state.lfb_alpha = alpha;
}

void WINAPI grLfbConstantDepth(unsigned depth)
{
    if (!g.locked) g.state.lfb_depth = depth & 65535;
}

static BOOL linear_supported(void)
{
    return display_query(RS8_GLIDE_QUERY) == RS8_GLIDE_REPLY &&
           display_query(ND2_LFB_QUERY) == ND2_LFB_REPLY;
}

// DirectDraw maps the entire 64 MiB aperture into the client. Refuse
// system-memory, foreign or short mappings. Never send a user pointer.
static BOOL linear_offset(const D3DLOCKED_RECT *view, unsigned height, PVOID *mapping, uint32_t *offset)
{
    MEMORY_BASIC_INFORMATION info;
    if (!view->pBits || view->Pitch <= 0 || view->Pitch > 4096 ||
        VirtualQuery(view->pBits, &info, sizeof info) != sizeof info ||
        info.Type != MEM_MAPPED || info.State != MEM_COMMIT || !info.AllocationBase ||
        (*mapping && *mapping != info.AllocationBase)) return FALSE;
    enum { LIMIT = 64 * 1024 * 1024 };
    unsigned base = (uintptr_t)info.AllocationBase, address = (uintptr_t)view->pBits;
    unsigned low = (uintptr_t)info.BaseAddress;
    if (low < base || address < low || low - base > LIMIT || info.RegionSize != LIMIT - (low - base) ||
        address - base > LIMIT - (unsigned)view->Pitch * height) return FALSE;
    *offset = address - base;
    *mapping = info.AllocationBase;
    return TRUE;
}

#ifdef RS_GLIDE21
// An early client can request a pointer before Begin and keep it over
// several End/Begin pairs, even across a 16/32-bit write mode change.
// Keep unbound locks until close/reset. The write size may change,
// but a retained read pointer always sees 16-bit samples.
static void release_linear21(void)
{
    IDirect3DTexture8 *textures[] = {g.lfb21.window, g.lfb21.reader};
    g.lfb21.window = g.lfb21.reader = NULL;
    g.lfb21.mapping = g.lfb21.view = (D3DLOCKED_RECT){0};
    g.lfb21.reading = g.lfb21.writing = g.lfb21.active = FALSE;
    for (unsigned i = 0; i < 2; ++i) if (textures[i]) {
        success(IDirect3DTexture8_UnlockRect(textures[i], 0));
        IDirect3DTexture8_Release(textures[i]);
    }
}

static BOOL reserve_linear21(BOOL read)
{
    if (read ? g.lfb21.reader : g.lfb21.window) return TRUE;
    if (!g.dev || !linear_supported()) return FALSE;
    if (read && display_query(ND2_LFB_READ_QUERY) != ND2_LFB_REPLY) return FALSE;
    unsigned rows = g.state.height <= 512 ? 512 : 1024;
    IDirect3DTexture8 *texture = NULL;
    D3DFORMAT format = read ? D3DFMT_R5G6B5 : D3DFMT_A8R8G8B8;
    if (!success(IDirect3DDevice8_CreateTexture(g.dev, ND2_LFB_PITCH21, rows, 1, D3DUSAGE_DYNAMIC,
            format, D3DPOOL_DEFAULT, &texture)) || !texture) return FALSE;
    D3DLOCKED_RECT view = {0};
    if (success(IDirect3DTexture8_LockRect(texture, 0, &view, NULL, D3DLOCK_DISCARD))) {
        PVOID mapping = NULL;
        uint32_t offset;
        if (view.Pitch == ND2_LFB_PITCH21 * (read ? 2 : 4) && linear_offset(&view, rows, &mapping, &offset)) {
            if (read) {
                g.lfb21.reader = texture;
                g.lfb21.view = view;
            } else {
                g.lfb21.window = texture;
                g.lfb21.mapping = view;
            }
            return TRUE;
        }
        success(IDirect3DTexture8_UnlockRect(texture, 0));
    }
    IDirect3DTexture8_Release(texture);
    return FALSE;
}
#endif

static BOOL linear_end(void)
{
    IDirect3DTexture8 *texture = g.linear_texture;
    g.linear_texture = NULL;
    BOOL ok = display_query(ND2_LFB_END) == ND2_LFB_REPLY;
#ifdef RS_GLIDE21
    if (texture == g.lfb21.window) return ok;
#endif
    if (!success(IDirect3DTexture8_UnlockRect(texture, 0))) ok = FALSE;
    IDirect3DTexture8_Release(texture);
    return ok;
}

static BOOL linear_begin(unsigned format, unsigned origin, Mapping2 *out, BOOL raw)
{
    const State *s = &g.state;
    BOOL aux = format == LFB_ZA16;
    unsigned bytes = nd2_lfb_size(format);
    unsigned w = s->width, h = s->height;
    BOOL have_z = aux || g.locked_z;
    KeyRange range = key_interval(s->key, s->chroma);
    ND2Lfb p = {.version=ND2_LFB_REPLY, .width=w, .height=h, .origin=origin,
                .format=format, .layout=s->lfb, .alpha=s->lfb_alpha, .depth=s->lfb_depth,
                .left=s->left, .right=s->right, .top=s->top, .bottom=s->bottom,
                .mode=have_z ? s->depth : 0, .compare=s->compare, .write_z=have_z && s->write_z,
                .write_rgb=!aux && s->mask, .key=range.low,
                .chroma=s->chroma & RANGE_ON ? ND2_LFB_RANGE | range.high : s->chroma & KEY_ON,
                .test=s->test, .reference=s->reference, .src=s->src, .dst=s->dst,
                .dither=s->dither, .fog=g.glide_fog ? s->fog : s->fog & 255,
                .fog_color=s->fog & RS8_GLIDE_ADD2 ? 0 : s->fog_color};
    if (raw) {
        // Observe a write-only lock through the same aperture, retaining
        // raw packing and origin. No test, blend, dither or clip applies.
        p.version = ND2_LFB_RAW;
        p.left = p.top = p.mode = p.chroma = p.fog = p.dst = p.dither = 0;
        p.right = w;
        p.bottom = h;
        p.test = 7;
        p.src = 4;
        p.write_rgb = !aux;
        p.write_z = aux || lfb_combined(format);
    } else if (have_z && use_aux_alpha(s)) {
        p.mode = ND2_LFB_AUX_ALPHA | (s->aux_alpha & 3);
        p.compare = 7;
        p.write_z = !!(s->aux_alpha & 4);
    }
    memcpy(p.fog_table, s->fog_table, sizeof p.fog_table);
    PVOID mapping = NULL;
    if (!aux) {
        if (!linear_offset(&g.rect, h, &mapping, &p.color)) return FALSE;
        p.pitch = g.rect.Pitch;
    }
    if (have_z) {
        D3DLOCKED_RECT *z = aux ? &g.rect : &g.rect_z;
        if (!linear_offset(z, h, &mapping, &p.z)) return FALSE;
        p.z_pitch = z->Pitch;
    }
#ifdef RS_GLIDE21
    if (!reserve_linear21(FALSE) ||
        !linear_offset(&g.lfb21.mapping, h, &mapping, &p.window)) return FALSE;
    p.stride = ND2_LFB_PITCH21 * bytes;
    if (g.lfb21.bypass) {
        // Bypass still honours pixel packing, origin and the DAC dither.
        p.left = p.top = p.mode = p.chroma = p.fog = p.dst = 0;
        p.right = w;
        p.bottom = h;
        p.test = 7;
        p.src = 4;
        p.write_rgb = !aux;
        p.write_z = aux || lfb_combined(format);
    }
    if (g.lfb21.reader) {
        unsigned read = g.lfb21.read, write = g.lfb21.write;
        BOOL depth = read >= AUX_BUFFER && g.pp.BackBufferCount == 1;
        // The legacy names 2..5 all select the same physical page.
        BOOL same = read == write || (read >= AUX_BUFFER && write >= AUX_BUFFER);
        if (depth ? p.write_z : same && p.write_rgb) {
            p.version = depth ? ND2_LFB_READ_Z : ND2_LFB_READ_RGB;
            if (!linear_offset(&g.lfb21.view, h, &mapping, &p.readback)) return FALSE;
        }
    }
    HDC dc = GetDC(NULL);
    int code = dc ? ExtEscape(dc, ND2_LFB_BEGIN, sizeof p, (const char *)&p, 0, NULL) : 0;
    if (dc) ReleaseDC(NULL, dc);
    if (code != ND2_LFB_REPLY) return FALSE;
    g.linear_texture = g.lfb21.window;
    *out = (Mapping2){sizeof *out, g.lfb21.mapping.pBits, nd2_lfb_stride(&p), format, origin};
    return TRUE;
#else
    // Power-of-two storage also works with DDI 8. Do not reserve
    // video memory for clients that never request a pipelined write.
    unsigned tw = 1, th = 1;
    while (tw < w) tw *= 2;
    while (th < h) th *= 2;
    D3DFORMAT f = bytes == 4 ? D3DFMT_A8R8G8B8 : D3DFMT_R5G6B5;
    IDirect3DTexture8 *texture = NULL;
    if (!success(IDirect3DDevice8_CreateTexture(g.dev, tw, th, 1, D3DUSAGE_DYNAMIC, f,
                                               D3DPOOL_DEFAULT, &texture)) || !texture) return FALSE;
    D3DLOCKED_RECT view = {0};
    if (success(IDirect3DTexture8_LockRect(texture, 0, &view, NULL, D3DLOCK_DISCARD))) {
        if (linear_offset(&view, h, &mapping, &p.window) && view.Pitch >= (int)(w * bytes)) {
            p.stride = view.Pitch;
            HDC dc = GetDC(NULL);
            int code = dc ? ExtEscape(dc, ND2_LFB_BEGIN, sizeof p, (const char *)&p, 0, NULL) : 0;
            if (dc) ReleaseDC(NULL, dc);
            if (code == ND2_LFB_REPLY) {
                g.linear_texture = texture;
                *out = (Mapping2){sizeof *out, view.pBits, p.stride, format, origin};
                return TRUE;
            }
        }
        success(IDirect3DTexture8_UnlockRect(texture, 0));
    }
    IDirect3DTexture8_Release(texture);
    return FALSE;
#endif
}
