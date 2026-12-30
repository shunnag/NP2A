// D3D9 multisampled offscreen targets. Colour fills must update every
// sample, including when the next draw rebinds the target. Read back a
// separate, single-sample surface through the system runtime.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL resolve_test, resolve_argb;

// The desktop does not expose the back buffer's alpha. Resolve to a
// second ARGB target and check every byte of alpha before each Present.
static unsigned window_alpha(unsigned x, unsigned y, BOOL fixed, unsigned pass)
{
    if (x < 32 || y < 32 || x >= 160 || y >= 160) return 16;
    x -= 32;
    y -= 32;
    if (x < 64) {
        unsigned sum = x + (y & 63);
        return sum < 64 ? 255 : y < 64 && sum == 64 ? 136 : 16;
    }
    if (y < 64) {
        unsigned written = fixed ? aa_count : pass ? aa_count-1 : 1;
        return 70 + 160 * written / aa_count;
    }
    return x >= 80 && x < 112 && y >= 80 && y < 112 ? 124 : 16;
}

static BOOL aa_check_alpha(BOOL fixed, unsigned pass)
{
    D3DSURFACE_DESC d;
    TRY("ARGB back", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &target));
    TRY("ARGB format", IDirect3DSurface9_GetDesc(target, &d));
    if (d.Format != D3DFMT_A8R8G8B8 || d.Width != aa_width || d.Height != aa_height ||
        d.MultiSampleType != (fixed ? 1u : aa_count) || d.MultiSampleQuality != (fixed && aa_count == 4))
        return aa_error("ARGB back buffer");
    TRY("ARGB resolve target", IDirect3DDevice9_CreateRenderTarget(dev, d.Width, d.Height, d.Format,
                                                    D3DMULTISAMPLE_NONE, 0, FALSE, &plain, NULL));
    TRY("ARGB readback", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, d.Width, d.Height, d.Format,
                                                             D3DPOOL_SYSTEMMEM, &readback, NULL));
    TRY("ARGB resolve", IDirect3DDevice9_StretchRect(dev, target, NULL, plain, NULL, D3DTEXF_NONE));
    TRY("ARGB copy", IDirect3DDevice9_GetRenderTargetData(dev, plain, readback));
    D3DLOCKED_RECT r;
    TRY("ARGB lock", IDirect3DSurface9_LockRect(readback, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)aa_width*4 && !(r.Pitch & 3) && (unsigned)r.Pitch <= 0x7fffffffu/aa_height;
    for (aa_y = 0; ok && aa_y < aa_height; ++aa_y) {
        const DWORD *row = (const DWORD *)((const BYTE *)r.pBits + aa_y*r.Pitch);
        for (aa_x = 0; aa_x < aa_width; ++aa_x) {
            expected = window_alpha(aa_x, aa_y, fixed, pass);
            actual = row[aa_x] >> 24;
            if (actual != expected) {
                IDirect3DSurface9_UnlockRect(readback);
                return aa_error("Window alpha");
            }
        }
    }
    TRY("ARGB unlock", IDirect3DSurface9_UnlockRect(readback));
    release_surfaces();
    return ok || aa_error("ARGB pitch");
}

static unsigned resolve_rgb(unsigned x, unsigned y)
{
    if (x >= 67 && x < 110 && y >= 73 && y < 118) return pack_pixel(0xff00ff);
    if (x >= 7 && x < 48 && y >= 9 && y < 94) return pack_pixel(0x00ff00);
    if (x < 64 && y < 64) return aa_rgb(x, y, FALSE, 0);
    if (x < 64 || y >= 64) return pack_pixel(0x0000ff);
    unsigned max = bits == 16 ? 31 : 255;
    unsigned r = (max + aa_count/2) / aa_count;
    unsigned b = (max * (aa_count-1) + aa_count/2) / aa_count;
    return (r << (bits == 16 ? 11 : 16)) | b;
}

// The clear writes 16, the fan 254, the fill 192, the masked quad
// 96 and the viewport quad 202. Average only the covered samples.
static unsigned resolve_alpha(unsigned x, unsigned y)
{
    if (x >= 67 && x < 110 && y >= 73 && y < 118) return 202;
    if (x >= 7 && x < 48 && y >= 9 && y < 94) return 192;
    if (x < 64 && y < 64) return x + y < 64 ? 254 : x + y == 64 ? (aa_nine ? 95 : 135) : 16;
    if (x < 64 || y >= 64) return 16;
    return 16 + (80 + aa_count/2) / aa_count;
}

