/* Full-screen and windowed D3D8/9 sample coverage. Read the front buffer
 * through the system runtime after each Present, never lock an MSAA
 * back buffer. No driver or host constants are used for the reference.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
static BOOL sample_test, aa_windowed, aa_argb, aa_textures, aa_d24x8;
#if DIRECT3D_VERSION >= 0x0900 || defined(RS8_DDI9)
static BOOL aa_nine, aa_legacy9;
static unsigned aa_stencil;
#else
enum { aa_stencil = 0, aa_nine = 0, aa_legacy9 = 0 };
#endif
static unsigned aa_frames, aa_count, aa_x, aa_y;
static ZSurface *aa_front;
static unsigned aa_left, aa_top, aa_width, aa_height;
enum { AA_W = 512, AA_H = 384 };
static DWORD aa_border[2 * (AA_W + AA_H + 2)];
#if DIRECT3D_VERSION >= 0x0900
static BOOL aa_check_alpha(BOOL fixed, unsigned pass);
#endif
typedef struct { float x, y, z, rhw; DWORD color; } AAVertex;

static BOOL aa_error(const char *name)
{
    operation = name;
    hr = E_FAIL;
    return FALSE;
}

static BOOL aa_caps(ZApi *api, D3DFORMAT format, unsigned type)
{
#if DIRECT3D_VERSION >= 0x0900
    DWORD levels = 0;
    TRY("AA format", api->lpVtbl->CheckDeviceMultiSampleType(api, 0, D3DDEVTYPE_HAL, format, aa_windowed, type, &levels));
    if (levels != (type == 1 ? 2u : 1u)) return aa_error("Quality levels");
#else
    TRY("AA format", api->lpVtbl->CheckDeviceMultiSampleType(api, 0, D3DDEVTYPE_HAL, format, aa_windowed, type));
#endif
    return TRUE;
}

static BOOL aa_draw(float x, float y, float z, DWORD color, BOOL triangle)
{
    // The open diagonal lies exactly on x+y=64 for a 64-pixel tile.
    // The pair and rotated grid cover half. Three taps of the 3x3
    // grid are inside, three outside and three on this excluded edge.
    x -= .5f;
    y -= .5f;
    // Clip both tips to the tile before submitting the fan. Otherwise
    // a sample in the first pixel of the next tile is still covered.
    float cut = triangle ? 1.f : 64.f;
    AAVertex v[5] = {{x,y,z,1,color},{x+64,y,z,1,color},{x+64,y+cut,z,1,color},
                     {x+cut,y+64,z,1,color},{x,y+64,z,1,color}};
    if (!triangle) v[3] = v[4];
    TRY("AA draw", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLEFAN, triangle ? 3 : 2, v, sizeof *v));
    return TRUE;
}

// Select the expected rounding explicitly, independently of the driver.
static unsigned aa_component(unsigned value, unsigned covered)
{
    unsigned sum = covered * value;
    if (aa_legacy9 && bits == 32) return sum / aa_count;
    return (sum + aa_count / 2) / aa_count;
}

static unsigned aa_rgb(unsigned x, unsigned y, BOOL fixed, unsigned pass)
{
    unsigned max = bits == 16 ? 31 : 255, green = bits == 16 ? 63 : 255;
    unsigned red = 0, g = 0, b = max;
    if (x < 64) {
        unsigned sum = x + (y & 63);
        if (sum < 64) {
            red = max;
            g = green;
        } else if (sum == 64 && y < 64) {
            red = aa_nine ? (max+1)/3 : (max+1)/2;
            g = aa_nine ? (green+1)/3 : (green+1)/2;
        }
    } else if (y < 64) {
        unsigned k = fixed ? aa_count : pass ? aa_count-1 : 1;
        red = aa_component(max, k);
        g = aa_component(green, aa_count-k);
        b = 0;
    } else if (aa_textures && (y < 80 || y >= 112)) {
        unsigned i=(x>=96) + 2u*(y>=112), col=x&31;
        // 32/3 pixels measured from the left pixel edge gives x=11
        // as the first covered pixel for the perspective ramp.
        if (i==1 ? col<=16 : i==3 ? col>=11 : col>=16) {
            red=max;
            g=green;
        }
    } else if (aa_textures && (x < 80 || x >= 112)) {
        if (x < 73 || x >= 121) {
            red=max;
            g=green;
        }
    } else if (x >= 80 && x < 112 && y >= 80 && y < 112) {
        red = software ? 0 : max;
        g = green;
        b = software ? max : 0;
    }
    return bits == 16 ? (red << 11) | (g << 5) | b : (red << 16) | (g << 8) | b;
}

// Sample one row/column just outside the client on each side. Compare
// only while stationary. Moving a window invalidates its previous area.
static BOOL aa_surround(const D3DLOCKED_RECT *r, BOOL before)
{
    unsigned used = 0, right = aa_left + aa_width, bottom = aa_top + aa_height;
    for (unsigned y = aa_top-1; y <= bottom; ++y) {
        const DWORD *row = (const DWORD *)((const BYTE *)r->pBits + y*r->Pitch);
        unsigned step = y == aa_top-1 || y == bottom ? 1 : aa_width+1;
        for (unsigned x = aa_left-1; x <= right; x += step) {
            DWORD pixel = row[x] & 0xffffff;
            if (before) aa_border[used] = pixel;
            else if (aa_border[used] != pixel) {
                aa_x = x;
                aa_y = y;
                expected = aa_border[used];
                actual = pixel;
                return FALSE;
            }
            ++used;
        }
    }
    return TRUE;
}

static BOOL aa_capture(void)
{
#if DIRECT3D_VERSION >= 0x0900
    TRY("Read AA front", dev->lpVtbl->GetFrontBufferData(dev, 0, aa_front));
#else
    TRY("Read AA front", dev->lpVtbl->GetFrontBuffer(dev, aa_front));
#endif
    return TRUE;
}

static BOOL aa_read(BOOL fixed, unsigned pass, BOOL before)
{
    if (!aa_capture()) return FALSE;
    D3DLOCKED_RECT r;
    TRY("Lock AA copy", aa_front->lpVtbl->LockRect(aa_front, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)width*4 && !(r.Pitch & 3) && (unsigned)r.Pitch <= 0x7fffffffu/height;
    if (ok && aa_windowed && !aa_surround(&r, before)) {
        aa_front->lpVtbl->UnlockRect(aa_front);
        return aa_error("AA window border");
    }
    for (aa_y = 0; ok && !before && aa_y < 128; ++aa_y) {
        const DWORD *row = (const DWORD *)((BYTE *)r.pBits + (aa_top+aa_y+32)*r.Pitch);
        for (aa_x = 0; aa_x < 128; ++aa_x) {
            DWORD rgb = row[aa_left+aa_x+32];
            actual = bits == 16 ? ((rgb>>8)&0xf800) | ((rgb>>5)&0x7e0) | ((rgb>>3)&31) : rgb & 0xffffff;
            expected = aa_rgb(aa_x, aa_y, fixed, pass);
            if (expected != actual) {
                aa_front->lpVtbl->UnlockRect(aa_front);
                return aa_error("AA resolve");
            }
            ++samples;
        }
    }
    TRY("Unlock AA copy", aa_front->lpVtbl->UnlockRect(aa_front));
    return ok || aa_error("AA pitch");
}

static BOOL aa_move(unsigned pass)
{
    aa_left = pass ? (width-aa_width)/2 + 9 : 63;
    aa_top = pass ? (height-aa_height)/2 + 5 : 43;
    if (aa_left + aa_width >= width || aa_top + aa_height >= height ||
        !MoveWindow(window, aa_left, aa_top, aa_width, aa_height, TRUE)) return aa_error("Move AA window");
    POINT origin = {0, 0};
    RECT box;
    if (!GetClientRect(window, &box) || !ClientToScreen(window, &origin) ||
        origin.x != (LONG)aa_left || origin.y != (LONG)aa_top ||
        box.right != (LONG)aa_width || box.bottom != (LONG)aa_height) return aa_error("AA client");
    return TRUE;
}

static BOOL aa_open(ZApi *api, D3DPRESENT_PARAMETERS *p)
{
    unsigned count = p->BackBufferCount;
    if (!dev) {
        DWORD vp = software ? D3DCREATE_SOFTWARE_VERTEXPROCESSING : D3DCREATE_HARDWARE_VERTEXPROCESSING;
        TRY("Create AA device", api->lpVtbl->CreateDevice(api, 0, D3DDEVTYPE_HAL, window, vp, p, &dev));
    } else TRY("Reset AA device", dev->lpVtbl->Reset(dev, p));
    if (p->BackBufferCount != count) return aa_error("Back buffer count");
    D3DDEVICE_CREATION_PARAMETERS created;
    TRY("AA creation parameters", dev->lpVtbl->GetCreationParameters(dev, &created));
    if (created.DeviceType != D3DDEVTYPE_HAL ||
        !(created.BehaviorFlags & (software ? D3DCREATE_SOFTWARE_VERTEXPROCESSING :
                                              D3DCREATE_HARDWARE_VERTEXPROCESSING)))
        return aa_error("AA vertex processing");
    if (GetForegroundWindow() == window) SetCursor(NULL);
#define AA_CALL(name, ...) TRY(#name, dev->lpVtbl->name(dev, __VA_ARGS__))
#define AA_STATE(name, v) AA_CALL(SetRenderState, D3DRS_##name, v)
#if DIRECT3D_VERSION >= 0x0900
    AA_CALL(CreateOffscreenPlainSurface, width, height, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &aa_front, NULL);
    AA_CALL(SetFVF, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
#else
    AA_CALL(CreateImageSurface, width, height, D3DFMT_A8R8G8B8, &aa_front);
    AA_CALL(SetVertexShader, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
#endif
    AA_STATE(LIGHTING,FALSE);
    AA_STATE(CULLMODE,D3DCULL_NONE);
    return TRUE;
}

#include "chain.h"
#include "aa-textures.h"

static BOOL aa_mode(ZApi *api, unsigned type, BOOL packed)
{
    BOOL fixed = type == 1;
    D3DFORMAT color = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
    if (aa_argb) color = D3DFMT_A8R8G8B8;
    D3DFORMAT test_depth = aa_stencil == 1 ? D3DFMT_D15S1 :
                           aa_stencil ? D3DFMT_D24X4S4 : D3DFMT_D24X8;
    D3DFORMAT depth = (aa_d24x8 || aa_stencil) ? test_depth : packed ? D3DFMT_D24S8 : D3DFMT_D16;
    if ((aa_d24x8 || aa_stencil) && !check_packed_format(api, color, test_depth)) return FALSE;
    if (!aa_caps(api, color, type) || !aa_caps(api, depth, type)) return FALSE;
    D3DPRESENT_PARAMETERS p = {.BackBufferWidth=width,.BackBufferHeight=height,.BackBufferFormat=color,
        .BackBufferCount=chain_test ? (aa_count == 2 ? 2 : 3) : 1,.MultiSampleType=type,.SwapEffect=D3DSWAPEFFECT_DISCARD,.hDeviceWindow=window,
        .EnableAutoDepthStencil=TRUE,.AutoDepthStencilFormat=depth};
    if (aa_windowed) {
        p.Windowed = TRUE;
        p.BackBufferWidth = aa_width = aa_count == 2 ? 320 : AA_W;
        p.BackBufferHeight = aa_height = aa_count == 2 ? 240 : AA_H;
        if (!aa_move(0)) return FALSE;
    }
#if DIRECT3D_VERSION >= 0x0900
    if (fixed) p.MultiSampleQuality = aa_count == 4;
#endif
    if (!aa_open(api, &p) || (aa_textures && !aa_open_textures())) return FALSE;
    if ((aa_d24x8 || aa_stencil) && !check_packed_surface(test_depth, type)) return FALSE;
    AA_STATE(ZENABLE,TRUE);
    AA_STATE(ZFUNC,D3DCMP_LESS);
    AA_STATE(ZWRITEENABLE,TRUE);
    AA_STATE(DITHERENABLE,FALSE);
    for (unsigned pass = 0; pass < 2; ++pass) {
        if (aa_windowed && pass && !aa_move(pass)) return FALSE;
        if (!pump(FALSE)) return aa_error("Cancelled");
        if (aa_windowed && !aa_read(fixed, pass, TRUE)) return FALSE;
        // At 9x test the highest bit alone, then its complement.
        DWORD mask = pass ? (1u << (aa_count-1)) - 1 : aa_nine ? 256 : 1;
        AA_CALL(Clear, 0, NULL, (aa_stencil || depth == D3DFMT_D24S8) ? 7 : 3,
                aa_argb ? 0x100000ff : 0xff0000ff, 1.f, aa_stencil);
        TRY("AA scene", dev->lpVtbl->BeginScene(dev));
        AA_STATE(MULTISAMPLEANTIALIAS,TRUE);
        AA_STATE(MULTISAMPLEMASK,~0u);
        if (!aa_draw(32,32,.25f,~0u,TRUE)) return FALSE;
        if (!fixed) AA_STATE(MULTISAMPLEMASK,mask);
        if (aa_stencil) {
            // Only the red samples wrap from the stencil maximum to 0.
            AA_STATE(STENCILENABLE,TRUE);
            AA_STATE(STENCILFUNC,D3DCMP_ALWAYS);
            AA_STATE(STENCILPASS,D3DSTENCILOP_INCR);
        }
        if (!aa_draw(96,32,.25f,aa_argb ? 0xe6ff0000 : 0xffff0000,FALSE)) return FALSE;
        if (aa_stencil) AA_STATE(STENCILENABLE,FALSE);
        AA_STATE(MULTISAMPLEMASK,~0u);
        AA_STATE(MULTISAMPLEANTIALIAS,FALSE);
        if (!aa_draw(32,96,.25f,~0u,TRUE)) return FALSE;
        TRY("End AA scene", dev->lpVtbl->EndScene(dev));
        // Preserve per-sample Z across EndScene. A single depth value
        // cannot give the correct red/green mixture in the second tile.
        TRY("Resume AA", dev->lpVtbl->BeginScene(dev));
        AA_STATE(MULTISAMPLEANTIALIAS,TRUE);
        if (!aa_draw(96,32,.5f,aa_argb ? 0x4600ff00 : 0xff00ff00,FALSE)) return FALSE;
        if (aa_stencil) {
            // Select the red and green samples independently by depth.
            // A shared stencil value, lost sample or 8-bit increment
            // leaves a magenta mark in the resolved red/green tile.
            AA_STATE(ZFUNC,D3DCMP_EQUAL);
            AA_STATE(STENCILENABLE,TRUE);
            AA_STATE(STENCILPASS,D3DSTENCILOP_KEEP);
            AA_STATE(STENCILFUNC,D3DCMP_NOTEQUAL);
            AA_STATE(STENCILREF,0);
            if (!aa_draw(96,32,.25f,0xffff00ff,FALSE)) return FALSE;
            AA_STATE(STENCILREF,aa_stencil);
            if (!aa_draw(96,32,.5f,0xffff00ff,FALSE)) return FALSE;
            AA_STATE(STENCILENABLE,FALSE);
            AA_STATE(ZFUNC,D3DCMP_LESS);
        }
        if (!fixed) AA_STATE(MULTISAMPLEMASK,0);
        if (!fixed && !aa_draw(96,96,.5f,~0u,FALSE)) return FALSE;
        if (aa_textures) {
            if (!fixed) AA_STATE(MULTISAMPLEMASK,~0u);
            if (!aa_cutouts()) return FALSE;
        }
        D3DRECT rect = {112,112,144,144};
        DWORD fill = (aa_argb ? 0x7c000000 : 0xff000000) | (software ? 0x00ffff : 0xffff00);
        if (aa_textures) {
            if (!aa_mesh_depth(fill)) return FALSE;
        } else {
            AA_CALL(Clear, 1, &rect, D3DCLEAR_TARGET, fill, 1.f, 0);
        }
        TRY("Finish AA", dev->lpVtbl->EndScene(dev));
#if DIRECT3D_VERSION >= 0x0900
        if (aa_argb && !aa_check_alpha(fixed, pass)) return FALSE;
#endif
        AA_CALL(Present, NULL, NULL, NULL, NULL);
        Sleep(80);
        if (!aa_read(fixed, pass, FALSE)) return FALSE;
        ++aa_frames;
    }
    aa_release_textures();
    aa_front->lpVtbl->Release(aa_front);
    aa_front = NULL;
#undef AA_STATE
#undef AA_CALL
    return TRUE;
}

static BOOL aa_run(ZApi *api)
{
    static const unsigned widths[] = {640,800,1024};
    BOOL ok = TRUE;
    if (modes_test) {
        ok = game_modes(api);
        goto finish;
    }
    if (aa_windowed) {
        D3DDISPLAYMODE mode;
        TRY("AA desktop", api->lpVtbl->GetAdapterDisplayMode(api, 0, &mode));
        width = mode.Width;
        height = mode.Height;
        bits = mode.Format == D3DFMT_R5G6B5 ? 16 : mode.Format == D3DFMT_X8R8G8B8 ? 32 : 0;
        if (!bits || (aa_argb && bits != 32) || width < 640 || height < 480 || width > 4096 || height > 4096)
            return aa_error("AA desktop format");
    }
    for (unsigned i = 0; i < (aa_windowed ? 1u : 6u) && ok; ++i) {
        if (!aa_windowed) {
            width = widths[i/2];
            height = width*3/4;
            bits = i&1 ? 32 : 16;
        }
        D3DFORMAT color = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
        if (chain_test && !(ok = chain_mode(api, 1 + i/2))) break;
        BOOL packed = !aa_stencil && !aa_d24x8 && bits == 32 && SUCCEEDED(api->lpVtbl->CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
                            color, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D24S8));
        if (aa_nine) {
            aa_count = 9;
            ok = aa_mode(api, aa_count, packed);
            continue;
        }
        for (aa_count = 2; aa_count <= 4; aa_count += 2) {
            if (!(ok = aa_mode(api, aa_count, packed))) break;
        }
    }
#if DIRECT3D_VERSION >= 0x0900
    if (ok && !aa_nine && SUCCEEDED(api->lpVtbl->CheckDeviceMultiSampleType(api,0,D3DDEVTYPE_HAL,
                    bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8,aa_windowed,D3DMULTISAMPLE_NONMASKABLE,NULL))) {
        for (aa_count = 2; aa_count <= 4; aa_count += 2) {
            if (!(ok = aa_mode(api, 1, FALSE))) break;
        }
    }
#endif
finish:
#if defined(RS8_HOLD_LAST) || defined(RS9_HOLD_LAST)
    // Continue processing window messages while the Mac captures the
    // final screen. A long Sleep can trigger an NT5 background repaint.
    if (ok && samples == aa_frames * 128u * 128u) pump(TRUE);
#endif
    aa_release_textures();
    if (aa_front) aa_front->lpVtbl->Release(aa_front);
    if (dev) dev->lpVtbl->Release(dev);
    dev = NULL;
    return ok;
}

static void aa_message(char *message, unsigned version, BOOL ok)
{
    if (ok && modes_test) wsprintfA(message, "Direct3D %u HAL - %u modes, %u pixels\r\n"
                      "320 x 200 through 1024 x 768 / 16 and 32 bit", version, chain_frames, chain_pixels);
    else if (ok && chain_test) wsprintfA(message, "Direct3D %u HAL - %u flips, %u matching pixels\r\n"
                      "2 to 4 pages / 16 and 32 bit, front and retained backs\r\n"
                      "2x and 4x DISCARD - %u frames, %u matching pixels",
                      version, chain_frames, chain_pixels, aa_frames, samples);
    else if (ok && aa_nine) wsprintfA(message, "Direct3D %u HAL - %u frames, %u matching pixels\r\n"
                      "640 x 480, 800 x 600, 1024 x 768 / 16 and 32 bit\r\n"
                      "9x, coverage, depth, ninth sample mask, flip", version, aa_frames, samples);
    else if (ok && aa_argb) wsprintfA(message, "Direct3D %u HAL - %u frames, %u matching pixels\r\n"
                      "Windowed ARGB 320 x 240 and 512 x 384\r\n"
                      "2x and 4x, back buffer alpha, visible RGB, desktop border", version, aa_frames, samples);
    else if (ok && aa_windowed) wsprintfA(message, "Direct3D %u HAL - %u frames, %u matching pixels\r\n"
                      "Windowed 320 x 240 and 512 x 384 on %u x %u / %u bit\r\n"
                      "2x and 4x, move, resize, desktop border%s",
                      version, aa_frames, samples, width, height, bits, aa_frames == 8 ? ", NONMASKABLE" : "");
    else if (ok) wsprintfA(message, "Direct3D %u HAL - %u frames, %u matching pixels\r\n"
                      "640 x 480, 800 x 600, 1024 x 768 / 16 and 32 bit\r\n"
                      "2x and 4x, coverage, %s, sample mask, flip%s",
                      version, aa_frames, samples, aa_stencil == 1 ? "D15S1" :
                      aa_stencil ? "D24X4S4" : aa_d24x8 ? "D24X8" : "depth",
                      aa_frames == 28 ? ", NONMASKABLE" : "");
    else wsprintfA(message, "%s failed (%08lx)\r\n%u x %u / %u bit, %ux, %u frames, %u pixels\r\n"
                   "(%u, %u) expected %06x, got %06x", operation, hr, width, height, bits,
                   aa_count, aa_frames+chain_frames, samples+chain_pixels, aa_x, aa_y, expected, actual);
}
