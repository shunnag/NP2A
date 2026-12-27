/* Full-screen D3D8/9 sample coverage. Read the actual front buffer
 * through the system runtime after each Present, never lock an MSAA
 * back buffer. No driver or host constants are used for the reference.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
static BOOL sample_test;
static unsigned aa_frames, aa_count, aa_x, aa_y;
static ZSurface *aa_front;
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
    TRY("AA format", api->lpVtbl->CheckDeviceMultiSampleType(api, 0, D3DDEVTYPE_HAL, format, FALSE, type, &levels));
    if (levels != (type == 1 ? 2u : 1u)) return aa_error("Quality levels");
#else
    TRY("AA format", api->lpVtbl->CheckDeviceMultiSampleType(api, 0, D3DDEVTYPE_HAL, format, FALSE, type));
#endif
    return TRUE;
}

static BOOL aa_draw(float x, float y, float z, DWORD color, BOOL triangle)
{
    // The open diagonal lies exactly on x+y=64 for a 64-pixel tile.
    // For the two sample patterns half the positions are on each side.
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
            red = (max+1)/2;
            g = (green+1)/2;
        }
    } else if (y < 64) {
        unsigned k = fixed ? aa_count : pass ? aa_count-1 : 1;
        red = (k*max + aa_count/2) / aa_count;
        g = ((aa_count-k)*green + aa_count/2) / aa_count;
        b = 0;
    } else if (x >= 80 && x < 112 && y >= 80 && y < 112) {
        red = software ? 0 : max;
        g = green;
        b = software ? max : 0;
    }
    return bits == 16 ? (red << 11) | (g << 5) | b : (red << 16) | (g << 8) | b;
}

static BOOL aa_read(BOOL fixed, unsigned pass)
{
#if DIRECT3D_VERSION >= 0x0900
    TRY("Read AA front", dev->lpVtbl->GetFrontBufferData(dev, 0, aa_front));
#else
    TRY("Read AA front", dev->lpVtbl->GetFrontBuffer(dev, aa_front));
#endif
    D3DLOCKED_RECT r;
    TRY("Lock AA copy", aa_front->lpVtbl->LockRect(aa_front, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)width*4 && !(r.Pitch & 3) && (unsigned)r.Pitch <= 0x7fffffffu/height;
    for (aa_y = 0; ok && aa_y < 128; ++aa_y) {
        const DWORD *row = (const DWORD *)((BYTE *)r.pBits + (aa_y+32)*r.Pitch);
        for (aa_x = 0; aa_x < 128; ++aa_x) {
            DWORD rgb = row[aa_x+32];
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

static BOOL aa_mode(ZApi *api, unsigned type, BOOL packed)
{
    BOOL fixed = type == 1;
    D3DFORMAT color = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
    D3DFORMAT depth = packed ? D3DFMT_D24S8 : D3DFMT_D16;
    if (!aa_caps(api, color, type) || !aa_caps(api, depth, type)) return FALSE;
    D3DPRESENT_PARAMETERS p = {.BackBufferWidth=width,.BackBufferHeight=height,.BackBufferFormat=color,
        .BackBufferCount=1,.MultiSampleType=type,.SwapEffect=D3DSWAPEFFECT_DISCARD,.hDeviceWindow=window,
        .EnableAutoDepthStencil=TRUE,.AutoDepthStencilFormat=depth};
#if DIRECT3D_VERSION >= 0x0900
    if (fixed) p.MultiSampleQuality = aa_count == 4;
#endif
    if (!dev) {
        DWORD vp = software ? D3DCREATE_SOFTWARE_VERTEXPROCESSING : D3DCREATE_HARDWARE_VERTEXPROCESSING;
        TRY("Create AA device", api->lpVtbl->CreateDevice(api, 0, D3DDEVTYPE_HAL, window, vp, &p, &dev));
    } else TRY("Reset AA device", dev->lpVtbl->Reset(dev, &p));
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
    AA_STATE(ZENABLE,TRUE);
    AA_STATE(ZFUNC,D3DCMP_LESS);
    AA_STATE(ZWRITEENABLE,TRUE);
    AA_STATE(DITHERENABLE,FALSE);
    for (unsigned pass = 0; pass < 2; ++pass) {
        if (!pump(FALSE)) return aa_error("Cancelled");
        DWORD mask = pass ? (1u << (aa_count-1)) - 1 : 1;
        AA_CALL(Clear, 0, NULL, packed ? 7 : 3, 0xff0000ff, 1.f, 0);
        TRY("AA scene", dev->lpVtbl->BeginScene(dev));
        AA_STATE(MULTISAMPLEANTIALIAS,TRUE);
        AA_STATE(MULTISAMPLEMASK,~0u);
        if (!aa_draw(32,32,.25f,~0u,TRUE)) return FALSE;
        if (!fixed) AA_STATE(MULTISAMPLEMASK,mask);
        if (!aa_draw(96,32,.25f,0xffff0000,FALSE)) return FALSE;
        AA_STATE(MULTISAMPLEMASK,~0u);
        AA_STATE(MULTISAMPLEANTIALIAS,FALSE);
        if (!aa_draw(32,96,.25f,~0u,TRUE)) return FALSE;
        TRY("End AA scene", dev->lpVtbl->EndScene(dev));
        // Preserve per-sample Z across EndScene. A single depth value
        // cannot give the correct red/green mixture in the second tile.
        TRY("Resume AA", dev->lpVtbl->BeginScene(dev));
        AA_STATE(MULTISAMPLEANTIALIAS,TRUE);
        if (!aa_draw(96,32,.5f,0xff00ff00,FALSE)) return FALSE;
        if (!fixed) AA_STATE(MULTISAMPLEMASK,0);
        if (!fixed && !aa_draw(96,96,.5f,~0u,FALSE)) return FALSE;
        D3DRECT rect = {112,112,144,144};
        AA_CALL(Clear, 1, &rect, D3DCLEAR_TARGET, software ? 0xff00ffff : 0xffffff00, 1.f, 0);
        TRY("Finish AA", dev->lpVtbl->EndScene(dev));
        AA_CALL(Present, NULL, NULL, NULL, NULL);
        Sleep(80);
        if (!aa_read(fixed, pass)) return FALSE;
        ++aa_frames;
    }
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
    for (unsigned i = 0; i < 6 && ok; ++i) {
        width = widths[i/2];
        height = width*3/4;
        bits = i&1 ? 32 : 16;
        D3DFORMAT color = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
        BOOL packed = bits == 32 && SUCCEEDED(api->lpVtbl->CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL,
                            color, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D24S8));
        for (aa_count = 2; aa_count <= 4; aa_count += 2) {
            if (!(ok = aa_mode(api, aa_count, packed))) break;
        }
    }
#if DIRECT3D_VERSION >= 0x0900
    if (ok && SUCCEEDED(api->lpVtbl->CheckDeviceMultiSampleType(api,0,D3DDEVTYPE_HAL,
                    D3DFMT_X8R8G8B8,FALSE,D3DMULTISAMPLE_NONMASKABLE,NULL))) {
        for (aa_count = 2; aa_count <= 4; aa_count += 2) {
            if (!(ok = aa_mode(api, 1, FALSE))) break;
        }
    }
#endif
#if defined(RS8_HOLD_LAST) || defined(RS9_HOLD_LAST)
    // Continue processing window messages while the Mac captures the
    // final screen. A long Sleep can trigger an NT5 background repaint.
    if (ok && samples == aa_frames * 128u * 128u) pump(TRUE);
#endif
    if (aa_front) aa_front->lpVtbl->Release(aa_front);
    if (dev) dev->lpVtbl->Release(dev);
    dev = NULL;
    return ok;
}

static void aa_message(char *message, unsigned version, BOOL ok)
{
    if (ok) wsprintfA(message, "Direct3D %u HAL - %u frames, %u matching pixels\r\n"
                      "640 x 480, 800 x 600, 1024 x 768 / 16 and 32 bit\r\n"
                      "2x and 4x, coverage, depth, sample mask, flip%s",
                      version, aa_frames, samples, aa_frames == 28 ? ", NONMASKABLE" : "");
    else wsprintfA(message, "%s failed (%08lx)\r\n%u x %u / %u bit, %ux, %u frames, %u pixels\r\n"
                   "(%u, %u) expected %06x, got %06x", operation, hr, width, height, bits,
                   aa_count, aa_frames, samples, aa_x, aa_y, expected, actual);
}
