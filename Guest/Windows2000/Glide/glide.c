/* NP2A-RS. Application-local Glide compatibility for Windows 2000.
 * Build an ordinary, lockable Direct3D 8 HAL surface on the guest.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d8.h>
#include <stddef.h>
#include "layout.h"
#include "clip.h"
#include "multibase.h"
#include "../../../Sources/NP2Core/rs/nd2_lfb.h"
#include "../../../Sources/NP2Core/rs/voodoo2/glide8.h"
#include "../../../Sources/NP2Core/rs/voodoo2/mip8.h"
#include "tmupipe.h"
#include "gamma.h"
#include "lod.h"
#ifdef RS_GLIDE3
#include "../../../Sources/NP2Core/rs/nd2_lfb_math.h"
#include "vertex3.h"
#include "buffer3.h"
#include "h5combine.h"
#include "texchroma.h"
#include "fxt1.h"
#include "dxt.h"
#include "video.h"
#include "../../../Sources/NP2Core/rs/stipple.h"
#endif

int _fltused;
_Static_assert(sizeof(void *) == 4 && sizeof(Texture2) == 20 && sizeof(Mapping2) == 20, "Win32 ABI");
_Static_assert(sizeof(TL) == 32 && sizeof(GlideVertex) == 48, "Glide vertex layout");
_Static_assert(sizeof(Vertex2) == 60 && sizeof(Board2) == 40, "two texture slots");

void *memcpy(void *dest, const void *src, size_t n)
{
    void *out = dest;
    __asm__ volatile("rep movsb" : "+D"(dest), "+S"(src), "+c"(n) :: "memory");
    return out;
}

void *memset(void *dest, int value, size_t n)
{
    void *out = dest;
    __asm__ volatile("rep stosb" : "+D"(dest), "+c"(n) : "a"(value) : "memory");
    return out;
}

#ifndef GLIDE_EVENT
#define GLIDE_EVENT(...) ((void)0)
#endif

typedef struct { unsigned min, mag, clamp_u, clamp_v, mip; } Sampler;
typedef struct {
    Layout layout;
    TexBases bases;
    TexMap map;
    unsigned address;
    BOOL bound;
#ifndef RS_GLIDE3
    unsigned handle;
#endif
} TextureSource;
#ifndef RS_GLIDE3
enum { DELTA0 = 1u << 31 };
#endif

#ifdef RS_GLIDE3
typedef struct {
    unsigned src, dst, rgb_op, alpha_op;
    unsigned stencil, func, ref, read, write, fail, zfail, pass;
} Pixel3;
#endif

typedef struct {
    unsigned width, height, order, origin, selected;
    unsigned left, top, right, bottom, cull;
    unsigned depth, compare, write_z, test, reference, src, dst, mask;
    unsigned dither;
    int bias;
    Sampler sampler[2];
    unsigned hints, fog, fog_color;
    BYTE fog_table[64];
    unsigned constant, key, chroma;
    Combine rgb, alpha;
    TexOp op[2];
#ifdef RS_GLIDE3
    Transform3 transform;
#endif
    TextureSource image[2];
    unsigned front, lfb;
    unsigned lfb_alpha, lfb_depth;
    unsigned aux_alpha; // low two bits select ZERO/ONE factors, bit 2 enables writes
    unsigned texture_lighting;
    unsigned ncc[2];
#ifdef RS_GLIDE3
    TexChroma tex_chroma[2];
    BOOL unified;
    GlideH5 h5;
    Pixel3 pixel;
    BYTE lfb_stencil;
    unsigned tbuffer;
#else
    unsigned delta_rgb;
#endif
} State;

enum { MAX_BATCH = 3 * 512, MAX_PROGRAMS = 16 };
typedef struct { GlideProgram program; DWORD handle; } CachedProgram;
static struct {
    IDirect3D8 *api;
    IDirect3DDevice8 *dev;
    D3DPRESENT_PARAMETERS pp;
    DWORD device_thread;
    BOOL resetting;
    IDirect3DSurface8 *locked, *locked_z;
    IDirect3DTexture8 *linear_texture;
    D3DLOCKED_RECT rect, rect_z;
    unsigned lock_type, lock_target, lock_origin, lock_format, lock_layout;
    BOOL scene, dirty, texture_dirty, lost, ps14, second_bound;
    BOOL glide_depth, lod_supported, glide_mips, glide_tmu, glide_fog, glide_dither, glide_alpha, color_mask;
#ifdef RS_GLIDE3
    BOOL glide_range, tex_chroma, stipple_supported, glide_combine;
    unsigned samples;
    BOOL h5_active, argb1555, rgba, rgba_mapped, wide_pixel, narrow_eq, prefog, aux_detached, aux_staged, big_textures;
    D3DRECT aux_area; // Empty for whole-plane locks and older drivers.
    struct {
        BOOL supported, color_on, depth_on;
        TextureBuffer3 image, aux;
        IDirect3DSurface8 *saved, *saved_z, *color, *z;
        D3DRECT clip, texture_clip;
        unsigned origin, texture_origin, request, paused;
    } tb;
    RS8H5State h5;
    ND2Stipple stipple;
#endif
    BOOL timing, pages, pixel_stats, stats_incomplete;
    unsigned raw_writes;
    unsigned page, swap_phase, rotation;
#ifdef RS_GLIDE21
    struct {
        HWND owned;
        IDirect3DTexture8 *window, *reader;
        D3DLOCKED_RECT mapping, view;
        unsigned read, write, format, origin, bypass;
        BOOL reading, writing, active, extra, minimized;
    } lfb21;
#endif
#if defined(RS_GLIDE21) || defined(RS_GLIDE3)
    BOOL video_filter;
#endif
    BOOL gamma_supported, gamma_changed;
    uint8_t gamma_points[3][GAMMA_ENTRIES];
    D3DGAMMARAMP original_gamma, current_gamma;
    Combiner combine;
    TexturePipe pipe;
    CachedProgram programs[MAX_PROGRAMS];
    DWORD active;
    unsigned replace;
#ifdef RS_GLIDE3
    unsigned context;
    BOOL mirror, allow_mip_dither, swap_history;
    unsigned ordered;
    unsigned points, lines, incoming, submitted;
    struct { unsigned mode, count; Vertex3 a, b; } chain;
#endif
    State state;
    TL list[MAX_BATCH];
    Projected second[MAX_BATCH];
    float fog[MAX_BATCH];
    unsigned used;
} g;

// These belong to the library. Closing a window or restoring a saved
// rendering state must not lose a callback or rewind the counters.
typedef void (__cdecl *ErrorCallback)(const char *, BOOL);
static ErrorCallback error_callback;
static BOOL reporting_error;

void WINAPI grErrorSetCallback(ErrorCallback callback)
{
    error_callback = callback;
}

// Callers may select a board or unregister themselves in the callback.
static void glide_error(const char *message, BOOL fatal)
{
    if (error_callback && !reporting_error) {
        reporting_error = TRUE;
        error_callback(message, fatal);
        reporting_error = FALSE;
    }
}

#ifndef RS_GLIDE3
static unsigned tris_processed, tris_drawn;

void WINAPI grResetTriStats(void)
{
    tris_processed = tris_drawn = 0;
}

void WINAPI grTriStats(unsigned *processed, unsigned *drawn)
{
    if (processed) *processed = tris_processed;
    if (drawn) *drawn = tris_drawn;
}
#endif

static BOOL success(HRESULT hr)
{
    if (SUCCEEDED(hr)) return TRUE;
    if (hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET) g.lost = TRUE;
    GLIDE_EVENT("HRESULT %08lx", hr);
    return FALSE;
}

static BOOL flush(void);
static BOOL end_scene(void);
static BOOL select_page(BOOL front);
static unsigned display_query(unsigned query);
static void invalidate(void)
{
    flush();
    g.dirty = TRUE;
    g.combine.inputs = 0;
}

static void invalidate_image(void)
{
    flush();
    g.texture_dirty = TRUE;
}

static BOOL valid_unit(unsigned unit) { return !unit || (unit == 1 && g.ps14); }
static unsigned texture_units(void);
#ifdef RS_GLIDE3
static BOOL big_textures(void);
static BOOL has_texture_buffers3(void);
static BOOL bind_buffers3(void);
static BOOL store_buffers3(void);
static BOOL detach_buffers3(void);
static void release_buffers3(void);
static void render_buffer3(unsigned buffer);
static BOOL buffer_write3(unsigned addr, unsigned end);
static BOOL select_lfb3(unsigned *buffer);
static void restore_lfb3(void);
#endif

#include "textures.inc"
#include "draw.inc"
#include "framebuffer.inc"

#ifndef RS_GLIDE3
void WINAPI guTexMemReset(void);
#endif

#ifdef RS_GLIDE21
static void close_window21(HWND window);
void WINAPI grLfbEnd(void);
#endif

// Import Direct3DCreate8 via the PE import table. The runtime must stay
// mapped for the lifetime of this DLL, across hardware queries and closes.
static void close_device(void)
{
    if (g.locked) unlock_surface();
#if defined(RS_GLIDE21) || defined(RS_GLIDE3)
    if (g.video_filter && !g.lost) display_query(ND2_FILTER_OFF);
#ifdef RS_GLIDE3
    if (g.swap_history && !g.lost) display_query(RS8_GLIDE_HISTORY_OFF);
#endif
#endif
#ifdef RS_GLIDE21
    HWND owned = g.lfb21.owned;
    release_linear21();
#else
    release_aperture();
#endif
    BOOL ended = end_scene();
#ifdef RS_GLIDE3
    if (g.tb.saved) {
        if (!g.lost) detach_buffers3();
        else release_buffers3();
    }
    g.tb.color_on = g.tb.depth_on = FALSE;
#endif
    if (ended && g.rotation && !g.lost) select_page(FALSE);
    if (g.pixel_stats && !g.lost) display_query(RS8_GLIDE_STATS_OFF);
    free_images();
#ifndef RS_GLIDE3
    guTexMemReset();
#endif
    free_programs();
    if (g.gamma_changed && !g.lost)
        IDirect3DDevice8_SetGammaRamp(g.dev, 0, &g.original_gamma);
    if (g.dev) IDirect3DDevice8_Release(g.dev);
    if (g.api) IDirect3D8_Release(g.api);
    memset(&g, 0, sizeof g);
#ifdef RS_GLIDE21
    if (owned) close_window21(owned);
#endif
}

#ifdef RS_GLIDE3
unsigned WINAPI grBufferNumPending(void);
#include "pending.inc"
#endif

void WINAPI grGlideInit(void)
{
    GLIDE_EVENT("init");
    close_device();
#ifdef RS_GLIDE3
    grSetNumPendingBuffers(1);
#else
    grResetTriStats();
#endif
}

void WINAPI grGlideShutdown(void)
{
    GLIDE_EVENT("shutdown");
    error_callback = NULL;
    close_device();
#ifdef RS_GLIDE3
    grSetNumPendingBuffers(1);
#endif
}

static BOOL supports_argb(IDirect3D8 *api)
{
    return SUCCEEDED(IDirect3D8_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, D3DFMT_R5G6B5,
                                                 0, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8));
}

static BOOL board_info(D3DCAPS8 *caps, BOOL *argb, HMONITOR *monitor)
{
    IDirect3D8 *api = g.api ? g.api : Direct3DCreate8(D3D_SDK_VERSION);
    BOOL ok = api && SUCCEEDED(IDirect3D8_GetDeviceCaps(api, 0, D3DDEVTYPE_HAL, caps)) &&
              (caps->DevCaps & D3DDEVCAPS_HWRASTERIZATION) &&
              SUCCEEDED(IDirect3D8_CheckDeviceType(api, 0, D3DDEVTYPE_HAL, D3DFMT_R5G6B5, D3DFMT_R5G6B5, FALSE));
    if (argb) *argb = ok && supports_argb(api);
    if (ok && monitor) *monitor = IDirect3D8_GetAdapterMonitor(api, 0);
    if (api && api != g.api) IDirect3D8_Release(api);
    return ok;
}

static BOOL board_caps(D3DCAPS8 *caps, BOOL *argb)
{
    return board_info(caps, argb, NULL);
}

BOOL WINAPI grSstQueryBoards(Board2 *boards)
{
    GLIDE_EVENT("query");
    if (!boards) return FALSE;
    boards->count = 0;
    D3DCAPS8 caps;
    BOOL ok = board_caps(&caps, NULL);
    if (ok) {
        BOOL dual = caps.PixelShaderVersion >= D3DPS_VERSION(1, 4);
        *boards = (Board2){1, 0, 4, 2, dual ? 2 : 1, 0,
                           {{1, MEM_BYTES >> 20}, {dual, dual ? MEM_BYTES >> 20 : 0}}};
    }
    return ok;
}

static unsigned texture_units(void)
{
    if (g.dev) return g.ps14 ? 2 : 1;
    Board2 hw;
    return grSstQueryBoards(&hw) ? hw.units : 1;
}

BOOL WINAPI grSstQueryHardware(Board2 *boards) { return grSstQueryBoards(boards); }
void WINAPI grSstSelect(int index)
{
    g.state.selected = index;
    if (index != 0) glide_error("grSstSelect: only board 0 is available", TRUE);
}

// Keep display gamma local to an RS-GPU context even if these DLLs
// are accidentally used on hardware with full-screen gamma support.
static unsigned display_query(unsigned query)
{
    HDC dc = GetDC(NULL);
    if (!dc) return 0;
    int result = ExtEscape(dc, query, 0, NULL, 0, NULL);
    ReleaseDC(NULL, dc);
    return result > 0 ? (unsigned)result : 0;
}

#ifdef RS_GLIDE3
static BOOL supports_big_textures(const D3DCAPS8 *caps)
{
    return caps->MaxTextureWidth >= 2048 && caps->MaxTextureHeight >= 2048 &&
           display_query(RS8_GLIDE_BIG_QUERY) == RS8_GLIDE_BIG_REPLY;
}

static BOOL big_textures(void)
{
    if (g.dev) return g.big_textures;
    D3DCAPS8 caps;
    return board_caps(&caps, NULL) && supports_big_textures(&caps);
}

// The mode and word belong to this fullscreen device. The driver
// takes a copy before updating the registers. A mode change alone
// must never restart the shift register.
static BOOL write_stipple(ND2Stipple s, BOOL reload)
{
    HDC dc = GetDC(NULL);
    if (!dc) return FALSE;
    int size = reload && s.mode ? sizeof s : sizeof s.mode;
    int result = ExtEscape(dc, RS8_GLIDE_STIPPLE, size, (const char *)&s, 0, NULL);
    ReleaseDC(NULL, dc);
    return result == RS8_GLIDE_STIPPLE_REPLY;
}

static void open_stipple(void)
{
    g.stipple_supported = g.pixel_stats && display_query(RS8_GLIDE_STIPPLE) == RS8_GLIDE_STIPPLE_REPLY;
    if (g.stipple.mode && (!g.stipple_supported || !write_stipple(g.stipple, TRUE))) {
        g.stipple_supported = FALSE;
        g.stipple = (ND2Stipple){0};
    }
}
#endif

static BOOL virtual_screen(void)
{
    return display_query(RS8_GLIDE_QUERY) == RS8_GLIDE_REPLY;
}

#if defined(RS_GLIDE21) || defined(RS_GLIDE3)
static void video_smoothing(BOOL enabled)
{
    if (!g.dev || g.lost || g.video_filter == enabled || !virtual_screen()) return;
    if (display_query(enabled ? ND2_FILTER_ON : ND2_FILTER_OFF) == ND2_LFB_REPLY)
        g.video_filter = enabled;
}
#endif

static BOOL has_glide_mips(BOOL rs, BOOL lod)
{
    return rs && lod && display_query(RS8_GLIDE_MIP_QUERY) == RS8_GLIDE_MIP_REPLY;
}

static BOOL has_glide_fog(BOOL mips, const D3DCAPS8 *caps)
{
    return mips && caps->MaxVertexShaderConst >= RS8_GLIDE_FOG_REG + 8 &&
           display_query(RS8_GLIDE_FOG_QUERY) == RS8_GLIDE_FOG_REPLY;
}

#ifdef RS_GLIDE3
static BOOL has_glide_range(BOOL rs, BOOL ps14)
{
    return rs && ps14 && display_query(ND2_LFB_RANGE_QUERY) == ND2_LFB_REPLY;
}
#endif

static BOOL triple_supported(void)
{
    return display_query(RS8_GLIDE_TRIPLE_QUERY) == RS8_GLIDE_TRIPLE_REPLY;
}

#ifdef RS_GLIDE3
// Activate native alpha or sampling on the owning D3D8 device and
// flush the marker. Windowed XRGB copies never opt into page flips.
// Reset creates a new DDI context and needs its own opt-in.
static BOOL enable_special_page(void)
{
    DWORD tag = g.rgba ? RS8_GLIDE_8888_TAG : g.argb1555 ? RS8_GLIDE_1555_TAG : RS8_GLIDE_SS2_TAG;
    if (g.pp.Windowed) tag = RS8_GLIDE_WINDOW_TAG;
    else if (g.samples >= 4)
        tag = rs8_glide_h5_tag(g.samples, g.rgba, g.argb1555);
    else if (g.samples == 2 && g.rgba) tag = RS8_GLIDE_SS2A8_TAG;
    else if (g.samples == 2 && g.argb1555) tag = RS8_GLIDE_SS2A1_TAG;
    if (!success(IDirect3DDevice8_SetRenderState(g.dev, D3DRS_ZBIAS, tag)) ||
        !success(IDirect3DDevice8_Clear(g.dev, 0, NULL, D3DCLEAR_TARGET, 0, 1.f, 0))) return FALSE;
    IDirect3DSurface8 *back = NULL;
    if (!success(IDirect3DDevice8_GetBackBuffer(g.dev, 0, D3DBACKBUFFER_TYPE_MONO, &back))) return FALSE;
    D3DLOCKED_RECT view;
    BOOL ok = success(IDirect3DSurface8_LockRect(back, &view, NULL, D3DLOCK_READONLY));
    if (ok) ok = success(IDirect3DSurface8_UnlockRect(back));
    IDirect3DSurface8_Release(back);
    if (g.pp.Windowed) return ok && display_query(RS8_GLIDE_WINDOW_ACTIVE) == RS8_GLIDE_WINDOW_REPLY;
    if (g.samples == 8) return ok && display_query(RS8_GLIDE_SS8_ACTIVE) == tag;
    if (g.samples == 4) return ok && display_query(RS8_GLIDE_SS4_ACTIVE) == tag;
    if (g.samples && g.rgba) return ok && display_query(RS8_GLIDE_SS2A8_ACTIVE) == RS8_GLIDE_SS2A8_REPLY;
    if (g.samples && g.argb1555) return ok && display_query(RS8_GLIDE_SS2A1_ACTIVE) == RS8_GLIDE_SS2A1_REPLY;
    if (g.samples) return ok && display_query(RS8_GLIDE_SS2_ACTIVE) == RS8_GLIDE_SS2_REPLY;
    if (g.argb1555) return ok && display_query(RS8_GLIDE_1555_ACTIVE) == ND2_LFB_1555;
    return ok && display_query(RS8_GLIDE_8888_ACTIVE) == RS8_GLIDE_8888_REPLY;
}

unsigned WINAPI grSstWinOpenExt(HWND window, unsigned mode, unsigned rate, unsigned order, unsigned origin,
                               unsigned format, int colors, int aux)
#else
unsigned WINAPI grSstWinOpen(HWND window, unsigned mode, unsigned rate, unsigned order, unsigned origin,
                             int colors, int aux)
#endif
{
    GLIDE_EVENT("open %lu %u %u %u %u %d %d", (DWORD)window, mode, rate, order, origin, colors, aux);
    (void)rate;
    unsigned w, h;
    if (g.state.selected || order > 3 || origin > 1 || colors < 1 || colors > 3 ||
        aux < 0 || aux > 1) return FALSE;
#ifdef RS_GLIDE3
    // GR_RESOLUTION_NONE asks for the client area. D3D8 copies its
    // back buffer in the current display format, without a page flip.
    BOOL windowed = mode == 0xff;
    if (windowed) {
        RECT r;
        if (!window) window = GetActiveWindow();
        if (colors != 2 || !window || !GetClientRect(window, &r) || !virtual_screen() ||
            r.right <= 0 || r.bottom <= 0 || r.right > LFB_COLS || r.bottom > LFB_ROWS ||
            (format != 5 && (r.right > 1024 || r.bottom > 768))) return FALSE;
        if (format == 5) {
            if (display_query(RS8_GLIDE_WINDOW_QUERY) != RS8_GLIDE_WINDOW_REPLY) return FALSE;
        } else {
            if (format != 3) return FALSE;
            HDC dc = GetDC(NULL);
            if (!dc) return FALSE;
            int bits = GetDeviceCaps(dc, BITSPIXEL);
            ReleaseDC(NULL, dc);
            if (bits != 16) return FALSE;
        }
        w = r.right;
        h = r.bottom;
    } else
#endif
    if (!resolution(mode, &w, &h)) return FALSE;
#ifdef RS_GLIDE3
    // RGB565, ARGB1555 and ARGB8888 are consecutive within each
    // H5 sample count. Check both capabilities before changing modes.
    if (format < 3 || format > 14) return FALSE;
    unsigned samples = format >= 12 ? 8 : format >= 9 ? 4 : format >= 6 ? 2 : 0;
    BOOL rgba = format % 3 == 2, five = format % 3 == 1;
    if (samples == 8 && display_query(RS8_GLIDE_SS8_QUERY) != RS8_GLIDE_SS8_REPLY) return FALSE;
    if (samples == 4 && display_query(RS8_GLIDE_SS4_QUERY) != RS8_GLIDE_SS4_REPLY) return FALSE;
    if (samples && five && display_query(RS8_GLIDE_SS2A1_QUERY) != RS8_GLIDE_SS2A1_REPLY) return FALSE;
    if (samples && rgba && display_query(RS8_GLIDE_SS2A8_QUERY) != RS8_GLIDE_SS2A8_REPLY) return FALSE;
    if (samples && !rgba && display_query(RS8_GLIDE_SS2_QUERY) != RS8_GLIDE_SS2_REPLY) return FALSE;
    if (five && display_query(ND2_1555_QUERY) != ND2_LFB_1555) return FALSE;
    BOOL wide = rgba && display_query(RS8_GLIDE_Z24_QUERY) == RS8_GLIDE_Z24_REPLY;
    if (rgba && ((aux && !wide) || display_query(RS8_GLIDE_8888_QUERY) != RS8_GLIDE_8888_REPLY)) return FALSE;
#endif
    if (!window) window = GetActiveWindow();
    if (!window || !IsWindow(window)) return FALSE;
#ifdef RS_GLIDE3
    BOOL unified = !g.dev && g.state.unified;
#endif
    close_device();
    g.api = Direct3DCreate8(D3D_SDK_VERSION);
    BOOL pages = display_query(RS8_GLIDE_PAGE_QUERY) == RS8_GLIDE_PAGE_REPLY;
    // A previous driver can only exchange a pair. Preserve the old
    // two-page fallback on systems that cannot rotate three pages.
    BOOL triple = colors == 3 && pages && triple_supported();
    BOOL lockable = aux && g.api && virtual_screen() &&
        SUCCEEDED(IDirect3D8_CheckDeviceFormat(g.api, 0, D3DDEVTYPE_HAL, D3DFMT_R5G6B5,
                  D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D16_LOCKABLE)) &&
        SUCCEEDED(IDirect3D8_CheckDepthStencilMatch(g.api, 0, D3DDEVTYPE_HAL, D3DFMT_R5G6B5,
                  D3DFMT_R5G6B5, D3DFMT_D16_LOCKABLE));
    g.pp = (D3DPRESENT_PARAMETERS){
        .BackBufferWidth = w, .BackBufferHeight = h, .BackBufferFormat = D3DFMT_R5G6B5,
        .BackBufferCount = triple ? 2 : 1,
        .SwapEffect = pages ? D3DSWAPEFFECT_FLIP : D3DSWAPEFFECT_DISCARD,
        .hDeviceWindow = window,
        .EnableAutoDepthStencil = !!aux,
        .AutoDepthStencilFormat = lockable ? D3DFMT_D16_LOCKABLE : D3DFMT_D16,
        .Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER
    };
#ifdef RS_GLIDE3
    if (!windowed && (rgba || five || samples) &&
        (!pages || (colors == 3 && !triple) || (!rgba && aux && !lockable))) {
        close_device();
        return FALSE;
    }
    if (windowed) {
        g.pp.Windowed = TRUE;
        g.pp.SwapEffect = D3DSWAPEFFECT_COPY;
        pages = FALSE;
    }
    if (rgba) {
        g.pp.BackBufferFormat = D3DFMT_X8R8G8B8;
        if (aux) g.pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    }
#endif
    if (!g.api || !success(IDirect3D8_CreateDevice(g.api, 0, D3DDEVTYPE_HAL, window,
             D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &g.pp, &g.dev))) {
        close_device();
        return FALSE;
    }
    g.device_thread = GetCurrentThreadId();
    D3DCAPS8 caps;
    BOOL got_caps = SUCCEEDED(IDirect3DDevice8_GetDeviceCaps(g.dev, &caps));
    g.ps14 = got_caps && caps.PixelShaderVersion >= D3DPS_VERSION(1, 4);
    BOOL rs = virtual_screen();
    g.glide_depth = aux && rs;
#ifdef RS_GLIDE3
    g.rgba = rgba;
    g.argb1555 = five;
    g.samples = samples;
    // Single-sample 1555 keeps its A1 bit in the same 16-bit word
    // on the display and in TMU memory. D16 has a separate surface.
    g.tb.supported = !samples && rs && has_texture_buffers3() &&
        (!windowed || (rgba ? display_query(RS8_GLIDE_WINDOW_BUFFER_QUERY) == RS8_GLIDE_WINDOW_BUFFER_REPLY
                            : !aux || lockable));
    g.wide_pixel = wide;
    g.prefog = wide && display_query(RS8_GLIDE_PREFOG_QUERY) == RS8_GLIDE_PREFOG_REPLY;
    if ((rgba || five || samples) && (!rs || !got_caps || !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_COLORWRITEENABLE) ||
                           !enable_special_page())) {
        close_device();
        return FALSE;
    }
    g.glide_range = has_glide_range(rs, g.ps14);
    g.tex_chroma = supports_argb(g.api);
#endif
    g.lod_supported = got_caps && (caps.RasterCaps & D3DPRASTERCAPS_MIPMAPLODBIAS);
    g.glide_mips = has_glide_mips(rs, g.lod_supported);
    g.glide_tmu = g.glide_mips && g.ps14 && display_query(RS8_GLIDE_TMU_QUERY) == RS8_GLIDE_TMU_REPLY;
#ifdef RS_GLIDE3
    g.big_textures = g.glide_tmu && got_caps && supports_big_textures(&caps);
    g.glide_combine = g.glide_tmu && display_query(RS8_GLIDE_COMBINE_QUERY) == RS8_GLIDE_COMBINE_REPLY;
#endif
    g.glide_fog = has_glide_fog(g.glide_mips, &caps);
    g.glide_dither = g.glide_mips && display_query(RS8_GLIDE_DITHER_QUERY) == RS8_GLIDE_DITHER_REPLY;
    g.glide_alpha = aux && colors != 3 && g.glide_dither &&
                    display_query(RS8_GLIDE_ALPHA_QUERY) == RS8_GLIDE_ALPHA_REPLY;
    g.color_mask = got_caps && (caps.PrimitiveMiscCaps & D3DPMISCCAPS_COLORWRITEENABLE);
#ifdef RS_GLIDE3
    // Only scanout controls below this point need an exclusive mode.
    if (windowed) rs = FALSE;
#endif
    g.timing = rs && rs8_glide_beam_valid(display_query(RS8_GLIDE_BEAM_QUERY));
    g.pixel_stats = g.timing && display_query(RS8_GLIDE_STATS_ON) == RS8_GLIDE_STATS_REPLY;
    g.pages = pages && g.timing && display_query(RS8_GLIDE_PAGE_QUERY) == RS8_GLIDE_PAGE_REPLY;
    g.gamma_supported = rs && got_caps && (caps.Caps2 & D3DCAPS2_FULLSCREENGAMMA);
    if (g.gamma_supported) {
        IDirect3DDevice8_GetGammaRamp(g.dev, &g.original_gamma);
        for (unsigned c = 0; c < 3; ++c) for (unsigned i = 0; i < GAMMA_ENTRIES; ++i)
            g.gamma_points[c][i] = (uint8_t)(i*8);
    }
#ifdef RS_GLIDE3
    open_stipple();
    g.swap_history = g.timing && display_query(RS8_GLIDE_HISTORY_ON) == RS8_GLIDE_HISTORY_REPLY;
    g.mirror = got_caps && (caps.TextureAddressCaps & D3DPTADDRESSCAPS_MIRROR);
#endif
    g.state = (State){.width = w, .height = h, .right = w, .bottom = h, .order = order, .origin = origin,
        .compare = 1, .test = 7, .src = 4, .mask = 1, .dither = 2, .constant = 0xffffffffu, .lfb_alpha = 255,
        .rgb = {1, 0, 0, 0, 0}, .alpha = {1, 0, 0, 0, 0}, .op = {{1, 0, 1, 0, 0, 0}}};
    g.dirty = TRUE;
    GLIDE_EVENT("opened %u x %u, per-pixel depth %d", w, h, g.glide_depth);
#ifdef RS_GLIDE3
    g.state.tbuffer = 15;
    g.narrow_eq = !windowed && !rgba && g.glide_dither && g.color_mask &&
                  display_query(RS8_GLIDE_EQ_QUERY) == RS8_GLIDE_EQ_REPLY;
    if (rgba || five) {
        if ((!windowed && !g.pages) || (five && (!g.glide_dither || !linear_supported()))) { close_device(); return FALSE; }
        g.glide_alpha = FALSE;
    }
    if (rgba) {
        g.state.pixel = (Pixel3){.src=4, .func=7, .read=255};
        g.state.mask = 15;
        g.state.dither = 0;
    }
    static unsigned serial;
    g.state.transform = (Transform3){.width = w, .height = h, .far_z = 1};
    g.state.hints = 2 | 8 | 16;
    g.state.unified = unified && g.ps14;
    if (!++serial) ++serial;
    return g.context = serial;
#else
    return TRUE;
#endif
}

#ifdef RS_GLIDE3
unsigned WINAPI grSstWinOpen(HWND window, unsigned mode, unsigned rate, unsigned order, unsigned origin,
                             int colors, int aux)
{
    return grSstWinOpenExt(window, mode, rate, order, origin, 3, colors, aux);
}

BOOL WINAPI grSstWinClose(unsigned context)
{
    if (!context || context != g.context) return FALSE;
    close_device();
    return TRUE;
}

BOOL WINAPI grSelectContext(unsigned context) { return context && context == g.context; }
#else
void WINAPI grSstWinClose(void) { close_device(); }
#endif
unsigned WINAPI grSstScreenWidth(void) { return g.state.width; }
unsigned WINAPI grSstScreenHeight(void) { return g.state.height; }

// A zero width keeps the current swap chain unless Direct3D reports loss.
static BOOL prepare_device(unsigned width, unsigned height)
{
    if (!g.dev || g.locked || g.resetting) return FALSE;
#ifdef RS_GLIDE3
    if (g.aux_detached && !g.lost) return FALSE;
#endif
    // A minimized game can stop calling Present. Check before a
    // scene, clear or LFB transfer, even if no swap reported loss.
    // Only the creating thread may test and reset a D3D8 device.
    if (!width && !g.lost && g.scene) return TRUE;
    if (GetCurrentThreadId() != g.device_thread) return !width && !g.lost;
    HRESULT hr = IDirect3DDevice8_TestCooperativeLevel(g.dev);
    if (!width && !g.lost && SUCCEEDED(hr)) return TRUE;
    invalidate_linear();
    if (hr == D3DERR_DEVICENOTRESET || (width && SUCCEEDED(hr))) {
        g.scene = FALSE;
        g.used = 0;
#ifdef RS_GLIDE3
        release_buffers3();
#endif
#ifdef RS_GLIDE21
        release_linear21();
#endif
        free_programs();
        // Reset can send window messages synchronously. Block a
        // nested draw or swap until it returns, and keep the original
        // presentation parameters if the runtime suggests a retry.
        D3DPRESENT_PARAMETERS pp = g.pp;
        if (width) {
            pp.BackBufferWidth = width;
            pp.BackBufferHeight = height;
        }
        g.lost = g.resetting = TRUE;
        hr = IDirect3DDevice8_Reset(g.dev, &pp);
        g.resetting = FALSE;
        if (SUCCEEDED(hr)) {
#ifdef RS_GLIDE3
            // Reset may rewrite pp. Commit the requested dimensions only
            // once the driver has created a new windowed back buffer.
            if (width) {
                g.pp.BackBufferWidth = g.state.width = g.state.right = width;
                g.pp.BackBufferHeight = g.state.height = g.state.bottom = height;
                g.state.left = g.state.top = 0;
                g.state.transform.x = g.state.transform.y = 0;
                g.state.transform.width = width;
                g.state.transform.height = height;
            }
            g.aux_detached = FALSE;
            if ((g.rgba || g.argb1555 || g.samples) && !enable_special_page()) { g.lost = TRUE; return FALSE; }
#endif
            g.page = g.swap_phase = 0;
            g.timing = virtual_screen() && rs8_glide_beam_valid(display_query(RS8_GLIDE_BEAM_QUERY));
#ifdef RS_GLIDE3
            if (g.pp.Windowed) g.timing = FALSE;
#endif
            g.rotation = g.raw_writes = 0;
            g.stats_incomplete = FALSE;
            g.pixel_stats = g.timing && display_query(RS8_GLIDE_STATS_ON) == RS8_GLIDE_STATS_REPLY;
#ifdef RS_GLIDE3
            open_stipple();
            g.swap_history = g.timing && display_query(RS8_GLIDE_HISTORY_ON) == RS8_GLIDE_HISTORY_REPLY;
#endif
            g.pages = g.pp.SwapEffect == D3DSWAPEFFECT_FLIP && g.timing &&
                      display_query(RS8_GLIDE_PAGE_QUERY) == RS8_GLIDE_PAGE_REPLY;
            if (!g.pages) g.state.front = FALSE;
#if defined(RS_GLIDE21) || defined(RS_GLIDE3)
            if (g.video_filter && virtual_screen()) display_query(ND2_FILTER_ON);
#endif
        }
        if (SUCCEEDED(hr) && g.gamma_changed)
            IDirect3DDevice8_SetGammaRamp(g.dev, 0, &g.current_gamma);
    }
    if (!success(hr)) return FALSE;
#ifdef RS_GLIDE3
    if (g.aux_detached) return FALSE;
#endif
    g.lost = FALSE;
    g.dirty = TRUE;
    g.combine.inputs = 0;
    return TRUE;
}

static BOOL available(void)
{
    return prepare_device(0, 0);
}

#ifdef RS_GLIDE3
// Private to the paired OpenGL library. Resize only a windowed device
// from the thread that opened it, after draining its pending primitives.
// Full-screen games and texture render targets keep their own dimensions.
static BOOL WINAPI resize_window3(HWND window, DWORD width, DWORD height)
{
    RECT area;
    if (!g.dev || !g.pp.Windowed || g.pp.hDeviceWindow != window ||
        g.device_thread != GetCurrentThreadId() || g.locked || g.resetting ||
        g.tb.color_on || g.tb.depth_on || g.tb.paused || g.tb.saved ||
        !width || width > LFB_COLS || !height || height > LFB_ROWS ||
        (!g.rgba && (width > 1024 || height > 768)) ||
        !GetClientRect(window, &area) || area.right != (LONG)width || area.bottom != (LONG)height)
        return FALSE;
    if (width == g.state.width && height == g.state.height) return available();
    return end_scene() && prepare_device(width, height);
}
#endif

BOOL WINAPI grSstControl(unsigned code)
{
    GLIDE_EVENT("control %u", code);
    // In full screen MOVE and RESIZE are notifications, including
    // while Windows is minimizing the window. Losing the display
    // cannot make either fail. Defer device recovery to rendering.
    if (code == 3 || code == 4) return TRUE;
    return available();
}

#include "scanout.inc"

#ifdef RS_GLIDE3
static BOOL select_tbuffer(void)
{
    return g.samples < 4 || success(IDirect3DDevice8_SetRenderState(
        g.dev, D3DRS_MULTISAMPLEMASK, g.state.tbuffer));
}

static void clear_rgba(DWORD color, BYTE alpha, unsigned depth, unsigned stencil, BOOL extended)
{
    State *s = &g.state;
    DWORD flags = s->mask ? D3DCLEAR_TARGET : 0;
    if (g.pp.EnableAutoDepthStencil) {
        if (s->depth && s->write_z) flags |= D3DCLEAR_ZBUFFER;
        if (extended && s->pixel.stencil && s->pixel.write) flags |= D3DCLEAR_STENCIL;
    }
    if (!flags || s->left >= s->right || s->top >= s->bottom) return;
    D3DRECT r = {s->left, s->top, s->right, s->bottom};
    DWORD value = (pack_color(s->order, color) & 0xffffff) | ((DWORD)alpha << 24);
    if (!success(IDirect3DDevice8_SetRenderState(g.dev, D3DRS_COLORWRITEENABLE, s->mask))) return;
    if ((flags & D3DCLEAR_STENCIL) &&
        !success(IDirect3DDevice8_SetRenderState(g.dev, D3DRS_STENCILWRITEMASK, s->pixel.write))) return;
    success(IDirect3DDevice8_Clear(g.dev, 1, &r, flags, value, (depth & 0xffffff) / 16777215.f, stencil & 255));
}
#endif

void WINAPI grBufferClear(DWORD color, BYTE alpha, unsigned depth)
{
    GLIDE_EVENT("clear %08lx %d %u", color, alpha, depth);
    if (!end_scene() || !available() || !select_page(g.state.front)) return;
    State *s = &g.state;
#ifdef RS_GLIDE3
    if (!select_tbuffer()) return;
    if (g.rgba) {
        clear_rgba(color, alpha, depth, 0, FALSE);
        return;
    }
#endif
    DWORD flags = s->mask ? D3DCLEAR_TARGET : 0;
    if (use_aux_alpha(s)) {
        if (s->aux_alpha & 4) flags |= D3DCLEAR_ZBUFFER;
        depth = alpha;
    } else if (s->write_z && g.pp.EnableAutoDepthStencil) flags |= D3DCLEAR_ZBUFFER;
    if (!flags || s->left >= s->right || s->top >= s->bottom) return;
    D3DRECT r = {s->left, s->top, s->right, s->bottom};
    DWORD value = pack_color(s->order, color);
#ifdef RS_GLIDE3
    if (g.argb1555) {
        // Clear uses the ordinary 565 D3D surface. Align the 16
        // physical bits before its final truncation, without dither.
        unsigned c = v2_pack_1555(value, alpha, 0, 0, 0);
        value = ((c & 0xf800) << 8) | ((c & 0x7e0) << 5) | ((c & 31) << 3);
    }
#endif
    success(IDirect3DDevice8_Clear(g.dev, 1, &r, flags, value,
                                  (depth & 65535) * (1.f / 65535.f), 0));
}

#ifdef RS_GLIDE3
void WINAPI grBufferClearExt(DWORD color, BYTE alpha, unsigned depth, BYTE stencil)
{
    if (!g.wide_pixel) { grBufferClear(color, alpha, depth); return; }
    if (end_scene() && available() && select_page(g.state.front) && select_tbuffer())
        clear_rgba(color, alpha, depth, stencil, TRUE);
}
#endif

#include "state.inc"
#ifdef RS_GLIDE3
#include "buffer3.inc"
#else
#include "texmem.inc"
#include "multipass.inc"
#endif
#include "snapshot.inc"
#include "file3df.inc"
#ifdef RS_GLIDE21
#include "api21.inc"
#endif
#if !defined(RS_GLIDE21)
// Win32 H3 and H5 delegate this optional screen to a splash plug-in.
// With none installed, leave the current frame and all state intact.
void WINAPI grSplash(float x, float y, float width, float height, DWORD frame)
{
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    (void)frame;
}
#endif

#ifdef RS_GLIDE3
#include "api3.inc"
#else
#include "legacy.inc"
#endif