static BOOL resolve_pass(D3DFORMAT format)
{
    if (!pump(FALSE)) return aa_error("Cancelled");
    TRY("MS target", IDirect3DDevice9_CreateRenderTarget(dev, SIDE, SIDE, format, aa_count, 0, FALSE, &target, NULL));
    TRY("Resolve target", IDirect3DDevice9_CreateRenderTarget(dev, SIDE, SIDE, format, D3DMULTISAMPLE_NONE,
                                                            0, FALSE, &plain, NULL));
    TRY("Resolve copy", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, SIDE, SIDE, format, D3DPOOL_SYSTEMMEM,
                                                                     &readback, NULL));
    TRY("MS bind", IDirect3DDevice9_SetRenderTarget(dev, 0, target));
    TRY("MS clear", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0x100000ff, 1.f, 0));
    TRY("Full mask", IDirect3DDevice9_SetRenderState(dev, D3DRS_MULTISAMPLEMASK, ~0u));
    TRY("MS begin", IDirect3DDevice9_BeginScene(dev));
    if (!aa_draw(0, 0, .25f, 0xfeffffff, TRUE)) return FALSE;
    TRY("MS end", IDirect3DDevice9_EndScene(dev));
    TRY("MS unbind", IDirect3DDevice9_SetRenderTarget(dev, 0, back));
    RECT fill = {7,9,48,94};
    TRY("MS fill", IDirect3DDevice9_ColorFill(dev, target, &fill, 0xc000ff00));
    TRY("MS rebind", IDirect3DDevice9_SetRenderTarget(dev, 0, target));
    TRY("Single sample", IDirect3DDevice9_SetRenderState(dev, D3DRS_MULTISAMPLEMASK, aa_nine ? 256 : 1));
    TRY("MS resume", IDirect3DDevice9_BeginScene(dev));
    TRY("Begin masked count", IDirect3DQuery9_Issue(visibility[0], D3DISSUE_BEGIN));
    if (!aa_draw(64, 0, .25f, 0x60ff0000, FALSE)) return FALSE;
    TRY("End masked count", IDirect3DQuery9_Issue(visibility[0], D3DISSUE_END));
    // Straddle all four viewport edges. Samples of the first and last
    // pixels remain covered, while no write may escape the viewport.
    D3DVIEWPORT9 clip = {67,73,43,45,0,1};
    TRY("MS viewport", IDirect3DDevice9_SetViewport(dev, &clip));
    TRY("All samples", IDirect3DDevice9_SetRenderState(dev, D3DRS_MULTISAMPLEMASK, ~0u));
    TRY("Begin full count", IDirect3DQuery9_Issue(visibility[1], D3DISSUE_BEGIN));
    if (!aa_draw(56, 64, .25f, 0xcaff00ff, FALSE)) return FALSE;
    TRY("End full count", IDirect3DQuery9_Issue(visibility[1], D3DISSUE_END));
    TRY("MS finish", IDirect3DDevice9_EndScene(dev));
    if (!visible_count(0, 64 * 64) || !visible_count(1, 43 * 45 * aa_count)) return FALSE;
    TRY("Restore back", IDirect3DDevice9_SetRenderTarget(dev, 0, back));
    TRY("MS resolve", IDirect3DDevice9_StretchRect(dev, target, NULL, plain, NULL, D3DTEXF_NONE));
    TRY("Read resolve", IDirect3DDevice9_GetRenderTargetData(dev, plain, readback));
    D3DLOCKED_RECT r;
    TRY("Lock resolve", IDirect3DSurface9_LockRect(readback, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(SIDE * bits / 8) && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff/SIDE;
    for (aa_y = 0; ok && aa_y < SIDE; ++aa_y) {
        const BYTE *row = (const BYTE *)r.pBits + aa_y*r.Pitch;
        for (aa_x = 0; aa_x < SIDE; ++aa_x) {
            expected = resolve_rgb(aa_x, aa_y);
            if (format == D3DFMT_A8R8G8B8) expected |= resolve_alpha(aa_x, aa_y) << 24;
            actual = bits == 16 ? ((const WORD *)row)[aa_x] : ((const DWORD *)row)[aa_x] & (format == D3DFMT_A8R8G8B8 ? ~0u : 0xffffffu);
            if (expected != actual) {
                IDirect3DSurface9_UnlockRect(readback);
                return aa_error("Resolve pixel");
            }
            ++samples;
        }
    }
    TRY("Unlock resolve", IDirect3DSurface9_UnlockRect(readback));
    if (!ok) return aa_error("Resolve pitch");
    ++aa_frames;
    release_surfaces();
    return TRUE;
}

static BOOL resolve_run(IDirect3D9 *api)
{
    width = 1024;
    height = 768;
    for (bits = 16; bits <= 32; bits += 16) {
        D3DFORMAT format = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
        D3DPRESENT_PARAMETERS p = {.BackBufferWidth=width,.BackBufferHeight=height,.BackBufferFormat=format,
            .BackBufferCount=1,.SwapEffect=D3DSWAPEFFECT_DISCARD,.hDeviceWindow=window};
        if (!dev) {
            DWORD vp = software ? D3DCREATE_SOFTWARE_VERTEXPROCESSING : D3DCREATE_HARDWARE_VERTEXPROCESSING;
            TRY("Resolve device", IDirect3D9_CreateDevice(api, 0, D3DDEVTYPE_HAL, window, vp, &p, &dev));
        } else TRY("Reset resolve", IDirect3DDevice9_Reset(dev, &p));
        TRY("Get back", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
        TRY("Resolve FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
        TRY("No light", IDirect3DDevice9_SetRenderState(dev, D3DRS_LIGHTING, FALSE));
        TRY("No cull", IDirect3DDevice9_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
        TRY("No depth", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZENABLE, FALSE));
        TRY("No dither", IDirect3DDevice9_SetRenderState(dev, D3DRS_DITHERENABLE, FALSE));
        if (!create_visibility()) return FALSE;
        for (aa_count = aa_nine ? 9 : 2; aa_count <= (aa_nine ? 9u : 4u); aa_count += 2) {
            if (!aa_caps(api, format, aa_count) || !resolve_pass(format)) return FALSE;
            if (resolve_argb && bits == 32 &&
                (!aa_caps(api, D3DFMT_A8R8G8B8, aa_count) || !resolve_pass(D3DFMT_A8R8G8B8))) return FALSE;
        }
        if (centroid_test && bits == 32) {
            for (aa_count=2; aa_count<=4; aa_count+=2)
                for (unsigned j=0; j<2; ++j)
                    if (!centroid_pass(j,~0u) || !centroid_pass(j,1u<<(aa_count-1))) return FALSE;
        }
        release_visibility();
        IDirect3DSurface9_Release(back);
        back = NULL;
    }
    return TRUE;
}
