/* Test the system Direct3D 9 runtime. Only /hlsl needs D3DX.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <d3dx9.h>

int _fltused;
typedef IDirect3D9 *(WINAPI *Create9)(UINT);
typedef struct { float x, y, z, rhw; DWORD color; float u, v; } Screen;
typedef struct { float x, y, z; DWORD color; float u, v; } Model;
static HWND window;
static IDirect3DDevice9 *dev;
static IDirect3DTexture9 *texture;
static IDirect3DVertexShader9 *vs;
static IDirect3DPixelShader9 *ps;
static IDirect3DSurface9 *back;
static D3DCAPS9 caps;
static BOOL software, extended, surfaces, yuv_test, ps13, ps14, vs20, npot, ps20, fptex, fprt, fpmrt, norm_vs, channel_vs, bump_vs, bump_cube, bump_volume;
static BOOL wrap_test, wrap_fallback, wrap_sm3;
static BOOL output_ops, multipass, bias, stencil, stencil4, stencil1, no_s1, rtt, separate_alpha, two_sided, address_modes;
static BOOL channel_textures, linear_textures, rgb_pair, video_texture, p8_test, unorm, snorm, cxv8u8, srgb, sampler_lod, aniso, planes, formats, event_queries, occlusion, mrt, volumes;
static BOOL packed_mips, auto_channels, no_auto_channels, auto_unorm, no_auto_unorm, auto_float, no_auto_float;
static BOOL auto_signed, no_auto_signed;
static BOOL autogen, volume_formats, volnpot, cubenpot, cubeaniso, volaniso, volfallback, psmip, sprites, bumpmip, blocks, vs2x, ps2b, ps2a, psflow, psdynamic, shared, instances, wide_maps, projection, vs30, ps30, hlsl;
static const char *operation;
static HRESULT hr;
static unsigned width, height, bits, frames, samples, expected, actual, bad_x, bad_y;
enum { FLAT, SCREEN, INDEXED, PROGRAM, PASSES };
enum { SIDE = 128, MODES = 6, DYNAMIC = PASSES, SURFACE, SHADER13, SHADER14, SIX, VERTEX20, FOG20,
       ODD, ODD_MIP, ODD_LOD, EVEN_MIP, PIXEL20, LOOKUP20, PAIR20, COLOR_MASK, BLENDING, OVERLAY, EQUAL_Z,
       BIASED, CONSTANT_BLEND, ADDRESSING, CHANNELS, SRGB, SAMPLER_LOD, ANISOTROPIC,
       CLIP_WORLD, CLIP_SHADER, CLIP_OFF, FORMAT11, FORMAT20,
       STENCIL_OPS, STENCIL_DEPTH, STENCIL_SWITCH, STENCIL_SIDES,
       RT_TEXTURE, RT_ALPHA,
       VOL_DYNAMIC, VOL_MANAGED, VOL_DIRTY, VOL_MIP, VOL_SYSTEM, VOL_LINEAR,
       AUTO_DYNAMIC, AUTO_WRITE, AUTO_MANAGED, AUTO_POINT, AUTO_FILL,
       CUBE_DYNAMIC, CUBE_WRITE, CUBE_MANAGED, CUBE_POINT, CUBE_FILL, CUBE_MIP,
       VFMT_FIRST, VFMT_LAST = VFMT_FIRST + 8, BLOCK_FIRST, BLOCK_LAST = BLOCK_FIRST + 5,
       VS_BRANCH, VS_MASK, VS_LOOP, PS_LONG, PS_READS, PS_KILL,
       PS_MASK, PS_DERIVE, PS_EXPLICIT, PS_CHAIN, PS_REPEAT, PS_ZERO, PS_LOCAL, PS_CALL,
       PS_BRANCH, PS_BREAKP, PS_CALLNZ, PS_MERGE, SHARED_TYPE, SHARED_PART, SHARED_ORDER, SHARED_STREAM,
       INSTANCE_ONCE, INSTANCE_DIV, INSTANCE_THREE, INSTANCE_FOUR,
       WIDE_U, WIDE_V, WIDE_ODD, WIDE_DYNAMIC,
       PROJ_Z, PROJ_W, PROJ_MIP, PROJ_PS, VS30_MOVE, VS30_BASE, VS30_LOD, VS30_LAST,
       PS30_HIGH, PS30_DEF, PS30_POS, PS30_FACE, PS30_REVERSE, PS30_EXPLICIT, PS30_PAIR, PS30_INDEX,
       PS30_GOURAUD, PS30_SPECULAR, PS30_CLIP, PS30_NOCLIP, PS30_POINT, PS30_CENTER, PS30_BARE, PS30_SPRITE, PS30_PLAIN,
       HLSL_LIGHT, HLSL_TEXTURE, HLSL_POS, HLSL_REVERSE, HLSL_LOOP,
       FP_SIGNED, FP_POINT, FP_LINEAR, FP_DYNAMIC, FP_VERTEX, FP_VERTEX_LINEAR, FP_CUBE, FP_VOLUME, FP_WIDE, FP_MIP,
       SPRITE_FIXED, SPRITE_SIZE, MIP_PLANE, MIP_CUBE, MIP_RGB, BUMP_FIRST, BUMP_MIDDLE, BUMP_FOUR, BUMP_SIX,
       WRAP_SCREEN, WRAP_MODEL, WRAP_DUAL, WRAP_HIGH, FIXED_SHORT, FIXED_FULL, FIXED_MODEL, FIXED_TEMP };
#define TRY(name, expression) do { operation = name; hr = (expression); if (FAILED(hr)) return FALSE; } while (0)

static BOOL fail(const char *name)
{
    operation = name;
    hr = E_FAIL;
    return FALSE;
}

// The texture and shaders are created just once. Reset must evict the
// managed texture from video memory without losing its four texels.
static BOOL upload(void)
{
    D3DLOCKED_RECT r;
    TRY("CreateTexture", IDirect3DDevice9_CreateTexture(dev, 2, 2, 1, 0, D3DFMT_A8R8G8B8,
                                                       D3DPOOL_MANAGED, &texture, NULL));
    TRY("Lock texture", IDirect3DTexture9_LockRect(texture, 0, &r, NULL, 0));
    BOOL ok = r.pBits && r.Pitch >= 8 && !(r.Pitch & 3) && r.Pitch <= 0x3fffffff;
    if (ok) {
        DWORD *row = r.pBits;
        row[0] = 0xffff0000;
        row[1] = 0xff00ff00;
        row += r.Pitch / 4;
        row[0] = 0xff0000ff;
        row[1] = 0xffffffff;
    }
    TRY("Unlock texture", IDirect3DTexture9_UnlockRect(texture, 0));
    return ok || fail("Texture pitch");
}

// Render 32 x 32 sprites and then a second, hidden layer. A 4.5 pixel
// square centred on a half pixel covers four sample centres per axis.
// With point filtering the 2x2 texture gives four 2x2 coloured tiles.
static BOOL draw_sprites(BOOL vertex_size)
{
    enum { N = (SIDE/4)*(SIDE/4) };
    typedef struct { float x, y, z, rw; DWORD color; } Fixed;
    typedef struct { float x, y, z, rw, size; DWORD color; } Sized;
    static union { Fixed fixed[2*N]; Sized sized[2*N]; } v;
    for (unsigned i = 0; i < 2*N; ++i) {
        unsigned col = i % (SIDE/4), row = (i % N) / (SIDE/4);
        float x = (width-SIDE)*.5f + 4*col + 1.5f, y = (height-SIDE)*.5f + 4*row + 1.5f;
        float z = i < N ? .25f : .75f;
        DWORD color = i < N ? 0xffffffff : 0xff000000;
        if (vertex_size)
            v.sized[i] = (Sized){x,y,z,.25f,(col^row)&1 ? 3.5f : 4.5f,color};
        else v.fixed[i] = (Fixed){x,y,z,.5f,color};
    }
    TRY("Sprite texture", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)texture));
    TRY("Sprite FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE |
                                            (vertex_size ? D3DFVF_PSIZE : 0)));
    TRY("Sprite size", IDirect3DDevice9_SetRenderState(dev, D3DRS_POINTSIZE,
                                                     vertex_size ? 0x3f800000 : 0x40900000));
    TRY("Sprite mapping", IDirect3DDevice9_SetRenderState(dev, D3DRS_POINTSPRITEENABLE, TRUE));
    TRY("Draw sprites", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_POINTLIST, 2*N, &v,
                                                       vertex_size ? sizeof(Sized) : sizeof(Fixed)));
    TRY("Clear sprite mapping", IDirect3DDevice9_SetRenderState(dev, D3DRS_POINTSPRITEENABLE, FALSE));
    TRY("Clear sprite size", IDirect3DDevice9_SetRenderState(dev, D3DRS_POINTSIZE, 0x3f800000));
    TRY("Clear sprite texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}

static BOOL unused_c7;

static BOOL set_unused_c7(void)
{
    if (!unused_c7) return TRUE;
    // The legacy programs never read c7. Send NaN, both infinities
    // and one finite component without evaluating them on the guest.
    static const DWORD bits[] = {0x7fc00000, 0x7f800000, 0xff800000, 0x3f000000};
    float value[4];
    __builtin_memcpy(value, bits, sizeof value);
    TRY("Unused c7", IDirect3DDevice9_SetPixelShaderConstantF(dev, 7, value, 1));
    return TRUE;
}

static BOOL shaders(void)
{
    static const DWORD vertex[] = {
        D3DVS_VERSION(1, 1),
        D3DSIO_DCL, 0x80000000 | D3DDECLUSAGE_POSITION, 0x900f0000,
        D3DSIO_DCL, 0x80000000 | D3DDECLUSAGE_COLOR,    0x900f0001,
        D3DSIO_DCL, 0x80000000 | D3DDECLUSAGE_TEXCOORD, 0x900f0002,
        D3DSIO_MOV, 0xc00f0000, 0x90e40000,             // mov oPos, v0
        D3DSIO_MOV, 0xd00f0000, 0x90e40001,             // mov oD0, v1
        D3DSIO_ADD, 0xe0030000, 0xa0e40000, 0x91e40002, // add oT0.xy, c0, -v2
        D3DVS_END()
    };
    static const DWORD pixel[] = {
        D3DPS_VERSION(1, 1),
        D3DSIO_TEX, 0xb00f0000,                          // tex t0
        D3DSIO_MUL, 0x800f0000, 0xb0e40000, 0x90e40000, // mul r0, t0, v0
        D3DSIO_ADD, 0x800f0000, 0x80e40000, 0xa0e40000, // add r0, r0, c0
        D3DPS_END()
    };
    // Distinct final images let the Mac detect a missing /sw argument.
    static const float yellow[] = {1, 1, 0, 1}, blue[] = {0, 0, 1, 0}, red[] = {1, 0, 0, 0};
    if (!vs) TRY("CreateVertexShader", IDirect3DDevice9_CreateVertexShader(dev, vertex, &vs));
    if (!ps) TRY("CreatePixelShader", IDirect3DDevice9_CreatePixelShader(dev, pixel, &ps));
    TRY("SetVertexShader", IDirect3DDevice9_SetVertexShader(dev, vs));
    TRY("SetPixelShader", IDirect3DDevice9_SetPixelShader(dev, ps));
    TRY("Vertex c0", IDirect3DDevice9_SetVertexShaderConstantF(dev, 0, yellow, 1));
    TRY("Pixel c0", IDirect3DDevice9_SetPixelShaderConstantF(dev, 0, software ? red : blue, 1));
    if (!set_unused_c7()) return FALSE;
    return TRUE;
}

// In a flat strip the first two colours lead the triangles. In a
// fan the two outer vertices do. Interpolate only the fog factor.
// The quarter-pixel shift keeps both diagonals off pixel centres.
static BOOL draw_flat(void)
{
    typedef struct { float x, y, z, rw; DWORD color, specular; } Corner;
    static const DWORD colors[] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffff00};
    Corner v[4];
    for (unsigned fan = 0; fan < 2; ++fan) {
        for (unsigned i = 0; i < 4; ++i) {
            unsigned row = i >> 1, column = (i & 1) ^ (row & fan);
            float x = (width - SIDE) / 2.f + (fan + column) * (SIDE/2) - .25f;
            float y = (height - SIDE) / 2.f + row * SIDE;
            v[i] = (Corner){x, y, .5f, 1, colors[i], row << 31};
        }
        D3DPRIMITIVETYPE type = fan ? D3DPT_TRIANGLEFAN : D3DPT_TRIANGLESTRIP;
        TRY("Flat draw", IDirect3DDevice9_DrawPrimitiveUP(dev, type, 2, v, sizeof(Corner)));
    }
    return TRUE;
}

static BOOL index32_test, index32_up;
static BOOL draw_index32(const Model model[4], BOOL rebased);

static BOOL draw(unsigned pass, BOOL far_plane)
{
    static const WORD index[] = {0, 1, 2, 2, 1, 3};
    Screen screen[4];
    Model model[4];
    float z = far_plane ? .75f : .25f;
    DWORD color = far_plane ? 0xff000000 : pass == INDEXED ? 0xff00ffff : 0xffffffff;
    for (unsigned i = 0; i < 4; ++i) {
        float u = (float)(i & 1), v = (float)(i >> 1);
        float x = (width - SIDE) / 2.f + u * SIDE - .5f;
        float y = (height - SIDE) / 2.f + v * SIDE - .5f;
        if (pass == SCREEN) screen[i] = (Screen){x, y, z, 1, color, u, v};
        else model[i] = (Model){2*x / width - 1, 1 - 2*y / height, z, color, u, v};
    }
    if (pass == SCREEN) {
        TRY("DrawPrimitiveUP", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, screen, sizeof(Screen)));
    } else if (index32_test) {
        return draw_index32(model, pass == PROGRAM);
    } else {
        TRY("DrawIndexedPrimitiveUP", IDirect3DDevice9_DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST,
            0, 4, 2, index, D3DFMT_INDEX16, model, sizeof(Model)));
    }
    return TRUE;
}

#include "dynamic.inc"
#include "index32.inc"
#include "surface.inc"
#include "yuv.inc"
#include "render.inc"
#include "ps13.inc"
#include "ps14.inc"
#include "vs20.inc"
#include "vs2x.inc"
#include "npot.inc"
#include "ps20.inc"
#include "ps2b.inc"
#include "ps2a.inc"
#include "psflow.inc"
#include "psdynamic.inc"
#include "shared.inc"
#include "instances.inc"
#include "wide.inc"
#include "output.inc"
#include "multipass.inc"
#include "stencil.inc"
#include "address.inc"
#include "wrap.inc"
#include "fixed8.inc"
#include "channels.inc"
#include "p8.inc"
#include "linear_texels.inc"
#include "rgb_pair.inc"
#include "video_texture.inc"

#include "srgb.inc"
#include "lod.inc"
#include "projection.inc"
#include "vs30.inc"
#include "unormrt.inc"
#include "fprt.inc"
#include "mrtgamma.inc"
#include "fptex.inc"
#include "ps30.inc"
#include "hlsl.inc"
#include "clip.inc"
#include "formats.inc"
#include "event.inc"
#include "timestamp.inc"
#include "occlusion.inc"
#include "mrt.inc"
#include "volume.inc"
#include "volume-formats.inc"
#include "blocks.inc"
#include "autogen.inc"
#include "aniso.inc"

static BOOL check(unsigned pass)
{
    static const unsigned colors[4][4] = {
        {0xff0000, 0x00ff00, 0x0000ff, 0xffffff},
        {0x000000, 0x00ff00, 0x0000ff, 0x00ffff},
        {0xffffff, 0x0000ff, 0x00ffff, 0xff00ff},
        {0xffffff, 0xff00ff, 0xffff00, 0xff0000}
    };
    unsigned pattern = pass == PROGRAM && software ? 3 : pass == FLAT ? 0 : pass - SCREEN;
    D3DLOCKED_RECT r;
    TRY("GetBackBuffer", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    TRY("Lock back buffer", IDirect3DSurface9_LockRect(back, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(width * bits / 8) && !(r.Pitch & (bits / 8 - 1)) &&
              (unsigned)r.Pitch <= 0x7fffffff / height;
    const char *error = "Back buffer pitch";
    for (unsigned y = 0; ok && y < SIDE; ++y) {
        BYTE *row = (BYTE *)r.pBits + ((height - SIDE) / 2 + y) * r.Pitch;
        for (unsigned x = 0; x < SIDE; ++x) {
            unsigned i = (width - SIDE) / 2 + x;
            unsigned rgb;
            if (pass >= FIXED_SHORT) rgb = fixed_color(pass,x);
            else if (pass >= WRAP_SCREEN) rgb = wrap_color(x,y);
            else if (pass == SPRITE_FIXED || pass == SPRITE_SIZE) rgb = colors[0][(y & 2) + ((x >> 1) & 1)];
            else if (pass == BUMP_MIDDLE || pass == BUMP_SIX) rgb = x < SIDE/2 ? 0x00ff00 : 0xff0000;
            else if (pass >= MIP_PLANE) rgb = x < SIDE/2 ? 0xff0000 : 0x00ff00;
            else if (pass >= FP_SIGNED) rgb = norm_vs ? norm_vertex_color(pass, x, y) : cxv8u8 ? cx_color(pass, x) :
                                        snorm ? snorm_color(pass, x, y) :
                                        unorm ? unorm_color(pass, x, y) : fp_color(pass, x, y);
            else if (pass >= HLSL_LIGHT) rgb = hlsl_color(pass, x, y);
            else if (pass >= PS30_HIGH) rgb = ps30_color(pass, x, y);
            else if (pass >= VS30_MOVE) rgb = vs30_color(pass);
            else if (pass >= PROJ_Z) rgb = projected_color(pass, x);
            else if (pass >= WIDE_U) rgb = wide_color(pass, x);
            else if (pass >= INSTANCE_ONCE) rgb = instance_color(pass, x);
            else if (pass >= SHARED_TYPE) rgb = shared_color(pass);
            else if (pass >= PS_BRANCH) rgb = varying_color(pass, x, y);
            else if (pass >= PS_REPEAT) rgb = flow_color(pass, x, y);
            else if (pass >= PS_MASK) rgb = ps2a_color(pass, x, y);
            else if (pass >= PS_LONG) rgb = ps2b_color(pass, x, y);
            else if (pass >= VS_BRANCH) rgb = vs2x_color(pass, x, y);
            else if (pass >= BLOCK_FIRST) rgb = block_color(pass, x, y);
            else if (pass >= VFMT_FIRST) rgb = volume_format_color(pass, x, y);
            else if (pass >= AUTO_DYNAMIC) rgb = auto_color(pass, x, y);
            else if (pass >= VOL_DYNAMIC) rgb = volume_color(pass, x, y);
            else if (pass == STENCIL_OPS) rgb = 0x00ff00;
            else if (pass == STENCIL_DEPTH) rgb = 0xffff00;
            else if (pass == STENCIL_SWITCH) rgb = 0x00ffff;
            else if (pass == STENCIL_SIDES) rgb = side_colors[x/32] & 0xffffff;
            else if (pass == ADDRESSING) rgb = bands9[x/16].rgb;
            else if (pass == CHANNELS) rgb = linear_textures ? linear_texel(x, y) : rgb_pair ? rgb_expected(x, y) : video_texture ? video_texel(x, y) : p8_test ? p8_color(x, y) : channel_color(x, y);
            else if (pass == SRGB) rgb = srgb_color(x);
            else if (pass == SAMPLER_LOD) rgb = lod_color(x);
            else if (pass == ANISOTROPIC) rgb = cubeaniso ? cube_aniso_color(x,y) : aniso_color(x);
            else if (pass >= CLIP_WORLD && pass <= CLIP_OFF) rgb = clip_color(pass, x, y);
            else if (pass == FORMAT11 || pass == FORMAT20) rgb = format_color(x, y);
            else if (pass == BIASED) rgb = x < 32 ? 0xff0000 : x >= 64 && x < 96 ? 0xff : 0;
            else if (pass == CONSTANT_BLEND) rgb = x < 64 ? 0xff3f7f : 0x40c080;
            else if (pass == OVERLAY || pass == EQUAL_Z) rgb = pass == EQUAL_Z ? 0xffff00 : 0x00ff00;
            else if (pass == COLOR_MASK || pass == BLENDING) rgb = output_color(pass, x);
            else if (pass == PIXEL20 || pass == LOOKUP20) rgb = pixel20_color(pass, x, y);
            else if (pass >= ODD && pass <= EVEN_MIP) rgb = odd_color(pass, x, y);
            else if (pass == FOG20 || pass == PAIR20) rgb = fog20_color(x);
            else if (pass == VERTEX20) rgb = vs20_color(x, y);
            else if (pass == SIX) rgb = six_color(x, y);
            else if (pass == SHADER14) rgb = shader14_color(x, y);
            else if (pass == SHADER13) rgb = shader13_color(x, y);
            else if (pass == SURFACE) rgb = yuv_test ? yuv_color(x, y) : stretched_color(x, y);
            else if (pass == RT_TEXTURE) rgb = rt_color(x, y);
            else if (pass == RT_ALPHA) rgb = alpha_color(x);
            else if (pass == DYNAMIC) rgb = dynamic_color(x, y);
            else if (pass == FLAT) {
                if (x < SIDE/2) rgb = y << (2*x + y < SIDE ? 16 : 8);
                else rgb = y << (2*x - SIDE >= y ? 8 : 0);
            } else rgb = colors[pattern][2 * (y >= SIDE/2) + (x >= SIDE/2)];
            expected = pack_pixel(rgb);
            actual = bits == 32 ? ((DWORD *)row)[i] & 0xffffff : ((WORD *)row)[i];
            if (actual != expected) {
                bad_x = i;
                bad_y = (height - SIDE) / 2 + y;
                ok = FALSE;
                error = "Back buffer pixel";
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock back buffer", IDirect3DSurface9_UnlockRect(back));
    IDirect3DSurface9_Release(back);
    back = NULL;
    return ok || fail(error);
}

#include "../test-window.h"

#include "../scanout.h"
#include "../lockz.h"
#include "depth32.inc"
#include "../depth24.h"
#include "../world-palette.h"
#include "../world-tween.h"
#include "../texture-blend.h"
#include "../pixel-fog.h"
#include "../lines.h"
#include "../samples.h"
#include "centroid.inc"
#include "resolve.inc"
#include "viewport.inc"
#include "zcopy.inc"
#include "texcopy.inc"
#include "xrgb.inc"
#include "rtmip.inc"
#include "square.inc"
#include "shadow.inc"
#include "pair565.inc"
#include "pairaa.inc"
#include "heap.inc"

static BOOL mode(IDirect3D9 *api)
{
    D3DPRESENT_PARAMETERS pp = {0};
    pp.BackBufferWidth = width;
    pp.BackBufferHeight = height;
    pp.BackBufferFormat = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
    pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = window;
    pp.EnableAutoDepthStencil = TRUE;
    if (pair565_test) {
        TRY("Check R5G6B5 target", IDirect3D9_CheckDeviceFormat(api,0,D3DDEVTYPE_HAL,pp.BackBufferFormat,
            D3DUSAGE_RENDERTARGET,D3DRTYPE_TEXTURE,D3DFMT_R5G6B5));
        TRY("Check D24X8 texture", IDirect3D9_CheckDeviceFormat(api,0,D3DDEVTYPE_HAL,pp.BackBufferFormat,
            D3DUSAGE_DEPTHSTENCIL,D3DRTYPE_TEXTURE,D3DFMT_D24X8));
        TRY("Check 565 and D24X8", IDirect3D9_CheckDepthStencilMatch(api,0,D3DDEVTYPE_HAL,
            pp.BackBufferFormat,D3DFMT_R5G6B5,D3DFMT_D24X8));
    }
    if ((d32f || no_d32f) && !check_d32f_format(api, pp.BackBufferFormat)) return FALSE;
    if ((d24fs8 || no_d24fs8) && !check_d24fs8_format(api, pp.BackBufferFormat)) return FALSE;
    if ((zcopy_24f || zcopy_32 || no_d32) && !check_ms_depth(api, pp.BackBufferFormat)) return FALSE;
    if (lockz && !check_z_formats(api, pp.BackBufferFormat)) return FALSE;
    if (pcf_float || no_pcf_float || pcf_24f || no_pcf_24f || pcf_32 || no_pcf_32) {
        D3DFORMAT fmt = pcf_32 || no_pcf_32 ? D3DFMT_D32 :
                        pcf_24f || no_pcf_24f ? D3DFMT_D24FS8 : D3DFMT_D32F_LOCKABLE;
        HRESULT support = IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
            D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, fmt);
        if (no_pcf_float || no_pcf_24f || no_pcf_32) {
            if (support != D3DERR_NOTAVAILABLE) return fail("Unexpected depth texture");
        } else {
            TRY("PCF depth texture", support);
        }
    }
    if (pcf_packed || pcf_fallback) {
        for (unsigned i = 0; i < 2; ++i) {
            HRESULT support = IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
                D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, packed_maps[i]);
            if (pcf_fallback) {
                if (support != D3DERR_NOTAVAILABLE) return fail("Unexpected packed shadow support");
            } else {
                TRY(i ? "PCF D24X4S4" : "PCF D15S1", support);
            }
        }
    }
    if (no_s1 && IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
            D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D15S1) != D3DERR_NOTAVAILABLE)
        return fail("Unexpected D15S1 support");
    if (depth24 && !check_packed_format(api, pp.BackBufferFormat, D3DFMT_D24X8)) return FALSE;
    pp.AutoDepthStencilFormat = d24fs8 ? D3DFMT_D24FS8 : d32f ? D3DFMT_D32F_LOCKABLE :
                                depth24 ? D3DFMT_D24X8 : lockz ? D3DFMT_D16_LOCKABLE :
                                stencil1 ? D3DFMT_D15S1 : stencil4 ? D3DFMT_D24X4S4 :
                                stencil ? D3DFMT_D24S8 : D3DFMT_D16;
    if (vs30 && !software) TRY("VS30 texture format", IDirect3D9_CheckDeviceFormat(api,0,D3DDEVTYPE_HAL,
        pp.BackBufferFormat,D3DUSAGE_QUERY_VERTEXTEXTURE,D3DRTYPE_TEXTURE,D3DFMT_A8R8G8B8));
    if (norm_vs) for (unsigned i = 0; i < vertex_channel_count(); ++i) {
        const TextureCase *c = normalized_channel(i);
        D3DRESOURCETYPE kind = bump_volume ? D3DRTYPE_VOLUMETEXTURE : bump_cube ? D3DRTYPE_CUBETEXTURE : D3DRTYPE_TEXTURE;
        TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
            D3DUSAGE_QUERY_VERTEXTEXTURE, kind, c->format));
        if (bump_cube || bump_volume)
            TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
                D3DUSAGE_QUERY_FILTER, kind, c->format));
    }
    if (fptex && !fp_formats(api, pp.BackBufferFormat)) return FALSE;
    if (srgb && !srgb_formats(api, pp.BackBufferFormat)) return FALSE;
    if (autogen && !check_autogen(api, pp.BackBufferFormat)) return FALSE;
    if (volumes && !check_volumes(api, pp.BackBufferFormat)) return FALSE;
    if (volume_formats && !check_volume_formats(api, pp.BackBufferFormat)) return FALSE;
    if (mrt) {
        DWORD usage = D3DUSAGE_RENDERTARGET | D3DUSAGE_QUERY_POSTPIXELSHADER_BLENDING;
        TRY("Check MRT blend", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
            usage, D3DRTYPE_TEXTURE, pp.BackBufferFormat));
        if (bits == 32) TRY("Check ARGB blend", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
            pp.BackBufferFormat, usage, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8));
    }
    if (yuv_test) for (unsigned i = 0; i < 2; ++i) {
        D3DFORMAT format = i ? D3DFMT_UYVY : D3DFMT_YUY2;
        TRY(i ? "Check UYVY" : "Check YUY2", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
            pp.BackBufferFormat, 0, D3DRTYPE_SURFACE, format));
        TRY(i ? "Convert UYVY" : "Convert YUY2", IDirect3D9_CheckDeviceFormatConversion(api, 0,
            D3DDEVTYPE_HAL, format, pp.BackBufferFormat));
        if (bits == 32) TRY("Convert YUV to ARGB", IDirect3D9_CheckDeviceFormatConversion(api, 0,
            D3DDEVTYPE_HAL, format, D3DFMT_A8R8G8B8));
    }
    if (linear_textures && !linear_formats(api, pp.BackBufferFormat)) return FALSE;
    if (rgb_pair) for (unsigned i = 0; i < 2; ++i) {
        D3DFORMAT format = i ? D3DFMT_G8R8_G8B8 : D3DFMT_R8G8_B8G8;
        TRY(i ? "GRGB texture" : "RGBG texture", IDirect3D9_CheckDeviceFormat(api, 0,
            D3DDEVTYPE_HAL, pp.BackBufferFormat, 0, D3DRTYPE_TEXTURE, format));
        TRY("RGB filter", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
            pp.BackBufferFormat, D3DUSAGE_QUERY_FILTER, D3DRTYPE_TEXTURE, format));
    }
    if (video_texture) for (unsigned i = 0; i < 2; ++i) {
        D3DFORMAT format = i ? D3DFMT_UYVY : D3DFMT_YUY2;
        TRY(i ? "UYVY texture" : "YUY2 texture", IDirect3D9_CheckDeviceFormat(api, 0,
            D3DDEVTYPE_HAL, pp.BackBufferFormat, 0, D3DRTYPE_TEXTURE, format));
        TRY("Video filter", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
            pp.BackBufferFormat, D3DUSAGE_QUERY_FILTER, D3DRTYPE_TEXTURE, format));
        TRY("Video dynamic", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
            pp.BackBufferFormat, D3DUSAGE_DYNAMIC, D3DRTYPE_TEXTURE, format));
    }
    if (p8_test) for (unsigned i = 0; i < 2; ++i) {
        D3DFORMAT format = i ? D3DFMT_A8P8 : D3DFMT_P8;
        TRY(i ? "A8P8" : "P8", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
            pp.BackBufferFormat, 0, D3DRTYPE_TEXTURE, format));
        TRY("P8 filter", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
            pp.BackBufferFormat, D3DUSAGE_QUERY_FILTER, D3DRTYPE_TEXTURE, format));
        TRY("P8 dynamic", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
            pp.BackBufferFormat, D3DUSAGE_DYNAMIC, D3DRTYPE_TEXTURE, format));
    }
    if (unorm_rt) for (unsigned i = 0; i < 4; ++i) {
        TRY("UNORM RT texture", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
            D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE, unorm_formats[i]));
        TRY("UNORM RT surface", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
            D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, unorm_formats[i]));
    }
    if (channel_textures || unorm || snorm || cxv8u8) for (unsigned i = 0; i < channel_count(); ++i) {
        const TextureCase *c = selected_channels() + i;
        TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
            0, D3DRTYPE_TEXTURE, c->format));
        if (unorm || snorm || cxv8u8) {
            TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
                D3DUSAGE_QUERY_FILTER, D3DRTYPE_TEXTURE, c->format));
            TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
                D3DUSAGE_DYNAMIC, D3DRTYPE_TEXTURE, c->format));
            TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
                0, D3DRTYPE_CUBETEXTURE, c->format));
            TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
                0, D3DRTYPE_VOLUMETEXTURE, c->format));
        }
    }
    if (stencil && !check_packed_format(api, pp.BackBufferFormat, pp.AutoDepthStencilFormat)) return FALSE;
    if (rtt) {
        TRY("Check RT texture", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat,
            D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE, bits == 32 ? D3DFMT_A8R8G8B8 : pp.BackBufferFormat));
    }
    pp.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
    pp.PresentationInterval = scanout ? intervals[scan_mode()] : D3DPRESENT_INTERVAL_IMMEDIATE;
    if (!dev) {
        TRY("CreateDevice", IDirect3D9_CreateDevice(api, 0, D3DDEVTYPE_HAL, window,
            software ? D3DCREATE_SOFTWARE_VERTEXPROCESSING : D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev));
        if (!upload() || (fixed_units && !upload_fixed())) return FALSE;
    } else {
        TRY("Reset", IDirect3DDevice9_Reset(dev, &pp));
    }
    if (zcopy_test) return zcopy_mode();
    if (texcopy_test) return texcopy_mode();
    if (xrgb_test && bits == 32 && !xrgb_mode(api)) return FALSE;
    if (rtmip_test) return rtmip_mode();
    if (heap_test) return heap_mode();
    if (pairaa_test) return pairaa_mode(api);
    if (pair565_test) return pair565_mode();
    if (shadow_test) return shadow_mode();
    if (pcf_test) return pcf_mode();
    if (square_test) return square_mode();
    if (scanout && !check_scanout()) return FALSE;
    if (d32f && !check_d32f()) return FALSE;
    if (d24fs8 && !check_d24fs8()) return FALSE;
    if (lockz && !check_lockz()) return FALSE;
    if (depth24 && !check_depth24()) return FALSE;
    if ((stencil4 || stencil1) &&
        !check_packed_surface(pp.AutoDepthStencilFormat, D3DMULTISAMPLE_NONE)) return FALSE;
    if (palette_test && !check_palette()) return FALSE;
    if (tween_test && !check_tween()) return FALSE;
    if ((texblend_test || texargs_test || premod_test) && !check_texblend()) return FALSE;
    if (pixel_fog_test && !check_pixel_fog()) return FALSE;
    if (line_test && !check_lines()) return FALSE;
    if (timestamp_test && !create_stamps()) return FALSE;
    if (event_queries && !create_events()) return FALSE;
    if (occlusion && !create_visibility()) return FALSE;
    TRY("Lighting", IDirect3DDevice9_SetRenderState(dev, D3DRS_LIGHTING, FALSE));
    TRY("Cull", IDirect3DDevice9_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("Z test", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZENABLE, D3DZB_TRUE));
    TRY("Z write", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZWRITEENABLE, TRUE));
    TRY("Z compare", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESS));
    TRY("Dither off", IDirect3DDevice9_SetRenderState(dev, D3DRS_DITHERENABLE, FALSE));
    if (viewport_test && !check_viewport()) return FALSE;
    TRY("Mag filter", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
    TRY("Min filter", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT));
    if (mrt_gamma && bits == 32 && !gamma_targets(api, pp.BackBufferFormat)) return FALSE;
    if ((fprt || unorm_rt) && !fp_targets_pass()) return FALSE;
    if (mrt) {
        if (!mrt_pass(pp.BackBufferFormat)) return FALSE;
        release_mrt();
        release_surfaces();
    }
    if (yuv_test) for (unsigned i = 0; i < 2; ++i) {
        if (!pump(FALSE)) return fail("Cancelled");
        if (!yuv_pass(i != 0) || !check(SURFACE)) return FALSE;
        release_surfaces();
        TRY("Present YUV", IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL));
        ++frames;
        Sleep(160);
    }
    if (surfaces) {
        if (!pump(FALSE)) return fail("Cancelled");
        if (!surface_pass(pp.BackBufferFormat) || !check(SURFACE)) return FALSE;
        release_surfaces();
        TRY("Present surface", IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL));
        ++frames;
        Sleep(160);
    }
    for (unsigned pass = RT_TEXTURE; rtt && pass <= RT_ALPHA; ++pass) {
        if (pass == RT_ALPHA && (!separate_alpha || bits != 32)) break;
        if (!pump(FALSE)) return fail("Cancelled");
        if (!rt_pass(pp.BackBufferFormat, pass == RT_ALPHA) || !check(pass)) return FALSE;
        release_surfaces();
        TRY("Present RT", IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL));
        ++frames;
        Sleep(160);
    }
    static const unsigned all_tests[] = {HLSL_LIGHT, HLSL_TEXTURE, HLSL_POS, HLSL_REVERSE, HLSL_LOOP,
                                     PS30_HIGH, PS30_DEF, PS30_POS, PS30_FACE, PS30_REVERSE,
                                     PS30_EXPLICIT, PS30_PAIR, PS30_INDEX, PS30_GOURAUD, PS30_SPECULAR,
                                     PS30_CLIP, PS30_NOCLIP, PS30_POINT, PS30_CENTER, PS30_BARE, PS30_SPRITE, PS30_PLAIN,
                                     VS30_MOVE, VS30_BASE, VS30_LOD, VS30_LAST,
                                     PROJ_Z, PROJ_W, PROJ_MIP, PROJ_PS,
                                     WIDE_U, WIDE_V, WIDE_ODD, WIDE_DYNAMIC,
                                     INSTANCE_ONCE, INSTANCE_DIV, INSTANCE_THREE, INSTANCE_FOUR,
                                     SHARED_TYPE, SHARED_PART, SHARED_ORDER, SHARED_STREAM,
                                     PS_BRANCH, PS_BREAKP, PS_CALLNZ, PS_MERGE,
                                     PS_REPEAT, PS_ZERO, PS_LOCAL, PS_CALL,
                                     PS_MASK, PS_DERIVE, PS_EXPLICIT, PS_CHAIN,
                                     PS_LONG, PS_READS, PS_KILL,
                                     VS_BRANCH, VS_MASK, VS_LOOP,
                                     BLOCK_FIRST, BLOCK_FIRST+1, BLOCK_FIRST+2,
                                     BLOCK_FIRST+3, BLOCK_FIRST+4, BLOCK_LAST,
                                     VFMT_FIRST, VFMT_FIRST+1, VFMT_FIRST+2,
                                     VFMT_FIRST+3, VFMT_FIRST+4, VFMT_FIRST+5,
                                     VFMT_FIRST+6, VFMT_FIRST+7, VFMT_LAST,
                                     AUTO_DYNAMIC, AUTO_WRITE, AUTO_MANAGED, AUTO_POINT, AUTO_FILL,
                                     CUBE_DYNAMIC, CUBE_WRITE, CUBE_MANAGED, CUBE_POINT, CUBE_FILL, CUBE_MIP,
                                     VOL_DYNAMIC, VOL_MANAGED, VOL_DIRTY, VOL_MIP, VOL_SYSTEM, VOL_LINEAR,
                                     FORMAT11, FORMAT20, CLIP_WORLD, CLIP_SHADER, CLIP_OFF,
                                     ANISOTROPIC, SAMPLER_LOD, SRGB, CHANNELS, ADDRESSING,
                                     STENCIL_SIDES, STENCIL_OPS, STENCIL_DEPTH, STENCIL_SWITCH,
                                     BIASED, CONSTANT_BLEND, OVERLAY, EQUAL_Z, COLOR_MASK, BLENDING,
                                     PIXEL20, LOOKUP20, PAIR20,
                                     ODD, ODD_MIP, ODD_LOD, EVEN_MIP,
                                     FOG20, VERTEX20, SIX, SHADER14, SHADER13,
                                     DYNAMIC, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned bump_volume_tests[] = {FP_VOLUME, FP_LINEAR, FP_VERTEX, FP_VERTEX_LINEAR,
                                                   FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned bump_cube_tests[] = {FP_CUBE, FP_VERTEX, FP_VERTEX_LINEAR, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned vertex_tests[] = {FP_VERTEX, FP_VERTEX_LINEAR, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned fp_tests[] = {FP_SIGNED, FP_POINT, FP_LINEAR, FP_DYNAMIC, FP_VERTEX, FP_CUBE, FP_VOLUME, FP_WIDE, FP_MIP, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned norm_tests[] = {CHANNELS, FP_SIGNED, FP_POINT, FP_LINEAR, FP_DYNAMIC, FP_CUBE,
                                          FP_VOLUME, FP_WIDE, FP_MIP, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned fixed_tests[] = {FIXED_SHORT, FIXED_FULL, FIXED_MODEL, FIXED_TEMP, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned wrap_tests[] = {WRAP_SCREEN, WRAP_MODEL, WRAP_DUAL, WRAP_HIGH, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned bump_tests[] = {BUMP_FIRST, BUMP_MIDDLE, BUMP_FOUR, BUMP_SIX, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned sprite_tests[] = {SPRITE_FIXED, SPRITE_SIZE, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned psmip_tests[] = {MIP_PLANE, MIP_CUBE, MIP_RGB, FLAT, SCREEN, INDEXED, PROGRAM};
    static const unsigned volaniso_tests[] = {
        VOL_DYNAMIC, VOL_MANAGED, VOL_DIRTY, VOL_MIP, VOL_SYSTEM, VOL_LINEAR, FLAT, SCREEN, INDEXED, PROGRAM
    };
    static const unsigned packed_tests[] = {
        AUTO_DYNAMIC, AUTO_WRITE, AUTO_MANAGED, AUTO_POINT,
        CUBE_DYNAMIC, CUBE_WRITE, CUBE_MANAGED, CUBE_POINT
    };
    static const unsigned basic_tests[] = {FLAT, SCREEN, INDEXED, PROGRAM};
    enum { MIP_PASSES = sizeof packed_tests / sizeof *packed_tests };
    static const unsigned cubeaniso_tests[] = {
        ANISOTROPIC, CUBE_MANAGED, CUBE_POINT, FLAT, SCREEN, INDEXED, PROGRAM
    };
    static const unsigned cubenpot_tests[] = {
        BLOCK_FIRST+3, BLOCK_FIRST+4, BLOCK_LAST,
        CUBE_DYNAMIC, CUBE_WRITE, CUBE_MANAGED, CUBE_POINT, CUBE_FILL, CUBE_MIP,
        FLAT, SCREEN, INDEXED, PROGRAM
    };
    static const unsigned volnpot_tests[] = {
        VFMT_FIRST, VFMT_FIRST+1, VFMT_FIRST+2, VFMT_FIRST+3, VFMT_FIRST+4, VFMT_FIRST+5,
        VFMT_FIRST+6, VFMT_FIRST+7, VFMT_LAST,
        VOL_DYNAMIC, VOL_MANAGED, VOL_DIRTY, VOL_MIP, VOL_SYSTEM, VOL_LINEAR,
        FLAT, SCREEN, INDEXED, PROGRAM
    };
    static const unsigned p8_tests[] = {CHANNELS, FLAT, SCREEN, INDEXED, PROGRAM};
    const unsigned *tests = fixed_units ? fixed_tests : wrap_test ? wrap_tests : bumpmip ? bump_tests : sprites ? sprite_tests : psmip ? psmip_tests : volaniso ? volaniso_tests : packed_mips ? basic_tests : cubeaniso ? cubeaniso_tests : cubenpot ? cubenpot_tests : volnpot ? volnpot_tests : linear_textures || rgb_pair || video_texture || p8_test ? p8_tests : unorm || snorm || cxv8u8 ? norm_tests : bump_volume ? bump_volume_tests : bump_cube ? bump_cube_tests : norm_vs ? vertex_tests : fptex ? fp_tests : all_tests;
    unsigned count = fixed_units ? sizeof fixed_tests / sizeof *fixed_tests :
                     wrap_test ? sizeof wrap_tests / sizeof *wrap_tests :
                     bumpmip ? sizeof bump_tests / sizeof *bump_tests :
                     sprites ? sizeof sprite_tests / sizeof *sprite_tests :
                     psmip ? sizeof psmip_tests / sizeof *psmip_tests :
                     volaniso ? sizeof volaniso_tests / sizeof *volaniso_tests :
                     packed_mips ? sizeof basic_tests / sizeof *basic_tests :
                     cubeaniso ? sizeof cubeaniso_tests / sizeof *cubeaniso_tests :
                     cubenpot ? sizeof cubenpot_tests / sizeof *cubenpot_tests :
                     volnpot ? sizeof volnpot_tests / sizeof *volnpot_tests :
                     linear_textures || rgb_pair || video_texture || p8_test ? sizeof p8_tests / sizeof *p8_tests :
                     unorm || snorm || cxv8u8 ? sizeof norm_tests / sizeof *norm_tests :
                     bump_volume ? sizeof bump_volume_tests / sizeof *bump_volume_tests :
                     bump_cube ? sizeof bump_cube_tests / sizeof *bump_cube_tests :
                     norm_vs ? sizeof vertex_tests / sizeof *vertex_tests :
                     fptex ? sizeof fp_tests / sizeof *fp_tests : sizeof all_tests / sizeof *all_tests;
    unsigned first = fixed_units ? FIXED_SHORT : wrap_test ? WRAP_SCREEN : bumpmip ? BUMP_FIRST : sprites ? SPRITE_FIXED : psmip ? MIP_PLANE : volaniso ? VOL_DYNAMIC : packed_mips ? FLAT : cubeaniso ? ANISOTROPIC : cubenpot ? BLOCK_FIRST+3 : linear_textures || rgb_pair || video_texture || p8_test || unorm || snorm || cxv8u8 ? CHANNELS : bump_volume ? FP_VOLUME : bump_cube ? FP_CUBE : norm_vs ? FP_VERTEX : fptex ? FP_SIGNED : hlsl ? HLSL_LIGHT : ps30 ? PS30_HIGH : vs30 ? VS30_MOVE : projection ? PROJ_Z : wide_maps ? WIDE_U : instances ? INSTANCE_ONCE : shared ? SHARED_TYPE : psdynamic ? PS_BRANCH : psflow ? PS_REPEAT : ps2a ? PS_MASK : ps2b ? PS_LONG : vs2x ? VS_BRANCH : blocks ? BLOCK_FIRST : volume_formats ? VFMT_FIRST : autogen ? AUTO_DYNAMIC :
                     volumes ? VOL_DYNAMIC : formats ? FORMAT11 : planes ? CLIP_WORLD :
                     aniso ? ANISOTROPIC : sampler_lod ? SAMPLER_LOD :
                      srgb ? SRGB : channel_textures ? CHANNELS : address_modes ? ADDRESSING :
                     two_sided ? STENCIL_SIDES : stencil ? STENCIL_OPS :
                     bias ? BIASED : multipass ? OVERLAY : output_ops ? COLOR_MASK :
                     ps20 ? PIXEL20 : npot ? ODD : vs20 ? FOG20 :
                     ps14 ? SIX : ps13 ? SHADER13 : extended ? DYNAMIC : FLAT;
    unsigned start = 0;
    while (start < count && tests[start] != first) ++start;
    if (start == count) return fail("Missing first test");
    unsigned extra = packed_mips ? MIP_PASSES * auto_format_count() : 0;
    count += extra;  // The held test must stop only after all six display modes.
    for (unsigned step = start; step < count; ++step) {
        unsigned pass;
        if (step < extra) {
            unsigned format = step / MIP_PASSES;
            auto_format = auto_format_at(format);
            auto_bytes = auto_signed ? auto_signed_case(format)->bytes :
                         auto_float ? (auto_format >= D3DFMT_R32F ? 4u << (auto_format-D3DFMT_R32F) :
                                         2u << (auto_format-D3DFMT_R16F)) :
                         auto_unorm ? (auto_format == D3DFMT_A16B16G16R16 ? 8 : 4) :
                         auto_channels ? channel_cases[format].bytes : 2;
            pass = packed_tests[step % MIP_PASSES];
        } else pass = tests[step - extra];
        if (unorm && pass == FP_SIGNED) continue;
        BOOL pixel = pass == PIXEL20 || pass == LOOKUP20 || (pass >= PS_LONG && pass < SHARED_TYPE);
        BOOL output = pass == COLOR_MASK || pass == BLENDING || pass == BIASED || pass == CONSTANT_BLEND;
        BOOL overlay = pass == OVERLAY || pass == EQUAL_Z;
        BOOL shader = pass == SHADER13 || pass == SHADER14 || pixel;
        if (!pump(FALSE)) return fail("Cancelled");
        if (pass == FLAT || pass == SCREEN) {
            TRY("Shade mode", IDirect3DDevice9_SetRenderState(dev, D3DRS_SHADEMODE,
                                                              pass == FLAT ? D3DSHADE_FLAT : D3DSHADE_GOURAUD));
            TRY("Vertex fog", IDirect3DDevice9_SetRenderState(dev, D3DRS_FOGENABLE, pass == FLAT));
        }
        if (pass == SCREEN)
            TRY("SetTexture", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)texture));
        BOOL odd = pass >= ODD && pass <= EVEN_MIP;
        BOOL wide = pass >= WIDE_U && pass <= WIDE_DYNAMIC;
        BOOL transformed = wide || pass <= SCREEN || pass == DYNAMIC || pass == ADDRESSING ||
                           pass == CHANNELS || pass == SRGB || pass == SAMPLER_LOD || pass == ANISOTROPIC || odd;
        DWORD fvf = (transformed ? D3DFVF_XYZRHW : D3DFVF_XYZ) | D3DFVF_DIFFUSE |
                    (pass == FLAT ? D3DFVF_SPECULAR : D3DFVF_TEX1);
        if ((pass < CLIP_WORLD || wide) && !overlay && !output && !shader && pass != SIX)
            TRY("SetFVF", IDirect3DDevice9_SetFVF(dev, fvf));
        if (pass == COLOR_MASK)
            TRY("Mask before clear", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, 0));
        if (pass == SRGB && bits == 32)
            TRY("sRGB before clear", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRGBWRITEENABLE, TRUE));
        if (pass == PROGRAM && !shaders()) return FALSE;
        BOOL generate = pass >= AUTO_DYNAMIC && pass <= CUBE_MIP;
        if (generate && !prepare_autogen(pass)) return FALSE;
        if (pass >= MIP_PLANE && !prepare_dependent(pass)) return FALSE;
        DWORD flags = D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | (stencil ? D3DCLEAR_STENCIL : 0);
        // Keep both faces strictly inside the clip volume. The legacy
        // software VP path can discard whole XYZRHW triangles at Z=1.
        float clear_z = shader ? .5f : pass == DYNAMIC ? .25f : pass == STENCIL_SIDES ? .75f : 1.f;
        // Detect an older demo that ignores a requested test switch.
        DWORD clear_color = bump_volume ? 0xff605070 : bump_cube ? 0xff507060 : bump_vs ? 0xff705030 : channel_vs ? 0xff507030 : norm_vs ? 0xff406050 : mrt_gamma ? 0xff306070 : unorm_rt ? 0xff704030 : xrgb_test ? 0xff603050 : index32_up ? 0xff305060 : index32_test ? 0xff506030 :
                            timestamp_test ? 0xff305070 : 0xff203040;
        TRY("Clear", IDirect3DDevice9_Clear(dev, 0, NULL, flags, clear_color, clear_z, 0x3c));
        if (timestamp_test && !start_stamps()) return FALSE;
        TRY("BeginScene", IDirect3DDevice9_BeginScene(dev));
        BOOL ok = pass == SPRITE_FIXED || pass == SPRITE_SIZE ? draw_sprites(pass == SPRITE_SIZE) :
                  pass >= FIXED_SHORT ? draw_fixed(pass) :
                  pass >= WRAP_SCREEN ? draw_wrap(pass) :
                  pass >= BUMP_FIRST ? draw_bump_mip(pass) :
                  pass >= MIP_PLANE ? draw_dependent(pass) :
                  pass >= FP_SIGNED ? draw_fp(pass) :
                  pass >= HLSL_LIGHT ? draw_hlsl(pass) :
                  pass >= PS30_HIGH ? draw_ps30(pass,NULL) :
                  pass >= VS30_MOVE ? draw_vs30(pass) :
                  pass >= PROJ_Z ? draw_projection(pass) :
                  pass >= WIDE_U ? draw_wide(pass) :
                  pass >= INSTANCE_ONCE ? draw_instances(pass) :
                  pass >= SHARED_TYPE ? draw_shared(pass) :
                  pass >= PS_BRANCH ? draw_ps_dynamic(pass) :
                  pass >= PS_REPEAT ? draw_ps_flow(pass) :
                  pass >= PS_MASK ? draw_ps2a(pass) :
                  pass >= PS_LONG ? draw_ps2b(pass) :
                  pass >= VS_BRANCH ? draw_vs2x(pass) :
                  pass >= BLOCK_FIRST ? draw_blocks(pass) :
                  pass >= VFMT_FIRST ? draw_volume_formats(pass) :
                  generate ? draw_autogen(pass) :
                  pass >= VOL_DYNAMIC ? draw_volume(pass) :
                  pass >= STENCIL_OPS ? draw_stencil(pass) : overlay ? draw_multipass(pass == EQUAL_Z) :
                  pass >= FORMAT11 ? draw_formats(pass == FORMAT20) :
                  pass >= CLIP_WORLD ? draw_clip(pass) :
                  pass == ANISOTROPIC ? (cubeaniso ? draw_cube_aniso() : draw_aniso()) : pass == SAMPLER_LOD ? draw_lod() :
                  pass == SRGB ? draw_srgb() : pass == CHANNELS ? (linear_textures ? draw_linear_texels() : rgb_pair ? draw_rgb_pairs() : video_texture ? draw_video() : p8_test ? draw_p8() : draw_channels()) :
                  pass == ADDRESSING ? draw_address() : output ? draw_output(pass) :
                  pixel ? draw_pixel20(pass) : odd ? draw_odd(pass) :
                  pass == FOG20 || pass == PAIR20 ? draw_fog20(pass == PAIR20) :
                  pass == VERTEX20 ? draw_vs20() : pass == SIX ? draw_six() :
                  pass == SHADER14 ? draw_shader14() : pass == SHADER13 ? draw_shader13() :
                  pass == DYNAMIC ? draw_dynamic() :
                  pass == FLAT ? draw_flat() : occlusion ? draw_visibility(pass) : draw(pass, FALSE) && draw(pass, TRUE);
        if (ok && event_queries && pass == FORMAT11) ok = wait_events(1);
        if (ok && timestamp_test && pass == SCREEN) ok = stop_stamps();
        HRESULT end = IDirect3DDevice9_EndScene(dev);
        if ((generate && !keep_autogen(pass)) || (cubeaniso && pass == ANISOTROPIC)) release_autogen();
        if (pass >= MIP_PLANE) release_dependent();
        release_dynamic();
        release_volumes();
        release_fog_streams();
        release_shared();
        release_instances();
        if (!ok) return FALSE;
        TRY("EndScene", end);
        if (timestamp_test && pass != SCREEN && !stop_stamps()) return FALSE;
        // Repeat without intervening state changes. The short ISSUEQUERY
        // stream forces the driver's continuation path on Windows 2000.
        if (event_queries && pass == FORMAT20 && (!wait_events(4) || !wait_events(4) || !wait_events(1)))
            return FALSE;
        if (!check(pass)) return FALSE;
        TRY("Present", IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL));
        ++frames;
#ifdef RS9_HOLD_LAST
        unsigned total = MODES * (count - start + surfaces + 2*yuv_test + rtt);
        total += separate_alpha * (MODES / 2);
        unsigned reads = (surfaces + yuv_test) * MODES + (rtt + separate_alpha) * (MODES / 2);
        if (xrgb_test) reads += XRGB_READS * (MODES / 2);
        if (mrt) reads += 4 * MODES;
        if (fprt) reads += 6 * MODES;
        if (unorm_rt) reads += 8 * MODES;
        if (mrt_gamma) reads += GAMMA_READS * (MODES / 2);
        if (frames == total && samples == total * SIDE * SIDE + reads * 64 * 64) pump(TRUE);
#endif
        Sleep(160);
    }
    release_fp_targets();
    release_visibility();
    release_stamps();
    release_events();
    return TRUE;
}

static BOOL run(IDirect3D9 *api)
{
    static const unsigned widths[] = {640, 800, 1024};
    TRY("GetDeviceCaps", IDirect3D9_GetDeviceCaps(api, 0, D3DDEVTYPE_HAL, &caps));
    if (index32_test && caps.MaxVertexIndex < 262143) TRY("Index32 caps", D3DERR_NOTAVAILABLE);
    if (rgb_pair && (caps.PixelShader1xMaxValue < 255.f ||
                     caps.PixelShaderVersion < D3DPS_VERSION(3,0))) TRY("Packed RGB caps", D3DERR_NOTAVAILABLE);
    if ((fpmrt || unorm_rt) && !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS))
        TRY("Mixed MRT caps", D3DERR_NOTAVAILABLE);
    if ((mrt || fpmrt || unorm_rt || mrt_gamma) && (caps.NumSimultaneousRTs < 4 ||
        !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_INDEPENDENTWRITEMASKS) ||
        !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_MRTPOSTPIXELSHADERBLENDING))) TRY("MRT caps", D3DERR_NOTAVAILABLE);
    if ((wrap_sm3 || norm_vs) && (caps.VertexShaderVersion < D3DVS_VERSION(3,0) ||
                     caps.PixelShaderVersion < D3DPS_VERSION(3,0))) TRY("Shader model 3", D3DERR_NOTAVAILABLE);
    if ((vs30 || fptex) && caps.VertexShaderVersion < D3DVS_VERSION(3,0)) TRY("VS30 version", D3DERR_NOTAVAILABLE);
    if (ps30 && (!(caps.RasterCaps & D3DPRASTERCAPS_COLORPERSPECTIVE) ||
                 !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_CLIPTLVERTS) ||
                 !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_CLIPPLANESCALEDPOINTS) || caps.MaxPointSize < 96.f))
        TRY("D3D9 colour and clipping caps", D3DERR_NOTAVAILABLE);
    if (vs30 && (caps.PixelShaderVersion < D3DPS_VERSION(3,0) ||
                 caps.MaxPixelShader30InstructionSlots < 512 || caps.MaxPShaderInstructionsExecuted < 65535))
        TRY("PS30 caps", D3DERR_NOTAVAILABLE);
    if (vs30 && (caps.MaxVertexShader30InstructionSlots < 512 ||
        !(caps.VertexTextureFilterCaps & D3DPTFILTERCAPS_MINFPOINT) || !(caps.VertexTextureFilterCaps & D3DPTFILTERCAPS_MAGFPOINT)))
        TRY("VS30 caps", D3DERR_NOTAVAILABLE);
    if (projection && (!(caps.TextureCaps & D3DPTEXTURECAPS_PROJECTED) ||
                       !(caps.TextureCaps & D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE)))
        TRY("Projection caps", D3DERR_NOTAVAILABLE);
    if (p8_test && !(caps.TextureCaps & D3DPTEXTURECAPS_ALPHAPALETTE))
        TRY("P8 palette alpha", D3DERR_NOTAVAILABLE);
    if ((unorm || snorm || cxv8u8) && caps.MaxTextureWidth < 4096)
        TRY("4096 normalized texture width", D3DERR_NOTAVAILABLE);
    if (wide_maps && (caps.MaxTextureWidth < 4096 || caps.MaxTextureHeight < 4096 ||
                      caps.MaxTextureAspectRatio < 4096 || caps.MaxTextureRepeat < 8192))
        TRY("4096 texture caps", D3DERR_NOTAVAILABLE);
    if (shared && !(caps.DevCaps2 & D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET))
        TRY("Shared offsets caps", D3DERR_NOTAVAILABLE);
    if (psdynamic && caps.PS20Caps.DynamicFlowControlDepth < 24) TRY("ps dynamic caps", D3DERR_NOTAVAILABLE);
    if (psflow && (caps.PS20Caps.StaticFlowControlDepth < 4 || caps.MaxPShaderInstructionsExecuted < 65535))
        TRY("ps static caps", D3DERR_NOTAVAILABLE);
    if (ps2a && (caps.PS20Caps.Caps & 0x1f) != 0x1f) TRY("ps_2_a caps", D3DERR_NOTAVAILABLE);
    if (ps2b && (!(caps.PS20Caps.Caps & D3DPS20CAPS_NOTEXINSTRUCTIONLIMIT) || caps.PS20Caps.NumTemps < 32 ||
                 caps.PS20Caps.NumInstructionSlots < 512 || caps.MaxPShaderInstructionsExecuted < 512))
        TRY("ps_2_b caps", D3DERR_NOTAVAILABLE);
    if (vs2x && (!(caps.VS20Caps.Caps & D3DVS20CAPS_PREDICATION) || caps.VS20Caps.NumTemps < 32 ||
                 caps.VS20Caps.DynamicFlowControlDepth < 24)) TRY("vs_2_x caps", D3DERR_NOTAVAILABLE);
    if (vs20 && (caps.VertexShaderVersion < D3DVS_VERSION(2, 0) || caps.MaxVertexShaderConst < 256 ||
                 caps.MaxStreams < 8 || !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_FOGANDSPECULARALPHA) ||
                 caps.VS20Caps.NumTemps < 12 || caps.VS20Caps.StaticFlowControlDepth < 4 ||
                 caps.MaxVShaderInstructionsExecuted < 65535)) return fail("Vertex shader 2.0 caps");
    if (npot && (caps.TextureCaps & (D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_NONPOW2CONDITIONAL)))
        return fail("Unrestricted 2D texture size");
    if (ps14 && caps.PixelShaderVersion < D3DPS_VERSION(1, 4)) return fail("Pixel shader 1.4 caps");
    if (stencil && (caps.StencilCaps & 255) != 255) return fail("Stencil operations");
    if (formats && (caps.DeclTypes & 0x3ff) != 0x3ff) return fail("Packed vertex types");
    if (planes && caps.MaxUserClipPlanes < 6) return fail("User clip planes");
    if (two_sided && !(caps.StencilCaps & D3DSTENCILCAPS_TWOSIDED)) return fail("Two-sided stencil caps");
    DWORD modes = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_INDEPENDENTUV |
                  D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_MIRRORONCE;
    if (address_modes && (caps.TextureAddressCaps & modes) != modes) return fail("Texture address caps");
    if (aniso && (!(caps.RasterCaps & D3DPRASTERCAPS_ANISOTROPY) ||
        !(caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) || caps.MaxAnisotropy < 8))
        return fail("Anisotropy caps");
    if (cubeaniso && (!(caps.CubeTextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) ||
        caps.MaxAnisotropy < 16))
        return fail("Cube anisotropy caps");
    if (volaniso && (!!(caps.VolumeTextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) == !!volfallback ||
        caps.MaxAnisotropy < 16)) return fail("Volume anisotropy caps");
    if (sampler_lod && !(caps.RasterCaps & D3DPRASTERCAPS_MIPMAPLODBIAS)) return fail("LOD bias caps");
    if (separate_alpha && !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_SEPARATEALPHABLEND))
        return fail("Separate alpha caps");
    if (bias && (!(caps.RasterCaps & D3DPRASTERCAPS_DEPTHBIAS) ||
                 !(caps.RasterCaps & D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS) ||
                 !(caps.SrcBlendCaps & D3DPBLENDCAPS_BLENDFACTOR) ||
                 !(caps.DestBlendCaps & D3DPBLENDCAPS_BLENDFACTOR))) return fail("Depth bias / blend factor caps");
    if (output_ops && (!(caps.PrimitiveMiscCaps & D3DPMISCCAPS_COLORWRITEENABLE) ||
                       !(caps.PrimitiveMiscCaps & D3DPMISCCAPS_BLENDOP) ||
                       !(caps.SrcBlendCaps & D3DPBLENDCAPS_DESTALPHA))) return fail("Output capabilities");
    if (ps20 && (caps.PixelShaderVersion < D3DPS_VERSION(2, 0) || caps.PS20Caps.NumTemps < 12 ||
                 caps.PS20Caps.NumInstructionSlots < 96 || caps.MaxPShaderInstructionsExecuted < 96))
        return fail("Pixel shader 2.0 caps");
    if (fixed_units && (caps.MaxTextureBlendStages != fixed_units || caps.MaxSimultaneousTextures != fixed_units))
        return fail("Fixed stage and texture caps");
    if (ps14 && (caps.MaxSimultaneousTextures < 6 || caps.MaxTextureBlendStages < 6))
        return fail("Six fixed stages");
    if (ps13 && caps.PixelShaderVersion < D3DPS_VERSION(1, 3)) return fail("Pixel shader 1.3 caps");
    if (extended && (!(caps.Caps2 & D3DCAPS2_DYNAMICTEXTURES) ||
                     !(caps.DevCaps2 & D3DDEVCAPS2_STREAMOFFSET) || !(caps.RasterCaps & D3DPRASTERCAPS_SCISSORTEST)))
        return fail("DDI 9 dynamic texture, stream offset or scissor caps");
    if ((!software && (!(caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) ||
                       caps.VertexShaderVersion < D3DVS_VERSION(1, 1))) || caps.PixelShaderVersion < D3DPS_VERSION(1, 1))
        return fail("HAL T&L or shader 1.1 caps");
    WNDCLASSA wc = {.lpfnWndProc = proc, .hInstance = GetModuleHandleA(NULL), .lpszClassName = "RSCheck9"};
    if (!RegisterClassA(&wc)) return fail("Window class");
    window = CreateWindowExA(0, wc.lpszClassName, "RS D3D9", WS_POPUP | WS_VISIBLE, 0, 0,
                             1024, 768, NULL, NULL, wc.hInstance, NULL);
    if (!window) return fail("Window");
    ShowWindow(window, SW_SHOWNORMAL);
    UpdateWindow(window);
    if (sample_test && aa_nine) {
        // Exercise the private samples across target switches, colour fills,
        // query results and resolves before presenting the reference frame.
        resolve_argb = TRUE;
        if (!resolve_run(api)) return FALSE;
        if (aa_frames != 3 || samples != 3*SIDE*SIDE) return aa_error("Incomplete 9x resolve");
        aa_frames = samples = 0;
    }
    if (sample_test) return aa_run(api);
    if (resolve_test) {
        if (!resolve_run(api)) return FALSE;
#ifdef RS9_HOLD_LAST
        // Only let the app test present its reference frame after
        // every offscreen readback passed.
        if (aa_frames != (centroid_test ? 14u : resolve_argb ? 6u : 4u) || samples != aa_frames * SIDE * SIDE)
            return aa_error("Incomplete resolve");
        aa_frames = samples = 0;
        resolve_test = FALSE;
        sample_test = TRUE;
        return aa_run(api);
#else
        return TRUE;
#endif
    }
    if (scanout && !directdraw_scan()) return FALSE;
    for (unsigned i = 0; i < MODES; ++i) {
        width = widths[i / 2];
        height = width * 3 / 4;
        bits = i & 1 ? 32 : 16;
        if (!mode(api)) return FALSE;
        if (d24fs8 && d24fs8_pixels != (i+1)*4096) return fail("Incomplete D24FS8");
    }
    if (heap_test) {
        if (frames != 18 || samples != 9441792) return fail("Incomplete heap test");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    if (pairaa_test) {
        if (frames != 6 || samples != 6096384) return fail("Incomplete packed samples");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    if (pair565_test) {
        if (frames != 6 || samples != 28313088) return fail("Incomplete shadow pairs");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    if (shadow_test) {
        if (frames != 6 || samples != 62916096) return fail("Incomplete shadow maps");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    if (pcf_test) {
        if (frames != 6 || samples != 3147264) return fail("Incomplete depth comparisons");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    if (square_test) {
        if (frames != 6 || samples != 9438720) return fail("Incomplete square targets");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    if (rtmip_test) {
        if (frames != 6 || samples != 4050432) return fail("Incomplete mip targets");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    if (texcopy_test) {
        if (frames != 18 || samples != 9441792) return fail("Incomplete texture copies");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    if (zcopy_test) {
        unsigned ms = zcopy_24f || zcopy_32 ? 36 : zcopy_nine ? 60 : zcopy_s1 ? 12 : 48;
        unsigned pairs = zcopy_32 || zcopy_24f || zcopy_nine || zcopy_s1 ? 1 : 5;
        // Each pair reads both directions. D16_LOCKABLE also reads the Z surface.
        unsigned full = 4 * (640*480 + 800*600 + 1024*768) * (pairs == 1 ? 1 : 6);
        if (frames != pairs * 12 || samples != full + ms * 64 * 64)
            return fail("Incomplete depth copies");
#ifdef RS9_HOLD_LAST
        pump(TRUE);
#endif
    }
    return TRUE;
}

void start(void)
{
    static char path[MAX_PATH + 16], message[384];
    UINT len = GetSystemDirectoryA(path, MAX_PATH);
    if (!len || len >= MAX_PATH) ExitProcess(2);
    lstrcatA(path, "\\d3d9.dll");
    HMODULE mod = LoadLibraryA(path);
    Create9 create = mod ? (Create9)(void *)GetProcAddress(mod, "Direct3DCreate9") : NULL;
    IDirect3D9 *api = create ? create(D3D_SDK_VERSION) : NULL;
    // Each later probe includes its predecessors. Keep the hardware
    // and software vertex paths on exactly the same test sequence.
    static const struct { const char *hw, *sw; BOOL *enabled; } probes[] = {
#define PROBE(name, flag) {"/" name, "/" name "sw", &flag}
        PROBE("ddi9", extended), PROBE("surface", surfaces), PROBE("ps13", ps13),
        PROBE("ps14", ps14), PROBE("vs20", vs20), PROBE("npot", npot),
        PROBE("ps20", ps20), PROBE("output", output_ops), PROBE("mesh", multipass),
        PROBE("bias", bias), PROBE("stencil", stencil), PROBE("rtt", rtt),
        PROBE("alpha", separate_alpha), PROBE("twoside", two_sided), PROBE("address", address_modes),
        PROBE("channels", channel_textures), PROBE("srgb", srgb), PROBE("lod", sampler_lod),
        PROBE("aniso", aniso), PROBE("scanout", scanout), PROBE("clip", planes),
        PROBE("formats", formats), PROBE("event", event_queries), PROBE("occlusion", occlusion),
        PROBE("mrt", mrt), PROBE("volume", volumes), PROBE("autogen", autogen),
        PROBE("volfmt", volume_formats), PROBE("blocks", blocks), PROBE("vs2x", vs2x),
        PROBE("ps2b", ps2b), PROBE("ps2a", ps2a), PROBE("psflow", psflow), PROBE("psdynamic", psdynamic),
        PROBE("shared", shared), PROBE("inst", instances), PROBE("wide", wide_maps), PROBE("project", projection),
        PROBE("vs30", vs30), PROBE("ps30", ps30), PROBE("hlsl", hlsl)
#undef PROBE
    };
    for (const char *p = GetCommandLineA(); *p; ++p) if (*p == ' ') {
        if (!lstrcmpiA(p+1, "/sw")) software = TRUE;
        if (!lstrcmpiA(p+1, "/bumpvol") || !lstrcmpiA(p+1, "/bumpvolsw")) {
            bump_volume = bump_vs = norm_vs = TRUE;
            software = !lstrcmpiA(p+1, "/bumpvolsw");
        }
        if (!lstrcmpiA(p+1, "/bumpcube") || !lstrcmpiA(p+1, "/bumpcubesw")) {
            bump_cube = bump_vs = norm_vs = TRUE;
            software = !lstrcmpiA(p+1, "/bumpcubesw");
        }
        if (!lstrcmpiA(p+1, "/bumpvs") || !lstrcmpiA(p+1, "/bumpvssw")) {
            bump_vs = norm_vs = TRUE;
            software = !lstrcmpiA(p+1, "/bumpvssw");
        }
        if (!lstrcmpiA(p+1, "/chanvs") || !lstrcmpiA(p+1, "/chanvssw")) {
            channel_vs = norm_vs = TRUE;
            software = !lstrcmpiA(p+1, "/chanvssw");
        }
        if (!lstrcmpiA(p+1, "/normvs") || !lstrcmpiA(p+1, "/normvssw")) {
            norm_vs = TRUE;
            software = !lstrcmpiA(p+1, "/normvssw");
        }
        if (!lstrcmpiA(p+1, "/mrtgamma") || !lstrcmpiA(p+1, "/mrtgammasw")) {
            mrt_gamma = TRUE;
            software = !lstrcmpiA(p+1, "/mrtgammasw");
        }
        if (!lstrcmpiA(p+1, "/unormrt") || !lstrcmpiA(p+1, "/unormrtsw")) {
            unorm_rt = TRUE;
            software = !lstrcmpiA(p+1, "/unormrtsw");
        }
        if (!lstrcmpiA(p+1, "/xrgb") || !lstrcmpiA(p+1, "/xrgbsw")) {
            xrgb_test = TRUE;
            software = !lstrcmpiA(p+1, "/xrgbsw");
        }
        if (!lstrcmpiA(p+1, "/index32up") || !lstrcmpiA(p+1, "/index32upsw")) {
            index32_test = index32_up = TRUE;
            software = !lstrcmpiA(p+1, "/index32upsw");
        }
        if (!lstrcmpiA(p+1, "/index32") || !lstrcmpiA(p+1, "/index32sw")) {
            index32_test = TRUE;
            software = !lstrcmpiA(p+1, "/index32sw");
        }
        if (!lstrcmpiA(p+1, "/timestamp") || !lstrcmpiA(p+1, "/timestampsw")) {
            timestamp_test = TRUE;
            software = !lstrcmpiA(p+1, "/timestampsw");
        }
        if (!lstrcmpiA(p+1, "/fpmrt") || !lstrcmpiA(p+1, "/fpmrtsw")) {
            fpmrt = fprt = fptex = TRUE;
            software = !lstrcmpiA(p+1, "/fpmrtsw");
        }
        if (!lstrcmpiA(p+1, "/fprt") || !lstrcmpiA(p+1, "/fprtsw")) {
            fprt = fptex = TRUE;
            software = !lstrcmpiA(p+1, "/fprtsw");
        }
        if (!lstrcmpiA(p+1, "/viewport") || !lstrcmpiA(p+1, "/viewportsw")) {
            viewport_test = TRUE;
            software = !lstrcmpiA(p+1, "/viewportsw");
        }
        if (!lstrcmpiA(p+1, "/bumpmip") || !lstrcmpiA(p+1, "/bumpmipsw")) {
            bumpmip = TRUE;
            software = !lstrcmpiA(p+1, "/bumpmipsw");
        }
        if (!lstrcmpiA(p+1, "/sprite") || !lstrcmpiA(p+1, "/spritesw")) {
            sprites = TRUE;
            software = !lstrcmpiA(p+1, "/spritesw");
        }
        if (!lstrcmpiA(p+1, "/psmip") || !lstrcmpiA(p+1, "/psmipsw")) {
            psmip = ps13 = TRUE;
            software = !lstrcmpiA(p+1, "/psmipsw");
        }
        if (!lstrcmpiA(p+1, "/fixeduv") || !lstrcmpiA(p+1, "/fixeduvsw")) {
            fixed_units = 8;
            fixed_uv = TRUE;
            software = !lstrcmpiA(p+1, "/fixeduvsw");
        }
        if (!lstrcmpiA(p+1, "/fixed8") || !lstrcmpiA(p+1, "/fixed8sw") ||
            !lstrcmpiA(p+1, "/fixed6") || !lstrcmpiA(p+1, "/fixed6sw")) {
            fixed_units = !lstrcmpiA(p+1, "/fixed6") || !lstrcmpiA(p+1, "/fixed6sw") ? 6 : 8;
            software = !lstrcmpiA(p+1, "/fixed8sw") || !lstrcmpiA(p+1, "/fixed6sw");
        }
        if (!lstrcmpiA(p+1, "/wrap3") || !lstrcmpiA(p+1, "/wrap3sw") ||
            !lstrcmpiA(p+1, "/wrap3fallback") || !lstrcmpiA(p+1, "/wrap3fallbacksw")) {
            wrap_test = wrap_sm3 = ps20 = TRUE;
            wrap_fallback = !lstrcmpiA(p+1, "/wrap3fallback") || !lstrcmpiA(p+1, "/wrap3fallbacksw");
            software = !lstrcmpiA(p+1, "/wrap3sw") || !lstrcmpiA(p+1, "/wrap3fallbacksw");
        }
        if (!lstrcmpiA(p+1, "/wrap") || !lstrcmpiA(p+1, "/wrapsw") ||
            !lstrcmpiA(p+1, "/wrapfallback") || !lstrcmpiA(p+1, "/wrapfallbacksw")) {
            wrap_test = ps20 = TRUE;
            wrap_fallback = !lstrcmpiA(p+1, "/wrapfallback") || !lstrcmpiA(p+1, "/wrapfallbacksw");
            software = !lstrcmpiA(p+1, "/wrapsw") || !lstrcmpiA(p+1, "/wrapfallbacksw");
        }
        if (!lstrcmpiA(p+1, "/volaniso") || !lstrcmpiA(p+1, "/volanisosw") ||
            !lstrcmpiA(p+1, "/volfallback") || !lstrcmpiA(p+1, "/volfallbacksw")) {
            volaniso = volumes = aniso = sampler_lod = ps20 = TRUE;
            volfallback = !lstrcmpiA(p+1, "/volfallback") || !lstrcmpiA(p+1, "/volfallbacksw");
            software = !lstrcmpiA(p+1, "/volanisosw") || !lstrcmpiA(p+1, "/volfallbacksw");
        }
        if (!lstrcmpiA(p+1, "/noautosign") || !lstrcmpiA(p+1, "/noautosignsw")) {
            no_auto_signed = packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/noautosignsw");
        }
        if (!lstrcmpiA(p+1, "/autosign") || !lstrcmpiA(p+1, "/autosignsw")) {
            auto_signed = packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/autosignsw");
        }
        if (!lstrcmpiA(p+1, "/noautofp") || !lstrcmpiA(p+1, "/noautofpsw")) {
            no_auto_float = packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/noautofpsw");
        }
        if (!lstrcmpiA(p+1, "/autofp") || !lstrcmpiA(p+1, "/autofpsw")) {
            auto_float = packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/autofpsw");
        }
        if (!lstrcmpiA(p+1, "/noautowide") || !lstrcmpiA(p+1, "/noautowidesw")) {
            no_auto_unorm = packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/noautowidesw");
        }
        if (!lstrcmpiA(p+1, "/autowide") || !lstrcmpiA(p+1, "/autowidesw")) {
            auto_unorm = packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/autowidesw");
        }
        if (!lstrcmpiA(p+1, "/noautoch") || !lstrcmpiA(p+1, "/noautochsw")) {
            no_auto_channels = packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/noautochsw");
        }
        if (!lstrcmpiA(p+1, "/autoch") || !lstrcmpiA(p+1, "/autochsw")) {
            auto_channels = packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/autochsw");
        }
        if (!lstrcmpiA(p+1, "/auto16") || !lstrcmpiA(p+1, "/auto16sw")) {
            packed_mips = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/auto16sw");
        }
        if (!lstrcmpiA(p+1, "/cubeaniso") || !lstrcmpiA(p+1, "/cubeanisosw")) {
            cubeaniso = aniso = sampler_lod = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/cubeanisosw");
        }
        if (!lstrcmpiA(p+1, "/cubenpot") || !lstrcmpiA(p+1, "/cubenpotsw")) {
            cubenpot = autogen = TRUE;
            software = !lstrcmpiA(p+1, "/cubenpotsw");
        }
        if (!lstrcmpiA(p+1, "/volnpot") || !lstrcmpiA(p+1, "/volnpotsw")) {
            volnpot = volumes = volume_formats = ps20 = TRUE;
            software = !lstrcmpiA(p+1, "/volnpotsw");
        }
        if (!lstrcmpiA(p+1, "/yuv") || !lstrcmpiA(p+1, "/yuvsw")) {
            yuv_test = TRUE;
            software = !lstrcmpiA(p+1, "/yuvsw");
        }
        if (!lstrcmpiA(p+1, "/srgbtex") || !lstrcmpiA(p+1, "/srgbtexsw")) {
            linear_textures = ps20 = TRUE;
            software = !lstrcmpiA(p+1, "/srgbtexsw");
        }
        if (!lstrcmpiA(p+1, "/rgbpair") || !lstrcmpiA(p+1, "/rgbpairsw")) {
            rgb_pair = ps20 = TRUE;
            software = !lstrcmpiA(p+1, "/rgbpairsw");
        }
        if (!lstrcmpiA(p+1, "/yuvtex") || !lstrcmpiA(p+1, "/yuvtexsw")) {
            video_texture = ps20 = TRUE;
            software = !lstrcmpiA(p+1, "/yuvtexsw");
        }
        if (!lstrcmpiA(p+1, "/p8") || !lstrcmpiA(p+1, "/p8sw")) {
            p8_test = ps20 = TRUE;
            software = !lstrcmpiA(p+1, "/p8sw");
        }
        if (!lstrcmpiA(p+1, "/cx") || !lstrcmpiA(p+1, "/cxsw")) {
            cxv8u8 = ps20 = TRUE;
            software = !lstrcmpiA(p+1, "/cxsw");
        }
        if (!lstrcmpiA(p+1, "/snorm") || !lstrcmpiA(p+1, "/snormsw")) {
            snorm = ps20 = TRUE;
            software = !lstrcmpiA(p+1, "/snormsw");
        }
        if (!lstrcmpiA(p+1, "/unorm") || !lstrcmpiA(p+1, "/unormsw")) {
            unorm = ps20 = TRUE;
            software = !lstrcmpiA(p+1, "/unormsw");
        }
        if (!lstrcmpiA(p+1, "/fptex") || !lstrcmpiA(p+1, "/fptexsw")) {
            fptex = TRUE;
            software = !lstrcmpiA(p+1, "/fptexsw");
        }
        if (!lstrcmpiA(p+1, "/centroid") || !lstrcmpiA(p+1, "/centroidsw")) {
            resolve_test = resolve_argb = centroid_test = TRUE;
            software = !lstrcmpiA(p+1, "/centroidsw");
        }
        if (!lstrcmpiA(p+1, "/resolve") || !lstrcmpiA(p+1, "/resolvesw")) {
            resolve_test = TRUE;
            software = !lstrcmpiA(p+1, "/resolvesw");
        }
        if (!lstrcmpiA(p+1, "/resolvealpha") || !lstrcmpiA(p+1, "/resolvealphasw")) {
            resolve_test = resolve_argb = TRUE;
            software = !lstrcmpiA(p+1, "/resolvealphasw");
        }
        if (!lstrcmpiA(p+1, "/modes") || !lstrcmpiA(p+1, "/modessw")) {
            modes_test = sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/modessw");
        }
        if (!lstrcmpiA(p+1, "/chain") || !lstrcmpiA(p+1, "/chainsw")) {
            chain_test = sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/chainsw");
        }
        if (!lstrcmpiA(p+1, "/aa9") || !lstrcmpiA(p+1, "/aa9sw") ||
            !lstrcmpiA(p+1, "/aa9legacy") || !lstrcmpiA(p+1, "/aa9legacysw")) {
            aa_nine = sample_test = TRUE;
            aa_legacy9 = !lstrcmpiA(p+1, "/aa9legacy") || !lstrcmpiA(p+1, "/aa9legacysw");
            software = !lstrcmpiA(p+1, "/aa9sw") || !lstrcmpiA(p+1, "/aa9legacysw");
        }
        if (!lstrcmpiA(p+1, "/aas4") || !lstrcmpiA(p+1, "/aas4sw")) {
            aa_stencil = 15;
            sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/aas4sw");
        }
        if (!lstrcmpiA(p+1, "/aas1") || !lstrcmpiA(p+1, "/aas1sw")) {
            aa_stencil = 1;
            sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/aas1sw");
        }
        if (!lstrcmpiA(p+1, "/aax8") || !lstrcmpiA(p+1, "/aax8sw")) {
            aa_d24x8 = sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/aax8sw");
        }
        if (!lstrcmpiA(p+1, "/aatex") || !lstrcmpiA(p+1, "/aatexsw")) {
            aa_textures = sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/aatexsw");
        }
        if (!lstrcmpiA(p+1, "/aa") || !lstrcmpiA(p+1, "/aasw")) {
            sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/aasw");
        }
        if (!lstrcmpiA(p+1, "/aawin") || !lstrcmpiA(p+1, "/aawinsw")) {
            aa_windowed = sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/aawinsw");
        }
        if (!lstrcmpiA(p+1, "/aargb") || !lstrcmpiA(p+1, "/aargbsw")) {
            aa_argb = aa_windowed = sample_test = TRUE;
            software = !lstrcmpiA(p+1, "/aargbsw");
        }
        if (!lstrcmpiA(p+1, "/lineaa") || !lstrcmpiA(p+1, "/lineaasw")) {
            smooth_line_test = line_test = TRUE;
            software = !lstrcmpiA(p+1, "/lineaasw");
        }
        if (!lstrcmpiA(p+1, "/polygon") || !lstrcmpiA(p+1, "/polygonsw")) {
            polygon_test = line_test = TRUE;
            software = !lstrcmpiA(p+1, "/polygonsw");
        }
        if (!lstrcmpiA(p+1, "/lines") || !lstrcmpiA(p+1, "/linessw")) {
            line_test = TRUE;
            software = !lstrcmpiA(p+1, "/linessw");
        }
        if (!lstrcmpiA(p+1, "/fog") || !lstrcmpiA(p+1, "/fogsw")) {
            pixel_fog_test = TRUE;
            software = !lstrcmpiA(p+1, "/fogsw");
        }
        zcopy_s1 = !lstrcmpiA(p+1, "/zcopy1") || !lstrcmpiA(p+1, "/zcopy1sw");
        zcopy_nine = !lstrcmpiA(p+1, "/zcopy9") || !lstrcmpiA(p+1, "/zcopy9sw");
        zcopy_24f = !lstrcmpiA(p+1, "/zcopy24f") || !lstrcmpiA(p+1, "/zcopy24fsw");
        zcopy_32 = !lstrcmpiA(p+1, "/zcopy32") || !lstrcmpiA(p+1, "/zcopy32sw");
        if (!lstrcmpiA(p+1, "/nod32") || !lstrcmpiA(p+1, "/nod32sw")) {
            no_d32 = depth24 = TRUE;
            software = !lstrcmpiA(p+1, "/nod32sw");
        }
        if (zcopy_s1 || zcopy_nine || zcopy_24f || zcopy_32 ||
            !lstrcmpiA(p+1, "/zcopy") || !lstrcmpiA(p+1, "/zcopysw")) {
            zcopy_test = TRUE;
            software = !lstrcmpiA(p+1, "/zcopysw") || !lstrcmpiA(p+1, "/zcopy1sw") ||
                       !lstrcmpiA(p+1, "/zcopy9sw") || !lstrcmpiA(p+1, "/zcopy24fsw") ||
                       !lstrcmpiA(p+1, "/zcopy32sw");
        }
        if (!lstrcmpiA(p+1, "/texcopy") || !lstrcmpiA(p+1, "/texcopysw")) {
            texcopy_test = TRUE;
            software = !lstrcmpiA(p+1, "/texcopysw");
        }
        if (!lstrcmpiA(p+1, "/heap") || !lstrcmpiA(p+1, "/heapsw")) {
            heap_test = TRUE;
            software = !lstrcmpiA(p+1, "/heapsw");
        }
        if (!lstrcmpiA(p+1, "/pairaa") || !lstrcmpiA(p+1, "/pairaasw")) {
            pairaa_test = TRUE;
            software = !lstrcmpiA(p+1, "/pairaasw");
        }
        if (!lstrcmpiA(p+1, "/pair565") || !lstrcmpiA(p+1, "/pair565sw")) {
            pair565_test = TRUE;
            software = !lstrcmpiA(p+1, "/pair565sw");
        }
        if (!lstrcmpiA(p+1, "/shadow") || !lstrcmpiA(p+1, "/shadowsw")) {
            shadow_test = TRUE;
            software = !lstrcmpiA(p+1, "/shadowsw");
        }
        if (!lstrcmpiA(p+1, "/pcf") || !lstrcmpiA(p+1, "/pcfsw")) {
            pcf_test = TRUE;
            software = !lstrcmpiA(p+1, "/pcfsw");
        }
        if (!lstrcmpiA(p+1, "/pcfpacked") || !lstrcmpiA(p+1, "/pcfpackedsw") ||
            !lstrcmpiA(p+1, "/nopcfpacked") || !lstrcmpiA(p+1, "/nopcfpackedsw")) {
            pcf_test = TRUE;
            pcf_fallback = !lstrcmpiA(p+1, "/nopcfpacked") || !lstrcmpiA(p+1, "/nopcfpackedsw");
            pcf_packed = !pcf_fallback;
            software = !lstrcmpiA(p+1, "/pcfpackedsw") || !lstrcmpiA(p+1, "/nopcfpackedsw");
        }
        if (!lstrcmpiA(p+1, "/pcf32f") || !lstrcmpiA(p+1, "/pcf32fsw") ||
            !lstrcmpiA(p+1, "/nopcf32f") || !lstrcmpiA(p+1, "/nopcf32fsw")) {
            pcf_test = TRUE;
            no_pcf_float = !lstrcmpiA(p+1, "/nopcf32f") || !lstrcmpiA(p+1, "/nopcf32fsw");
            pcf_float = !no_pcf_float;
            software = !lstrcmpiA(p+1, "/pcf32fsw") || !lstrcmpiA(p+1, "/nopcf32fsw");
        }
        if (!lstrcmpiA(p+1, "/pcf32") || !lstrcmpiA(p+1, "/pcf32sw") ||
            !lstrcmpiA(p+1, "/nopcf32") || !lstrcmpiA(p+1, "/nopcf32sw")) {
            pcf_test = TRUE;
            no_pcf_32 = !lstrcmpiA(p+1, "/nopcf32") || !lstrcmpiA(p+1, "/nopcf32sw");
            pcf_32 = !no_pcf_32;
            software = !lstrcmpiA(p+1, "/pcf32sw") || !lstrcmpiA(p+1, "/nopcf32sw");
        }
        if (!lstrcmpiA(p+1, "/pcf24f") || !lstrcmpiA(p+1, "/pcf24fsw") ||
            !lstrcmpiA(p+1, "/nopcf24f") || !lstrcmpiA(p+1, "/nopcf24fsw")) {
            pcf_test = TRUE;
            no_pcf_24f = !lstrcmpiA(p+1, "/nopcf24f") || !lstrcmpiA(p+1, "/nopcf24fsw");
            pcf_24f = !no_pcf_24f;
            software = !lstrcmpiA(p+1, "/pcf24fsw") || !lstrcmpiA(p+1, "/nopcf24fsw");
        }
        if (!lstrcmpiA(p+1, "/pcfvs") || !lstrcmpiA(p+1, "/pcfvssw")) {
            pcf_test = pcf_vs_test = TRUE;
            software = !lstrcmpiA(p+1, "/pcfvssw");
        }
        if (!lstrcmpiA(p+1, "/square") || !lstrcmpiA(p+1, "/squaresw")) {
            square_test = TRUE;
            software = !lstrcmpiA(p+1, "/squaresw");
        }
        if (!lstrcmpiA(p+1, "/rtmip") || !lstrcmpiA(p+1, "/rtmipsw")) {
            rtmip_test = TRUE;
            software = !lstrcmpiA(p+1, "/rtmipsw");
        }
        if (!lstrcmpiA(p+1, "/d32f") || !lstrcmpiA(p+1, "/d32fsw") ||
            !lstrcmpiA(p+1, "/nod32f") || !lstrcmpiA(p+1, "/nod32fsw")) {
            no_d32f = !lstrcmpiA(p+1, "/nod32f") || !lstrcmpiA(p+1, "/nod32fsw");
            d32f = !no_d32f;
            lockz = no_d32f;
            software = !lstrcmpiA(p+1, "/d32fsw") || !lstrcmpiA(p+1, "/nod32fsw");
        }
        if (!lstrcmpiA(p+1, "/noaa24f") || !lstrcmpiA(p+1, "/noaa24fsw")) {
            d24fs8 = no_aa24f = TRUE;
            software = !lstrcmpiA(p+1, "/noaa24fsw");
        }
        if (!lstrcmpiA(p+1, "/d24fs8") || !lstrcmpiA(p+1, "/d24fs8sw") ||
            !lstrcmpiA(p+1, "/nod24fs8") || !lstrcmpiA(p+1, "/nod24fs8sw")) {
            no_d24fs8 = !lstrcmpiA(p+1, "/nod24fs8") || !lstrcmpiA(p+1, "/nod24fs8sw");
            d24fs8 = !no_d24fs8;
            depth24 = no_d24fs8;
            software = !lstrcmpiA(p+1, "/d24fs8sw") || !lstrcmpiA(p+1, "/nod24fs8sw");
        }
        if (!lstrcmpiA(p+1, "/lockz") || !lstrcmpiA(p+1, "/lockzsw")) {
            lockz = TRUE;
            software = !lstrcmpiA(p+1, "/lockzsw");
        }
        if (!lstrcmpiA(p+1, "/premod") || !lstrcmpiA(p+1, "/premodsw")) {
            premod_test = TRUE;
            software = !lstrcmpiA(p+1, "/premodsw");
        }
        if (!lstrcmpiA(p+1, "/texargs") || !lstrcmpiA(p+1, "/texargssw")) {
            texargs_test = TRUE;
            software = !lstrcmpiA(p+1, "/texargssw");
        }
        if (!lstrcmpiA(p+1, "/texblend") || !lstrcmpiA(p+1, "/texblendsw")) {
            texblend_test = TRUE;
            software = !lstrcmpiA(p+1, "/texblendsw");
        }
        if (!lstrcmpiA(p+1, "/tween") || !lstrcmpiA(p+1, "/tweensw")) {
            tween_test = TRUE;
            software = !lstrcmpiA(p+1, "/tweensw");
        }
        if (!lstrcmpiA(p+1, "/palette") || !lstrcmpiA(p+1, "/palettesw")) {
            palette_test = TRUE;
            software = !lstrcmpiA(p+1, "/palettesw");
        }
        if (!lstrcmpiA(p+1, "/d24x8") || !lstrcmpiA(p+1, "/d24x8sw")) {
            depth24 = TRUE;
            software = !lstrcmpiA(p+1, "/d24x8sw");
        }
        // DDI 8 also supports scanout. Exercise it on the 24 base
        // frames without requiring the entire DDI 9 shader sequence.
        if (!lstrcmpiA(p+1, "/raster") || !lstrcmpiA(p+1, "/rastersw")) {
            scanout = TRUE;
            software = !lstrcmpiA(p+1, "/rastersw");
        }
        for (unsigned i = 0; i < sizeof probes / sizeof probes[0]; ++i) {
            BOOL sw = !lstrcmpiA(p+1, probes[i].sw);
            if (probes[i].enabled == &ps14 &&
                (!lstrcmpiA(p+1, "/ps14c7") || !lstrcmpiA(p+1, "/ps14c7sw"))) {
                unused_c7 = TRUE;
                sw = !lstrcmpiA(p+1, "/ps14c7sw");
            } else if (probes[i].enabled == &two_sided &&
                (!lstrcmpiA(p+1, "/d24x4s4") || !lstrcmpiA(p+1, "/d24x4s4sw"))) {
                // Run the two-sided sequence with narrower stencil arithmetic.
                stencil4 = TRUE;
                sw = !lstrcmpiA(p+1, "/d24x4s4sw");
            } else if (probes[i].enabled == &two_sided &&
                (!lstrcmpiA(p+1, "/d15s1") || !lstrcmpiA(p+1, "/d15s1sw") ||
                 !lstrcmpiA(p+1, "/nod15s1") || !lstrcmpiA(p+1, "/nod15s1sw"))) {
                no_s1 = !lstrcmpiA(p+1, "/nod15s1") || !lstrcmpiA(p+1, "/nod15s1sw");
                stencil1 = !no_s1;
                sw = !lstrcmpiA(p+1, "/d15s1sw") || !lstrcmpiA(p+1, "/nod15s1sw");
            } else if (!sw && lstrcmpiA(p+1, probes[i].hw)) continue;
            software = sw;
            for (unsigned j = 0; j <= i; ++j) *probes[j].enabled = TRUE;
            break;
        }
    }
    operation = "Direct3D 9 runtime";
    hr = D3DERR_NOTAVAILABLE;
    BOOL ok = api && run(api);
    release_volumes();
    release_blocks();
    release_shared();
    release_instances();
    for (int i = 0; i < 2; ++i) if (instance_shader[i]) IDirect3DVertexShader9_Release(instance_shader[i]);
    if (instance_layout) IDirect3DVertexDeclaration9_Release(instance_layout);
    if (vs30_decl) IDirect3DVertexDeclaration9_Release(vs30_decl);
    for (unsigned i = 0; i < 4; ++i) if (vs30_shader[i]) IDirect3DVertexShader9_Release(vs30_shader[i]);
    if (vs30_image) IDirect3DTexture9_Release(vs30_image);
    if (vs30_copy) IDirect3DPixelShader9_Release(vs30_copy);
    fp_release();
    for (unsigned i = 0; i < 6; ++i) if (fp_reader[i]) IDirect3DPixelShader9_Release(fp_reader[i]);
    release_fp_targets();
    for (unsigned i = 0; i < 2; ++i) if (fp_vs[i]) IDirect3DVertexShader9_Release(fp_vs[i]);
    release_hlsl();
    release_centroid();
    if (ps30_vertex) IDirect3DVertexShader9_Release(ps30_vertex);
    if (sprite_vertex) IDirect3DVertexShader9_Release(sprite_vertex);
    if (ps30_image) IDirect3DTexture9_Release(ps30_image);
    for (unsigned i = 0; i < 10; ++i) if (ps30_code[i]) IDirect3DPixelShader9_Release(ps30_code[i]);
    if (shared_vs) IDirect3DVertexShader9_Release(shared_vs);
    for (unsigned k = 0; k < 4; ++k)
        if (shared_layout[k]) IDirect3DVertexDeclaration9_Release(shared_layout[k]);
    for (unsigned k = 0; k < 3; ++k) if (varying_vs[k]) IDirect3DVertexShader9_Release(varying_vs[k]);
    release_autogen();
    if (managed_volume) IDirect3DVolumeTexture9_Release(managed_volume);
    if (volume_shader) IDirect3DPixelShader9_Release(volume_shader);
    release_mrt();
    release_visibility();
    release_stamps();
    release_events();
    release_surfaces();
    shadow_release();
    if (rtmip_cube) IDirect3DCubeTexture9_Release(rtmip_cube);
    if (back) IDirect3DSurface9_Release(back);
    if (ps) IDirect3DPixelShader9_Release(ps);
    release_dependent();
    if (depth_ps) IDirect3DPixelShader9_Release(depth_ps);
    if (project_ps) IDirect3DPixelShader9_Release(project_ps);
    if (matrix_ps) IDirect3DPixelShader9_Release(matrix_ps);
    if (depth14) IDirect3DPixelShader9_Release(depth14);
    if (color14) IDirect3DPixelShader9_Release(color14);
    for (unsigned k = 0; k < 4; ++k) if (dynamic_ps[k]) IDirect3DPixelShader9_Release(dynamic_ps[k]);
    for (unsigned k = 0; k < 3; ++k) if (flow_ps[k]) IDirect3DPixelShader9_Release(flow_ps[k]);
    if (ps2a_mips) IDirect3DTexture9_Release(ps2a_mips);
    for (unsigned k = 0; k < 4; ++k) if (shaders2a[k]) IDirect3DPixelShader9_Release(shaders2a[k]);
    for (unsigned k = 0; k < 3; ++k) if (shaders2b[k]) IDirect3DPixelShader9_Release(shaders2b[k]);
    for (unsigned i = 0; i < 4; ++i) if (rgb_readers[i]) IDirect3DPixelShader9_Release(rgb_readers[i]);
    for (unsigned i = 0; i < 2; ++i) if (p8_reader[i]) IDirect3DPixelShader9_Release(p8_reader[i]);
    if (depth20) IDirect3DPixelShader9_Release(depth20);
    if (lookup20) IDirect3DPixelShader9_Release(lookup20);
    if (vs) IDirect3DVertexShader9_Release(vs);
    if (vertex20) IDirect3DVertexShader9_Release(vertex20);
    if (clip_vs) IDirect3DVertexShader9_Release(clip_vs);
    if (clip_ps) IDirect3DPixelShader9_Release(clip_ps);
    for (unsigned i = 0; i < 2; ++i) if (formats_vs[i]) IDirect3DVertexShader9_Release(formats_vs[i]);
    if (odd_texture) IDirect3DTexture9_Release(odd_texture);
    if (even_texture) IDirect3DTexture9_Release(even_texture);
    if (fog_decl) IDirect3DVertexDeclaration9_Release(fog_decl);
    if (fog_vs) IDirect3DVertexShader9_Release(fog_vs);
    if (fog_ps) IDirect3DPixelShader9_Release(fog_ps);
    if (pair_ps) IDirect3DPixelShader9_Release(pair_ps);
    if (mesh_vs) IDirect3DVertexShader9_Release(mesh_vs);
    for (unsigned i = 0; i < 2; ++i) if (mesh_ps[i]) IDirect3DPixelShader9_Release(mesh_ps[i]);
    for (unsigned i = 0; i < fixed_units; ++i) if (fixed_image[i]) IDirect3DTexture9_Release(fixed_image[i]);
    if (texture) IDirect3DTexture9_Release(texture);
    if (dev) IDirect3DDevice9_Release(dev);
    if (api) IDirect3D9_Release(api);
    if (window && GetForegroundWindow() == window) SetCursor(LoadCursorA(NULL, IDC_ARROW));
    if (window) DestroyWindow(window);
    if (mod) FreeLibrary(mod);
    if (heap_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "128 and 160 MiB, dynamic textures, %s T&L, 5 resets", frames, samples,
        software ? "software" : "hardware");
    else if (pairaa_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "R5G6B5 samples, D16/D24S8/D24X8, %s T&L, 5 resets", frames, samples, software ? "software" : "hardware");
    else if (pair565_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "R5G6B5 and D24X8 textures, %s T&L, 5 resets", frames, samples, software ? "software" : "hardware");
    else if (shadow_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "R32F shadow maps, %s T&L, 5 resets", frames, samples, software ? "software" : "hardware");
    else if (pcf_vs_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "VS3 projected shadows, %s T&L, 5 resets", frames, samples, software ? "software" : "hardware");
    else if (pcf_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "%s PCF, %s T&L, 5 resets", frames, samples,
        pcf_32 ? "D32" : pcf_24f ? "D24FS8" : pcf_float ? "D32F" : pcf_packed ? "D15S1/D24X4S4" :
        pcf_fallback || no_pcf_float || no_pcf_24f || no_pcf_32 ? "D16/D24 fallback" : "D16/D24",
        software ? "software" : "hardware");
    else if (square_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "1024 x 1024, D16 and D24S8, %s T&L, 5 resets", frames, samples,
        software ? "software" : "hardware");
    else if (rtmip_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, 126 mip targets, %u matching pixels\r\n"
        "Texture and cube targets, %s T&L, 5 resets", frames, samples,
        software ? "software" : "hardware");
    else if (texcopy_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, 468 texture copies, %u matching pixels\r\n"
        "Texture, dynamic and cube mips, %s T&L, 5 resets", frames, samples,
        software ? "software" : "hardware");
    else if (zcopy_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u MS copies, %u matching pixels\r\n"
        "%s, %s T&L, 5 resets", frames, zcopy_24f || zcopy_32 ? 36u : zcopy_nine ? 60u : zcopy_s1 ? 12u : 48u, samples,
        zcopy_32 ? "2x/4x/9x D32" : zcopy_24f ? "2x/4x/9x D24FS8" :
        zcopy_nine ? "9x D16, D15S1, D24X8, D24S8, D24X4S4" :
        zcopy_s1 ? "D15S1" : "D16 lock, D16, D24X8, D24S8, D24X4S4",
        software ? "software" : "hardware");
    else if (resolve_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u offscreen resolves, %u matching pixels\r\n"
                                        "2x and 4x, 16 and 32 bit, ColorFill and StretchRect%s",
                                        aa_frames, samples, centroid_test ? ", ARGB, centroid PS2/3" : resolve_argb ? ", ARGB" : "");
    else if (sample_test || resolve_test) aa_message(message, 9, ok);
    else if (mrt_gamma && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "4 sRGB and R32F slots, 96 readbacks, %s T&L, 5 resets", frames, samples, software ? "software" : "hardware");
    else if (unorm_rt && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "4 UNORM targets, 24 stretches, %s T&L, 5 resets", frames, samples, software ? "software" : "hardware");
    else if (xrgb_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "54 XRGB and ARGB copies, %s T&L, 5 resets", frames, samples, software ? "software" : "hardware");
    else if (index32_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "%s up to 262143, list, strip, fan, %s T&L, 5 resets", frames, samples,
        index32_up ? "32-bit UP indices" : "32-bit indices",
        software ? "software" : "hardware");
    else if (timestamp_test && ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
        "64-bit timestamps, event, 1 GHz, %s T&L, 5 resets", frames, samples,
        software ? "software" : "hardware");
    else if (ok) wsprintfA(message, "Direct3D 9 HAL - %u frames, %u matching pixels\r\n"
                      "640 x 480, 800 x 600, 1024 x 768 / 16 and 32 bit\r\n"
                      "%s, %s T&L, %s + %s, 5 device resets%s",
                      frames + viewport_frames, samples + viewport_samples,
                      d24fs8 ? "D24FS8" : d32f ? "D32F lock" : depth24 ? "D24X8" : lockz ? "D16 lock" :
                      stencil1 ? "D15S1" :
                      stencil4 ? "D24X4S4" : stencil ? "D24S8" : "D16",
                      software ? "software" : "hardware",
                      wrap_sm3 ? "vs_3_0 TEXCOORD8-15" : vs30 || fptex || norm_vs ? "vs_3_0 vertex lookup" : instances ? (software ? "vs_2/3 SW instances" : "vs_2_x instances") : shared ? "vs_2_x shared inputs" : vs2x ? "vs_1_1 to vs_2_x" : vs20 ? "vs_1_1 and vs_2_0" : "vs_1_1",
                      wrap_sm3 ? "ps_3_0 v9.x and v2.w" : vs30 || fptex || norm_vs ? "ps_1_1 to ps_3_0" : psdynamic ? "ps_1_1 to ps_2_x varying" : psflow ? "ps_1_1 to ps_2_x static" : ps2a ? "ps_1_1 to ps_2_a/b" : ps2b ? "ps_1_1 to ps_2_b" : ps20 ? "ps_1_1 to ps_2_0" : ps14 ? "ps_1_1 to ps_1_4" :
                      ps13 ? "ps_1_1 to ps_1_3" : "ps_1_1",
                      viewport_test ? "\r\nViewport, scissor and depth range after Present" :
                      premod_test ? "\r\nPREMODULATE, 98304 samples" :
                      texargs_test ? (stage_constants ? "\r\nTexture args + constants, 98304 samples" :
                                         "\r\nTexture args, 98304 samples") :
                      texblend_test ? "\r\nTexture blend, 98304 samples" :
                      tween_test && software ? "\r\nTween, 294912 samples, SW full layout" :
                      tween_test ? "\r\nVertex tween, 294912 samples" :
                      palette_test && software ? "\r\nMatrix palette, 98304 samples, SW zero uses world 0" :
                      palette_test ? "\r\nMatrix palette, 98304 samples" :
                      depth24 ? "\r\nD24X8 precision, partial clear, 24576 samples" :
                      smooth_line_test ? "\r\nSmooth lines, alpha, Z, PS, 49152 samples" :
                      polygon_test ? "\r\nWireframe, points, solid, VFACE, 49152 samples" :
                      line_test ? "\r\nLine lists, strips and Z, 49152 samples" :
                      pixel_fog_test ? "\r\nZ/W pixel fog, 49152 samples" :
                      fpmrt ? "\r\nMixed FP16 and FP32 render targets and write masks" :
                      fprt ? "\r\nFP16 and FP32 render targets and texture sampling" :
                      bumpmip ? "\r\nBump mips in 2, 3, 4 and 6 stages, add and cancel" :
                      sprites ? "\r\n24,576 point sprites, fixed and per-vertex size, Z overlap" :
                      psmip ? "\r\nDependent mips, TEXM3x2, TEXM3x3 and TEXREG2RGB" :
                      wrap_fallback ? "\r\nOrdinary interpolation on an older host" :
                      wrap_sm3 ? "\r\nWRAP8 through WRAP15, 393216 samples" :
                      wrap_test ? "\r\nWRAP0, WRAP1, WRAP7, 393216 samples" :
                      volfallback ? "\r\nVolume linear fallback on a pre-anisotropy host" :
                      volaniso ? "\r\nVolume anisotropy 1x-16x and oblique UVW" :
                      no_auto_signed ? "\r\nEight signed formats report NOAUTOGEN, RGB16 mip chains verified" :
                      auto_signed ? "\r\nSigned vectors, generated 2D and cube levels, RGB and alpha" :
                      no_auto_float ? "\r\nSix float formats report NOAUTOGEN, RGB16 mip chains verified" :
                      auto_float ? "\r\nFP16/FP32, generated 2D and cube levels, RGB and alpha" :
                      no_auto_unorm ? "\r\nFour UNORM formats report NOAUTOGEN, RGB16 mip chains verified" :
                      auto_unorm ? "\r\n10/16-bit UNORM, generated 2D and cube levels, RGB and alpha" :
                      no_auto_channels ? "\r\nTen formats report NOAUTOGEN, four RGB16 mip chains verified" :
                      auto_channels ? "\r\nTen channel formats, generated 2D and cube levels, RGB and alpha" :
                      packed_mips ? "\r\nFour 16-bit formats, generated 2D and cube levels, RGB and alpha" :
                      cubeaniso ? "\r\nCube anisotropy 1x-16x, mip bias and generation" :
                      cubenpot ? "\r\n13x13 cubes, generated mips and 12x12 DXT1-5 updates" :
                      volnpot ? "\r\n11x7x19 and 12x20x9 volumes, odd edges and DXT blocks" :
                      yuv_test ? "\r\nYUY2/UYVY to RGB and ARGB, point and linear" :
                      linear_textures ? "\r\n17 sRGB formats, fixed, alpha and filtered PS2" :
                      rgb_pair ? "\r\nRGBG/GRGB, fixed, PS 1.1 to 3.0, linear and final mip" :
                      video_texture ? "\r\nYUY2/UYVY textures, point, linear, mips, rectangles and PS2" :
                       p8_test ? "\r\nP8/A8P8, palette switches, updates, alpha, filtering, mips and PS2" :
                      bump_volume ? "\r\n5 signed UV volumes, point and linear Z, pixel and vertex reads" :
                      bump_cube ? "\r\n5 signed UV cube formats, all faces, pixel and vertex reads" :
                      bump_vs ? "\r\n5 signed UV vertex textures, point and linear" :
                      channel_vs ? "\r\n10 channel vertex textures, point and linear" :
                      norm_vs ? "\r\n7 normalized vertex textures, point and linear" :
                      cxv8u8 ? "\r\nCxV8U8, signed UV, filtered normals, cube, volume and mips" :
                      snorm ? "\r\n10- and 16-bit SNORM, signs, alpha, cube, volume and mips" :
                      unorm ? "\r\n10- and 16-bit UNORM, low bits, cube, volume and mips" :
                      fptex ? "\r\nSigned UV, FP16 and FP32 texels, point and linear" :
                      hlsl ? "\r\nHLSL compiled on Windows, lighting and gradients" :
                      ps30 ? "\r\nSM3 linkage, pixel position, facing and LOD" :
                      vs30 ? "\r\nVertex sampler selection and mip levels" :
                      projection ? "\r\nProjected textures on stages 0, 1 and ps_1_3" :
                      wide_maps ? "\r\n4096 edge and 13 mip levels" :
                      scanout ? "\r\nScan lines, vertical blank and flip intervals OK" :
                      aniso ? (caps.MaxAnisotropy >= 16 ? "\r\n16x anisotropy" : "\r\n8x anisotropy") : "");
    else {
        int n = wsprintfA(message, "%s failed (%08lx)\r\n%u x %u / %u bit, %u frames, %u pixels\r\n"
                          "VS %04lx PS %04lx", operation, hr, width, height, bits, frames, samples,
                          caps.VertexShaderVersion & 65535, caps.PixelShaderVersion & 65535);
        if (bad_x || bad_y || expected != actual)
            wsprintfA(message + n, "\r\n(%u, %u) expected %06x, got %06x", bad_x, bad_y, expected, actual);
    }
    MessageBoxA(NULL, message, "NP2A-RS Direct3D 9", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    ExitProcess(ok ? 0 : 1);
}
