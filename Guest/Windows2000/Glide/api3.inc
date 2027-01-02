/* Windows Glide 3 context, query and vertex-layout interface. One
 * application-local device, with new handles on each successful open.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef struct { int mode, refresh, colors, auxiliary; } Mode3;

typedef struct { unsigned id; HMONITOR monitor; unsigned reserved; } Device3;
_Static_assert(sizeof(Device3) == 12, "Win32 Glide device record");

// H3 and H5 return the total count, even for a short or absent list.
// The same HAL adapter backs the context before and after a mode set.
unsigned WINAPI grDeviceQueryExt(Device3 *list, unsigned count)
{
    D3DCAPS8 caps;
    HMONITOR monitor = NULL;
    BOOL write = list && count;
    if (!board_info(&caps, NULL, write ? &monitor : NULL)) return 0;
    if (write) {
        list->id = 0;
        list->monitor = monitor;
    }
    return 1;
}

#include "settings3.inc"

static void enable_mode3(unsigned mode, BOOL enabled)
{
    if (mode == 6) { // GR_TEXTURE_UMA_EXT is also valid before opening a context.
        texture_uma(enabled);
        return;
    }
    if (!g.dev) return;
    switch (mode) {
    case 1: // GR_AA_ORDERED only changes the geometry we emit.
        g.ordered = enabled ? AA_ALL : 0;
        break;
    // Glide 3 also exposes individual controls to its OpenGL layer.
    case 0x10001: case 0x10002: case 0x10003: {
        unsigned mask = 1u << (mode-0x10001);
        if (enabled) g.ordered |= mask;
        else g.ordered &= ~mask;
        break;
    }
    case 2: // GR_ALLOW_MIPMAP_DITHER gates subsequent grTexMipMapMode calls.
        g.allow_mip_dither = enabled;
        break;
    case 7: // GR_STENCIL_MODE_EXT
        if (g.wide_pixel && g.pp.EnableAutoDepthStencil) set_state(&g.state.pixel.stencil, !!enabled);
        break;
    case 5: // GR_VIDEO_SMOOTHING
        if (!g.pp.Windowed) video_smoothing(enabled);
        break;
    }
}

void WINAPI grEnable(unsigned mode) { enable_mode3(mode, TRUE); }
void WINAPI grDisable(unsigned mode) { enable_mode3(mode, FALSE); }

unsigned WINAPI grGet(unsigned id, unsigned bytes, int *out)
{
    const Transform3 *v = &g.state.transform;
    int data[8] = {0};
    unsigned n = 1;
    if (!out) return 0;
    switch (id) {
    case 0x01:
        data[0] = g.dev && !g.pp.EnableAutoDepthStencil ? 0 : g.rgba ? 32 : 16;
        break;
    case 0x02:
        n = 4;
        if (g.rgba) data[0] = data[1] = data[2] = data[3] = 8;
        else if (g.argb1555) { data[0] = data[1] = data[2] = 5; data[3] = 1; }
        else { data[0] = data[2] = 5; data[1] = 6; }
        break;
    case 0x03: // GR_FIFO_FULLNESS
        if (bytes != 2 * sizeof(int) || !g.dev || g.lost) return 0;
        n = 2;
        data[1] = glide_fifo_used(grSstStatus());
        data[0] = glide_fifo_expanded(data[1]);
        break;
    case 0x04: data[0] = 64; break;
    case 0x05: case 0x2a: { // GR_GAMMA_TABLE_ENTRIES, GR_BITS_GAMMA
        D3DCAPS8 caps;
        BOOL ok = g.dev ? g.gamma_supported :
                  board_caps(&caps, NULL) && (caps.Caps2 & D3DCAPS2_FULLSCREENGAMMA) && virtual_screen();
        if (!ok) return 0;
        data[0] = id == 0x05 ? GAMMA_ENTRIES : 8;
        break;
    }
    case 0x06: data[0] = sizeof(SavedState); break;
    case 0x07: data[0] = sizeof(Layout3); break;
    case 0x08:
        if (bytes != sizeof(int)) return 0;
        data[0] = grSstIsBusy();
        break;
    case RS8_GLIDE_EQ_QUERY:
        if (bytes != sizeof(int) ||
            display_query(RS8_GLIDE_EQ_QUERY) != RS8_GLIDE_EQ_REPLY) return 0;
        data[0] = RS8_GLIDE_EQ_REPLY;
        break;
    case RS8_GLIDE_SS8_QUERY:
        if (bytes != sizeof(int) ||
            display_query(RS8_GLIDE_SS8_QUERY) != RS8_GLIDE_SS8_REPLY) return 0;
        data[0] = RS8_GLIDE_SS8_REPLY;
        break;
    case RS8_GLIDE_SS4_QUERY:
        if (bytes != sizeof(int) ||
            display_query(RS8_GLIDE_SS4_QUERY) != RS8_GLIDE_SS4_REPLY) return 0;
        data[0] = RS8_GLIDE_SS4_REPLY;
        break;
    case RS8_GLIDE_SS2A8_QUERY:
        if (bytes != sizeof(int) ||
            display_query(RS8_GLIDE_SS2A8_QUERY) != RS8_GLIDE_SS2A8_REPLY) return 0;
        data[0] = RS8_GLIDE_SS2A8_REPLY;
        break;
    case RS8_GLIDE_SS2A1_QUERY:
        if (bytes != sizeof(int) ||
            display_query(RS8_GLIDE_SS2A1_QUERY) != RS8_GLIDE_SS2A1_REPLY) return 0;
        data[0] = RS8_GLIDE_SS2A1_REPLY;
        break;
    case RS8_GLIDE_SS2_QUERY:
        if (bytes != sizeof(int) ||
            display_query(RS8_GLIDE_SS2_QUERY) != RS8_GLIDE_SS2_REPLY) return 0;
        data[0] = RS8_GLIDE_SS2_REPLY;
        break;
    case RS8_GLIDE_S8Z24_QUERY:
        // MesaFX selects a WGL format before it can create a device.
        // Earlier drivers also implement this individual format query.
        if (bytes != sizeof(int) ||
            display_query(RS8_GLIDE_S8Z24_QUERY) != RS8_GLIDE_S8Z24_REPLY) return 0;
        data[0] = RS8_GLIDE_S8Z24_REPLY;
        break;
    case 0x09: data[0] = linear_supported(); break;
    // GR_MEMORY_UMA describes a unified framebuffer and texture
    // store. TEXUMA only joins the two texture address spaces.
    case 0x0e: case 0x10: case 0x23: break;
    case 0x0a: data[0] = big_textures() ? 2048 : 256; break; // GR_MAX_TEXTURE_SIZE
    case 0x0b: data[0] = 3; break;
    case 0x0c: data[0] = 4 << 20; break;
    case 0x0d: data[0] = tmu_window(&g.state, 0).bytes; break;
    case 0x0f: {
        Board2 board;
        data[0] = grSstQueryBoards(&board) ? board.count : 0;
        break;
    }
    case 0x11: case 0x16: data[0] = 1; break;
    case 0x12: // GR_NUM_SWAP_HISTORY_BUFFER
        if (!g.swap_history || g.lost) return 0;
        data[0] = 8;
        break;
    case 0x13: data[0] = texture_units(); break;
    case 0x14:
        if (bytes != sizeof(int)) return 0;
        data[0] = grBufferNumPending();
        break;
    case 0x15: data[0] = 2; break;
    case 0x17: data[0] = g.lines; break;
    case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: {
        static const unsigned field[] = {RS8_STAT_ALPHA, RS8_STAT_CHROMA, RS8_STAT_DEPTH, RS8_STAT_IN, RS8_STAT_OUT};
        DWORD values[RS8_STAT_COUNT];
        if (bytes != sizeof(int) || !read_pixel_stats(values)) return 0;
        data[0] = values[field[id - 0x18]];
        break;
    }
    case 0x1e: data[0] = g.points; break;
    case 0x1f: data[0] = g.incoming; break;
    case 0x20: data[0] = g.submitted; break;
    case 0x22: { // GR_SWAP_HISTORY, newest first
        if (bytes != sizeof data || !g.swap_history || g.lost) return 0;
        HDC dc = GetDC(NULL);
        if (!dc) return 0;
        DWORD packed = 0;
        int result = ExtEscape(dc, RS8_GLIDE_HISTORY_QUERY, 0, NULL, sizeof packed, (LPSTR)&packed);
        ReleaseDC(NULL, dc);
        if (result != RS8_GLIDE_HISTORY_REPLY) return 0;
        n = 8;
        for (unsigned i = 0; i < n; ++i) data[i] = (packed >> (4*i)) & 15;
        break;
    }
    case 0x24: data[0] = 8; break;
    case 0x25: { // GR_VIDEO_POSITION, vertical then horizontal
        if (bytes != 2 * sizeof(int)) return 0;
        unsigned sample = display_sample();
        if (!rs8_glide_beam_valid(sample)) return 0;
        n = 2;
        data[0] = sample & 1023;
        data[1] = (sample >> 16) & 2047;
        break;
    }
    case 0x26:
        n = 4;
        data[0] = v->x;
        data[1] = v->y;
        data[2] = v->width;
        data[3] = v->height;
        break;
    case 0x27: n = 2; data[1] = g.rgba ? 0xffffff : 65535; break;
    case 0x28: n = 2; data[0] = g.rgba ? 0xffffff : 65535; break;
    default: return 0;
    }
    if (bytes != n * sizeof(int)) return 0;
    memcpy(out, data, bytes);
    return bytes;
}

// The capability belongs to both the Windows driver and the machine
// it runs on. Resolve it before window creation for MesaFX as well.
static BOOL combine_available(void)
{
    if (g.dev) return g.glide_combine;
    D3DCAPS8 caps;
    return board_caps(&caps, NULL) && caps.PixelShaderVersion >= D3DPS_VERSION(1,4) &&
           (caps.RasterCaps & D3DPRASTERCAPS_MIPMAPLODBIAS) && virtual_screen() &&
           display_query(RS8_GLIDE_COMBINE_QUERY) == RS8_GLIDE_COMBINE_REPLY;
}

void WINAPI grConstantColorValueExt(unsigned unit, DWORD value)
{
    if (g.glide_combine && valid_unit(unit))
        set_state(&g.state.h5.constant[unit], pack_color(g.state.order, value));
}

void WINAPI grColorCombineExt(unsigned a, unsigned ma, unsigned b, unsigned mb,
                              unsigned c, BOOL ci, unsigned d, BOOL di, unsigned shift, BOOL invert)
{
    if (!g.glide_combine) return;
    unsigned v = h5_pack(a, ma, b, mb, c, ci, d, di, shift, invert);
    if (v) set_state(&g.state.h5.channel[2][0], v);
}

void WINAPI grAlphaCombineExt(unsigned a, unsigned ma, unsigned b, unsigned mb,
                              unsigned c, BOOL ci, unsigned d, BOOL di, unsigned shift, BOOL invert)
{
    if (!g.glide_combine) return;
    unsigned v = h5_pack(a, ma, b, mb, c, ci, d, di, shift, invert);
    if (v) set_state(&g.state.h5.channel[2][1], v);
}

void WINAPI grTexColorCombineExt(unsigned unit, unsigned a, unsigned ma, unsigned b, unsigned mb,
                                 unsigned c, BOOL ci, unsigned d, BOOL di, unsigned shift, BOOL invert)
{
    if (!g.glide_combine || !valid_unit(unit)) return;
    unsigned v = h5_pack(a, ma, b, mb, c, ci, d, di, shift, invert);
    if (v) set_state(&g.state.h5.channel[1-unit][0], v);
}

void WINAPI grTexAlphaCombineExt(unsigned unit, unsigned a, unsigned ma, unsigned b, unsigned mb,
                                 unsigned c, BOOL ci, unsigned d, BOOL di, unsigned shift, BOOL invert)
{
    if (!g.glide_combine || !valid_unit(unit)) return;
    unsigned v = h5_pack(a, ma, b, mb, c, ci, d, di, shift, invert);
    if (v) set_state(&g.state.h5.channel[1-unit][1], v);
}

// The H5 PIXEXT token lets clients load the whole pixel interface,
// including MesaFX's use of the extended equations on a 565 page.
// Test the device, not the currently selected framebuffer format.
static BOOL pixel_extensions3(void)
{
    return display_query(RS8_GLIDE_EQ_QUERY) == RS8_GLIDE_EQ_REPLY &&
           display_query(RS8_GLIDE_8888_QUERY) == RS8_GLIDE_8888_REPLY &&
           display_query(RS8_GLIDE_Z24_QUERY) == RS8_GLIDE_Z24_REPLY &&
           display_query(RS8_GLIDE_S8Z24_QUERY) == RS8_GLIDE_S8Z24_REPLY &&
           display_query(ND2_1555_QUERY) == ND2_LFB_1555 &&
           display_query(RS8_GLIDE_SS2_QUERY) == RS8_GLIDE_SS2_REPLY &&
           display_query(RS8_GLIDE_SS2A1_QUERY) == RS8_GLIDE_SS2A1_REPLY &&
           display_query(RS8_GLIDE_SS2A8_QUERY) == RS8_GLIDE_SS2A8_REPLY &&
           display_query(RS8_GLIDE_SS4_QUERY) == RS8_GLIDE_SS4_REPLY &&
           display_query(RS8_GLIDE_SS8_QUERY) == RS8_GLIDE_SS8_REPLY;
}

const char *WINAPI grGetString(unsigned id)
{
    switch (id) {
    case 0xa0: {
        // Applications can enumerate extensions before opening a window.
        D3DCAPS8 caps;
        BOOL mirror = g.mirror, range = g.glide_range, fog = g.glide_fog, tex = g.tex_chroma;
        BOOL gamma = g.gamma_supported, dual = g.ps14, combine = g.glide_combine;
        if (!g.dev) {
            BOOL query = board_caps(&caps, &tex);
            BOOL rs = query && virtual_screen();
            gamma = rs && (caps.Caps2 & D3DCAPS2_FULLSCREENGAMMA);
            mirror = query && (caps.TextureAddressCaps & D3DPTADDRESSCAPS_MIRROR);
            dual = query && caps.PixelShaderVersion >= D3DPS_VERSION(1,4);
            range = has_glide_range(rs, dual);
            combine = rs && dual && (caps.RasterCaps & D3DPRASTERCAPS_MIPMAPLODBIAS) &&
                      display_query(RS8_GLIDE_COMBINE_QUERY) == RS8_GLIDE_COMBINE_REPLY;
            fog = has_glide_fog(has_glide_mips(rs, query && (caps.RasterCaps & D3DPRASTERCAPS_MIPMAPLODBIAS)),
                                &caps);
        }
        // Keep each returned pointer valid even across resizes and re-queries.
        // MesaFX searches for " NAME " including both spaces, even
        // for the first and last token. Use the Glide 3 H5 convention.
#define GLIDE_PIXEXT " PIXEXT"
#define GLIDE_EXTENSIONS(extra) GLIDE_PIXEXT " PALETTE6666" extra " ", \
                                GLIDE_PIXEXT " TEXMIRROR PALETTE6666" extra " ", \
                                GLIDE_PIXEXT " PALETTE6666 CHROMARANGE" extra " ", \
                                GLIDE_PIXEXT " TEXMIRROR PALETTE6666 CHROMARANGE" extra " "
#define GLIDE_DISPLAY(extra) GLIDE_EXTENSIONS(extra), GLIDE_EXTENSIONS(" FOGCOORD" extra), \
                             GLIDE_EXTENSIONS(" TEXCHROMA TEXFMT" extra), \
                             GLIDE_EXTENSIONS(" FOGCOORD TEXCHROMA TEXFMT" extra)
#define GLIDE_STORAGE(extra) GLIDE_DISPLAY(extra), GLIDE_DISPLAY(" GETGAMMA" extra), \
                             GLIDE_DISPLAY(" TEXUMA" extra), GLIDE_DISPLAY(" GETGAMMA TEXUMA" extra)
#define GLIDE_PATHS(extra) GLIDE_STORAGE(extra), GLIDE_STORAGE(" COMBINE" extra)
        static const char *const names[] = {
            GLIDE_PATHS(""), GLIDE_PATHS(" TEXTUREBUFFER")
        };
#undef GLIDE_PATHS
#undef GLIDE_STORAGE
#undef GLIDE_DISPLAY
#undef GLIDE_EXTENSIONS
        unsigned index = (mirror ? 1 : 0) | (range ? 2 : 0) | (fog ? 4 : 0) | (tex ? 8 : 0) |
                         (gamma ? 16 : 0) | (dual ? 32 : 0) | (combine ? 64 : 0) |
                         ((g.dev ? g.tb.supported : has_texture_buffers3()) ? 128 : 0);
        // Both variants share the same immutable string including the
        // space before the first token on older drivers.
        return names[index] + (pixel_extensions3() ? 0 : sizeof(GLIDE_PIXEXT) - 1);
#undef GLIDE_PIXEXT
    }
    case 0xa1: return "RS-GPU";
    case 0xa2: return "NP2A-RS Glide (Direct3D 8)";
    case 0xa3: return "NP2A-RS";
    case 0xa4: return "3.10 (NP2A-RS compatibility)";
    default: return NULL;
    }
}

void WINAPI grChromaRangeExt(DWORD first, DWORD second, unsigned mode)
{
    // GR_CHROMARANGE_RGB_ALL_EXT is the only defined comparison.
    if (!g.dev || !g.glide_range || mode != 0) return;
    grChromakeyValue(first);
    set_state(&g.state.chroma, (g.state.chroma & CHROMA_ON) | (pack_color(g.state.order, second) << 8));
}

void WINAPI grChromaRangeModeExt(unsigned mode)
{
    if (!g.dev || !g.glide_range || mode > 1) return;
    set_state(&g.state.chroma, (g.state.chroma & ~RANGE_ON) | (mode ? RANGE_ON : 0));
}

void WINAPI grTexChromaModeExt(unsigned unit, unsigned mode)
{
    if (!g.dev || !g.tex_chroma || !valid_unit(unit) || mode > 1) return;
    TexChroma *key = g.state.tex_chroma + unit;
    if (mode != key->enabled) {
        invalidate_image();
        key->enabled = mode;
    }
}

void WINAPI grTexChromaRangeExt(unsigned unit, DWORD first, DWORD second, unsigned mode)
{
    if (!g.dev || !g.tex_chroma || !valid_unit(unit) || mode != 0) return;
    TexChroma *key = g.state.tex_chroma + unit;
    KeyRange range = tex_chroma_range(g.state.order, first, second);
    if (range.low != key->rgb.low || range.high != key->rgb.high) {
        if (key->enabled) invalidate_image();
        key->rgb = range;
    }
}

BOOL WINAPI grSurfaceCalcTextureWHDExt(const Texture2 *info, unsigned *w, unsigned *h, unsigned *bits)
{
    return surface_extent3(info, w, h, bits);
}

// Optional companion to the ordinary depth table set by MesaFX.
static BOOL WINAPI eye_range(const float *range)
{
    if (!range) return FALSE;
    float first = range[0], last = range[1];
    if (!g.dev || !g.eye_supported || !g.glide_fog || g.state.fog != 2 ||
        !(first >= 0 && last > first && last <= 65536)) return FALSE;
    invalidate();
    memcpy(&g.state.eye_start, &first, 4);
    memcpy(&g.state.eye_end, &last, 4);
    return TRUE;
}

FARPROC WINAPI grGetProcAddress(const char *name)
{
    if (!name || *name != 'g') return NULL;
    if (!lstrcmpA(name, "grNP2AEyeFog"))
        return g.dev && g.eye_supported && g.glide_fog ? (FARPROC)eye_range : NULL;
    if (!lstrcmpA(name, "grNP2AResizeWindow"))
        return g.dev && g.pp.Windowed ? (FARPROC)resize_window3 : NULL;
    if ((!lstrcmpA(name, "grTextureBufferExt") || !lstrcmpA(name, "grTextureAuxBufferExt") ||
         !lstrcmpA(name, "grAuxBufferExt")) && !(g.dev ? g.tb.supported : has_texture_buffers3()))
        return NULL;
    if ((!lstrcmpA(name, "grBufferClearExt") || !lstrcmpA(name, "grAlphaBlendFunctionExt") ||
         !lstrcmpA(name, "grStencilFuncExt") || !lstrcmpA(name, "grStencilMaskExt") ||
         !lstrcmpA(name, "grStencilOpExt") || !lstrcmpA(name, "grLfbConstantStencilExt") ||
         !lstrcmpA(name, "grTBufferWriteMaskExt")) &&
        display_query(RS8_GLIDE_Z24_QUERY) != RS8_GLIDE_Z24_REPLY) return NULL;
    if ((!lstrcmpA(name, "grSstWinOpenExt") || !lstrcmpA(name, "grColorMaskExt")) &&
        display_query(RS8_GLIDE_8888_QUERY) != RS8_GLIDE_8888_REPLY) return NULL;
    if (!g.stipple_supported &&
        (!lstrcmpA(name, "grStippleMode") || !lstrcmpA(name, "grStipplePattern"))) return NULL;
    if ((!lstrcmpA(name, "grColorCombineExt") || !lstrcmpA(name, "grAlphaCombineExt") ||
         !lstrcmpA(name, "grTexColorCombineExt") || !lstrcmpA(name, "grTexAlphaCombineExt") ||
         !lstrcmpA(name, "grConstantColorValueExt")) && !combine_available()) return NULL;
    // The public lookup takes bare names. The Windows imports use
    // stdcall decoration. Generate this table from the same .def file.
    static const struct { const char *name, *symbol; } table[] = {
#include "glide3-symbols.inc"
    };
    for (unsigned i = 0; i < sizeof table / sizeof *table; ++i)
        if (!lstrcmpA(table[i].name, name)) {
            HMODULE module = GetModuleHandleA("glide3x.dll");
            return module ? GetProcAddress(module, table[i].symbol) : NULL;
        }
    return NULL;
}

int WINAPI grQueryResolutions(const Mode3 *filter, Mode3 *out)
{
    static const int modes[] = {
        7, 8, 12,
#define GAME_ID(i,id,w,h,ht,vt) id,
        ND2_EXTRA_MODES(GAME_ID)
#undef GAME_ID
    };
    if (!filter) return 0;
    Mode3 f = *filter;
    unsigned count = 0;
    if (f.refresh != -1 && f.refresh != 0) return 0;
    // A newer DLL may be copied onto a disk with an older miniport.
    // Advertise extra resolutions only if the actual runtime lists them.
    unsigned allowed = (1u << 7) | (1u << 8) | (1u << 12);
    IDirect3D8 *api = g.api ? g.api : Direct3DCreate8(D3D_SDK_VERSION);
    if (api) {
        UINT n = IDirect3D8_GetAdapterModeCount(api, 0);
        for (UINT j = 0; j < n; ++j) {
            D3DDISPLAYMODE m;
            if (FAILED(IDirect3D8_EnumAdapterModes(api, 0, j, &m)) || m.Format != D3DFMT_R5G6B5) continue;
            for (unsigned i = 3; i < sizeof modes / sizeof *modes; ++i) {
                unsigned w, h;
                if (resolution(modes[i], &w, &h) && w == m.Width && h == m.Height) allowed |= 1u << modes[i];
            }
        }
        if (api != g.api) IDirect3D8_Release(api);
    }
    int max_colors = f.colors != 2 && triple_supported() ? 3 : 2;
    for (unsigned i = 0; i < sizeof modes / sizeof *modes; ++i) {
        if (!(allowed & (1u << modes[i]))) continue;
        if (f.mode != -1 && f.mode != modes[i]) continue;
        for (int colors = 2; colors <= max_colors; ++colors) {
            if (f.colors != -1 && f.colors != colors) continue;
            for (int aux = 0; aux <= 1; ++aux) {
                if (f.auxiliary != -1 && f.auxiliary != aux) continue;
                if (out) out[count] = (Mode3){modes[i], 0, colors, aux};
                ++count;
            }
        }
    }
    return (int)(count * sizeof(Mode3));
}

BOOL WINAPI grReset(unsigned what)
{
    switch (what) {
    case 0x17: g.lines = 0; break;
    case 0x1d: return reset_pixel_stats();
    case 0x1e: g.points = 0; break;
    case 0x21: g.incoming = g.submitted = 0; break;
    case 0x29:
        if (g.state.eye_start != g.state.eye_end) invalidate();
        g.state.transform.layout = (Layout3){0};
        g.chain.count = 0;
        break;
    default: return FALSE;
    }
    return TRUE;
}

void WINAPI grFlush(void) { flush(); }
void WINAPI grFinish(void) { grSstIdle(); }

void WINAPI grVertexLayout(unsigned param, int offset, unsigned mode)
{
    if (g.state.eye_start != g.state.eye_end && (param == 4 || param == 0x50)) invalidate();
    if (set_layout3(&g.state.transform.layout, param, offset, mode)) g.chain.count = 0;
}

void WINAPI grGlideGetVertexLayout(void *out)
{
    if (out) memcpy(out, &g.state.transform.layout, sizeof(Layout3));
}

void WINAPI grGlideSetVertexLayout(const void *ptr)
{
    if (!ptr) return;
    Layout3 data;
    memcpy(&data, ptr, sizeof data);
    if (layout_fits3(&data, 65536)) {
        if (g.state.eye_start != g.state.eye_end) invalidate();
        g.state.transform.layout = data;
        g.chain.count = 0;
    }
}

void WINAPI grViewport(int x, int y, int width, int height)
{
    if (width <= 0 || height <= 0) return;
    Transform3 *v = &g.state.transform;
    v->x = x;
    v->y = y;
    v->width = width;
    v->height = height;
}

void WINAPI grDepthRange(float near_z, float far_z)
{
    g.state.transform.near_z = near_z;
    g.state.transform.far_z = far_z;
}

void WINAPI grCoordinateSpace(unsigned clip)
{
    if (clip > 1) return;
    if (g.state.eye_start != g.state.eye_end) invalidate();
    g.state.transform.clip = clip;
    g.chain.count = 0;
}

#include "array3.inc"
