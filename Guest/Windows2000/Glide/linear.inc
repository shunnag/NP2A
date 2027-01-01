// Route each write to a temporary texture through the framebuffer
// pipeline. A write-only lock can blend the same pixel more than once.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

void WINAPI grLfbConstantAlpha(BYTE alpha)
{
    if (!g.locked) g.state.lfb_alpha = alpha;
}

void WINAPI grLfbConstantDepth(unsigned depth)
{
    unsigned mask = 65535;
#ifdef RS_GLIDE3
    if (g.rgba) mask = 0xffffff;
#endif
    if (!g.locked) g.state.lfb_depth = depth & mask;
}

#ifdef RS_GLIDE3
void WINAPI grLfbConstantStencilExt(BYTE value)
{
    // H5 keeps this LFB parameter separate from the reference used
    // by stencil testing and REPLACE, including pipelined LFB writes.
    if (g.wide_pixel && g.pp.EnableAutoDepthStencil && !g.locked)
        g.state.lfb_stencil = value;
}
#endif

static BOOL linear_supported(void)
{
#ifdef RS_GLIDE3
    if (g.pp.Windowed) {
        if (!g.rgba)
            return (!g.pp.EnableAutoDepthStencil || g.pp.AutoDepthStencilFormat == D3DFMT_D16_LOCKABLE) &&
                   display_query(ND2_LFB_WINDOW565_QUERY) == ND2_LFB_WINDOW565;
        return g.wide_pixel && g.prefog && g.state.width <= 1024 &&
               display_query(ND2_LFB_WINDOW_QUERY) == ND2_LFB_WINDOW32;
    }
    if (g.rgba) return g.wide_pixel && g.prefog &&
                       display_query(ND2_LFB_ARGB_QUERY) == ND2_LFB_ARGB;
#endif
    return display_query(RS8_GLIDE_QUERY) == RS8_GLIDE_REPLY &&
           display_query(ND2_LFB_QUERY) == ND2_LFB_REPLY;
}

// A locked, unbound texture keeps the DirectDraw view mapped. NT5
// VirtualQuery walks every page from the address to the end of the
// region. Remember only that verified suffix, never a process pointer
// across release or reset. Send the driver offsets, not pointers.
static LfbMapping linear_mapping;

static BOOL linear_offset(const D3DLOCKED_RECT *view, unsigned height, LfbMapping *mapping, uint32_t *offset)
{
    if (!view->pBits || view->Pitch <= 0 || view->Pitch > 4096 || !height || height > 1024)
        return FALSE;
    unsigned address = (uintptr_t)view->pBits, length = view->Pitch * height;
    if (!lfb_contains(mapping, address, length)) {
        MEMORY_BASIC_INFORMATION info;
        if (VirtualQuery(view->pBits, &info, sizeof info) != sizeof info ||
            info.Type != MEM_MAPPED || info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            !lfb_mapping(mapping, (uintptr_t)info.AllocationBase, (uintptr_t)info.BaseAddress,
                         info.RegionSize, address, length)) return FALSE;
    }
    *offset = address - mapping->base;
    return TRUE;
}

#ifdef RS_GLIDE21
// An early client can request a pointer before Begin and keep it over
// several End/Begin pairs, even across a 16/32-bit write mode change.
// Keep unbound locks until close/reset. The write size may change,
// but a retained read pointer always sees 16-bit samples.
static void release_linear21(void)
{
    linear_mapping = (LfbMapping){0};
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
        LfbMapping mapping = linear_mapping;
        uint32_t offset;
        if (view.Pitch == ND2_LFB_PITCH21 * (read ? 2 : 4) && linear_offset(&view, rows, &mapping, &offset)) {
            linear_mapping = mapping;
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
#else
// Retain at most one unbound texture per context. The render and
// depth surfaces themselves are acquired anew for every lock.
static struct {
    IDirect3DTexture8 *texture;
    D3DLOCKED_RECT view;
    unsigned bytes, rows;
} aperture;

static void release_aperture(void)
{
    linear_mapping = (LfbMapping){0};
    if (!aperture.texture) return;
    success(IDirect3DTexture8_UnlockRect(aperture.texture, 0));
    IDirect3DTexture8_Release(aperture.texture);
    aperture.texture = NULL;
    aperture.view = (D3DLOCKED_RECT){0};
    aperture.bytes = aperture.rows = 0;
}

static BOOL reserve_aperture(unsigned w, unsigned h, unsigned bytes)
{
    if (aperture.texture && aperture.bytes == bytes && aperture.rows >= h &&
        aperture.view.Pitch >= (int)(w * bytes)) return TRUE;
    release_aperture();
    unsigned tw = 1, th = 1;
    while (tw < w) tw *= 2;
    while (th < h) th *= 2;
    D3DFORMAT f = bytes == 4 ? D3DFMT_A8R8G8B8 : D3DFMT_R5G6B5;
    IDirect3DTexture8 *texture = NULL;
    if (!success(IDirect3DDevice8_CreateTexture(g.dev, tw, th, 1, D3DUSAGE_DYNAMIC, f,
                                               D3DPOOL_DEFAULT, &texture)) || !texture) return FALSE;
    if (!success(IDirect3DTexture8_LockRect(texture, 0, &aperture.view, NULL, D3DLOCK_DISCARD))) {
        IDirect3DTexture8_Release(texture);
        return FALSE;
    }
    aperture.texture = texture;
    aperture.bytes = bytes;
    aperture.rows = th;
    return TRUE;
}
#endif

static void invalidate_linear(void)
{
#ifdef RS_GLIDE21
    // Early clients retain their pointers until reset or close.
    linear_mapping = (LfbMapping){0};
#else
    release_aperture();
#endif
}

static BOOL linear_end(void)
{
    g.linear_texture = NULL;
    return display_query(ND2_LFB_END) == ND2_LFB_REPLY;
}

static BOOL bind_linear(unsigned format, unsigned origin, Mapping2 *out, BOOL raw)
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
#ifdef RS_GLIDE3
    if (g.pp.Windowed && !g.rgba && !raw) p.version = ND2_LFB_WINDOW565;
    if (!raw && narrow_equation(s))
        p.dither |= ND2_LFB_H5 | (s->pixel.rgb_op << 4) | (s->pixel.alpha_op << 6);
    if (g.argb1555) {
        p.version = raw ? ND2_LFB_RAW1555 : ND2_LFB_1555;
        if (!raw) p.dither |= (s->aux_alpha & 3) << 2;
    }
    if (g.rgba && raw) {
        BOOL z = aux || format == LFB_Z32 || lfb_combined(format);
        if (!g.wide_pixel || !g.prefog || g.locked_z || (z && !g.pp.EnableAutoDepthStencil)) return FALSE;
        bytes = nd2_lfb_size32(format);
        aux = have_z = FALSE; // Map only colour. The driver supplies the attached D24S8.
        p.version = z ? ND2_LFB_RAW_Z32 : ND2_LFB_RAW32;
        p.write_rgb = !z || lfb_combined(format) ? 15 : 0;
        p.write_z = z;
        p.wide = (ND2Lfb32){.alpha_func=7, .rgb_src=4, .alpha_src=4};
    } else if (g.rgba) {
        if (!g.wide_pixel || !nd2_lfb_rgb_factor(s->src) || !nd2_lfb_rgb_factor(s->dst))
            return FALSE;
        const Pixel3 *t = &s->pixel;
        bytes = nd2_lfb_size32(format);
        // Even a Z-only source can generate colour. We hold the
        // selected page, the driver supplies the attached D24S8.
        aux = have_z = FALSE;
        p.version = g.pp.Windowed ? ND2_LFB_WINDOW32 : ND2_LFB_ARGB;
        p.mode = g.pp.EnableAutoDepthStencil ? s->depth : 0;
        p.write_z = g.pp.EnableAutoDepthStencil && s->write_z;
        p.write_rgb = s->mask;
        p.wide = (ND2Lfb32){
            .alpha_func=s->test, .alpha_ref=s->reference,
            .stencil=t->stencil, .st_func=t->func, .st_ref=t->ref,
            .st_read=t->read, .st_write=t->write, .st_fail=t->fail,
            .st_zfail=t->zfail, .st_pass=t->pass,
            .rgb_src=s->src, .rgb_dst=s->dst, .rgb_op=t->rgb_op,
            .alpha_src=t->src, .alpha_dst=t->dst, .alpha_op=t->alpha_op,
            .constant=s->constant
        };
    }
#endif
    memcpy(p.fog_table, s->fog_table, sizeof p.fog_table);
#ifndef RS_GLIDE21
    if (!reserve_aperture(w, h, bytes)) return FALSE;
#endif
    LfbMapping mapping = linear_mapping;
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
    IDirect3DTexture8 *texture = g.lfb21.window;
    void *pixels = g.lfb21.mapping.pBits;
#else
    if (aperture.view.Pitch < (int)(w * bytes) ||
        !linear_offset(&aperture.view, h, &mapping, &p.window)) return FALSE;
    p.stride = aperture.view.Pitch;
    IDirect3DTexture8 *texture = aperture.texture;
    void *pixels = aperture.view.pBits;
#endif
    HDC dc = GetDC(NULL);
    int code = dc ? ExtEscape(dc, ND2_LFB_BEGIN, sizeof p, (const char *)&p, 0, NULL) : 0;
    if (dc) ReleaseDC(NULL, dc);
    if (code != ND2_LFB_REPLY) return FALSE;
    linear_mapping = mapping;
    g.linear_texture = texture;
    *out = (Mapping2){sizeof *out, pixels, nd2_lfb_stride(&p), format, origin};
    return TRUE;
}

static BOOL linear_begin(unsigned format, unsigned origin, Mapping2 *out, BOOL raw)
{
    if (bind_linear(format, origin, out, raw)) return TRUE;
    invalidate_linear();
    return FALSE;
}
