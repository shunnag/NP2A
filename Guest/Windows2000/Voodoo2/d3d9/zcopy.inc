/* Copy whole, non-discardable depth surfaces outside BeginScene.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL zcopy_test, zcopy_s1, zcopy_nine, zcopy_24f, zcopy_32, no_d32;

static BOOL check_ms_depth(IDirect3D9 *api, D3DFORMAT color)
{
    D3DFORMAT fmt = zcopy_24f ? D3DFMT_D24FS8 : D3DFMT_D32;
    if (zcopy_24f) {
        if (!check_d24fs8_format(api, color)) return FALSE;
    } else {
        HRESULT result = IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, color,
                         D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, fmt);
        if (no_d32) return result == D3DERR_NOTAVAILABLE || fail("Unexpected D32 support");
        TRY("D32 format", result);
        TRY("D32 match", IDirect3D9_CheckDepthStencilMatch(api, 0, D3DDEVTYPE_HAL, color, color, fmt));
    }
    const unsigned counts[] = {2, 4, 9};
    for (unsigned i = 0; i < 3; ++i) {
        DWORD levels = 0;
        TRY("Depth samples", IDirect3D9_CheckDeviceMultiSampleType(api, 0, D3DDEVTYPE_HAL,
            fmt, FALSE, counts[i], &levels));
        if (!levels) return fail("No depth sample quality");
    }
    return TRUE;
}

static DWORD zcopy_mask(D3DFORMAT fmt)
{
    return fmt == D3DFMT_D15S1 ? 1 : fmt == D3DFMT_D24X4S4 ? 15 : (fmt == D3DFMT_D24S8 || fmt == D3DFMT_D24FS8) ? 255 : 0;
}

static DWORD zcopy_reference(unsigned sample, DWORD mask, unsigned band, BOOL reverse)
{
    if (!zcopy_nine && !zcopy_24f) return mask == 1 ? sample & 1 : (0x21 + 0x32 * sample) & mask;
    // Encode sample + 1 in four horizontal bands on S1. A single
    // alternating bit cannot tell sample eight from sample zero.
    DWORD value = mask == 1 ? (sample + 1) >> band : 0x21 + 0x31 * sample;
    return (value ^ (reverse ? mask : 0)) & mask;
}

static DWORD zcopy_ink(void)
{
    return software ? 0xff00ff00 : 0xffff0000;
}

static BOOL zcopy_read(IDirect3DSurface9 *surface, BOOL locked, BOOL reverse, BOOL masked)
{
    D3DLOCKED_RECT r;
    TRY("Lock copy result", IDirect3DSurface9_LockRect(surface, &r, NULL, D3DLOCK_READONLY));
    unsigned bytes = locked ? 2 : bits / 8;
    BOOL ok = r.pBits && r.Pitch >= (int)(width*bytes) && !(r.Pitch & (bytes-1)) &&
              (unsigned)r.Pitch <= 0x7fffffff / height;
    for (unsigned y = 0; ok && y < height; ++y) {
        const BYTE *row = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < width; ++x) {
            BOOL farSide = reverse ? x < width/2 : x >= width/2;
            BOOL lit = farSide && (!masked || y >= height/2);
            expected = locked ? (farSide ? 49151 : 16384) : pack_pixel(lit ? (zcopy_ink() & 0xffffff) : 0x0000ff);
            actual = bytes == 2 ? ((const WORD *)row)[x] : ((const DWORD *)row)[x] & 0xffffff;
            if (actual != expected) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock copy result", IDirect3DSurface9_UnlockRect(surface));
    return ok || fail(locked ? "Copied D16" : masked ? "Copied depth and stencil" : "Copied depth");
}

#define COPY_RS(name, v) TRY(#name, IDirect3DDevice9_SetRenderState(dev, D3DRS_##name, v))
static BOOL zcopy_pass(IDirect3DSurface9 *src, IDirect3DSurface9 *dst, D3DFORMAT fmt, BOOL reverse)
{
    // Drain mode changes and hide the NT pointer before reading a flipped page.
    if (!pump(FALSE)) return fail("Cancelled");
    DWORD mask = zcopy_mask(fmt);
    BOOL masked = mask != 0;
    DWORD clear = D3DCLEAR_ZBUFFER | (masked ? D3DCLEAR_STENCIL : 0);
    D3DRECT nearHalf = {reverse ? width/2 : 0, 0, reverse ? width : width/2, height};
    D3DRECT top = {0, 0, width, height/2};

    TRY("Bind destination", IDirect3DDevice9_SetDepthStencilSurface(dev, dst));
    TRY("Clear destination", IDirect3DDevice9_Clear(dev, 0, NULL, clear, 0, 0, 0));
    TRY("Bind source", IDirect3DDevice9_SetDepthStencilSurface(dev, src));
    TRY("Clear source", IDirect3DDevice9_Clear(dev, 0, NULL, clear | D3DCLEAR_TARGET, 0xff0000ff, .75f, 0xa5 & mask));
    TRY("Near half", IDirect3DDevice9_Clear(dev, 1, &nearHalf, D3DCLEAR_ZBUFFER, 0, .25f, 0));
    if (masked) TRY("Top stencil", IDirect3DDevice9_Clear(dev, 1, &top, D3DCLEAR_STENCIL, 0, 1, 0x3c & mask));
    if (reverse) TRY("Rebind destination", IDirect3DDevice9_SetDepthStencilSurface(dev, dst));
    TRY("StretchRect depth", IDirect3DDevice9_StretchRect(dev, src, NULL, dst, NULL, D3DTEXF_NONE));
    if (!reverse) {
        // The destination must not alias the source.
        TRY("Overwrite source", IDirect3DDevice9_Clear(dev, 0, NULL, clear, 0, 0, 0));
        TRY("Read destination", IDirect3DDevice9_SetDepthStencilSurface(dev, dst));
    }
    if (fmt == D3DFMT_D16_LOCKABLE && !zcopy_read(dst, TRUE, reverse, FALSE)) return FALSE;

    COPY_RS(ZENABLE, D3DZB_TRUE);
    COPY_RS(ZWRITEENABLE, FALSE);
    COPY_RS(ZFUNC, D3DCMP_LESS);
    COPY_RS(STENCILENABLE, masked);
    if (masked) {
        COPY_RS(STENCILFUNC, D3DCMP_EQUAL);
        COPY_RS(STENCILMASK, mask);
        COPY_RS(STENCILREF, 0xa5 & mask);
    }
    COPY_RS(CULLMODE, D3DCULL_NONE);
    COPY_RS(LIGHTING, FALSE);
    TRY("Copy vertices", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    const struct { float x, y, z, rw; DWORD color; } strip[] = {
        {0,0,.5f,1,zcopy_ink()}, {width,0,.5f,1,zcopy_ink()},
        {0,height,.5f,1,zcopy_ink()}, {width,height,.5f,1,zcopy_ink()}
    };
    TRY("Begin depth test", IDirect3DDevice9_BeginScene(dev));
    HRESULT draw = IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, strip, sizeof *strip);
    TRY("End depth test", IDirect3DDevice9_EndScene(dev));
    TRY("Draw depth test", draw);
    TRY("Back buffer", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    BOOL ok = zcopy_read(back, FALSE, reverse, masked);
    IDirect3DSurface9_Release(back);
    back = NULL;
    if (!ok) return FALSE;
    TRY("Present copy", IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL));
    ++frames;
    Sleep(100);
    return TRUE;
}

static float zcopy_depth(unsigned i, BOOL reverse)
{
    // Exact binary fractions, including both sides of the bank boundaries.
    // Adjacent floats around 1/8 often quantize to the same D24 value.
    if (zcopy_32) return .125f + (i + 10*reverse)*0x1p-26f;
    if (zcopy_24f) return .125f + (i + 10*reverse)*0x1p-23f;
    if (zcopy_nine) return (2*i + 1 + reverse) * (1.0f/32);
    return .125f + .25f*i;
}

// Each sample has a distinct Z. Use all nine stencil signatures at 9x.
// Draw one stripe with each mask after copying. Exactly one sample
// per pixel must change from blue to red, even on the last plane.
static BOOL zcopy_ms_pass(IDirect3DSurface9 *src, IDirect3DSurface9 *dst,
                          D3DFORMAT fmt, unsigned count, BOOL reverse)
{
    if (!pump(FALSE)) return fail("Cancelled");
    D3DFORMAT color = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
    DWORD mask = zcopy_mask(fmt);
    BOOL masked = mask != 0;
    DWORD clear = D3DCLEAR_ZBUFFER | (masked ? D3DCLEAR_STENCIL : 0);
    TRY("Multisample target", IDirect3DDevice9_CreateRenderTarget(dev, 64, 64, color, count, 0, FALSE, &target, NULL));
    TRY("Resolve target", IDirect3DDevice9_CreateRenderTarget(dev, 64, 64, color, D3DMULTISAMPLE_NONE,
                                                             0, FALSE, &plain, NULL));
    TRY("Readback", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 64, 64, color, D3DPOOL_SYSTEMMEM,
                                                                 &readback, NULL));
    TRY("Get back", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    TRY("Unbind Z", IDirect3DDevice9_SetDepthStencilSurface(dev, NULL));
    TRY("Bind target", IDirect3DDevice9_SetRenderTarget(dev, 0, target));
    TRY("Bind destination", IDirect3DDevice9_SetDepthStencilSurface(dev, dst));
    TRY("Clear destination", IDirect3DDevice9_Clear(dev, 0, NULL, clear, 0, 0, 0));
    TRY("Bind source", IDirect3DDevice9_SetDepthStencilSurface(dev, src));
    TRY("Clear source", IDirect3DDevice9_Clear(dev, 0, NULL, clear | D3DCLEAR_TARGET, 0xff0000ff, 1, mask));
    COPY_RS(ZENABLE, D3DZB_TRUE);
    COPY_RS(ZWRITEENABLE, TRUE);
    COPY_RS(ZFUNC, D3DCMP_ALWAYS);
    COPY_RS(STENCILENABLE, masked);
    COPY_RS(STENCILFUNC, D3DCMP_ALWAYS);
    COPY_RS(STENCILPASS, D3DSTENCILOP_REPLACE);
    COPY_RS(STENCILMASK, mask);
    COPY_RS(STENCILWRITEMASK, mask);
    COPY_RS(MULTISAMPLEANTIALIAS, TRUE);
    COPY_RS(DITHERENABLE, FALSE);
    COPY_RS(CULLMODE, D3DCULL_NONE);
    COPY_RS(LIGHTING, FALSE);
    TRY("Copy FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    unsigned bands = zcopy_nine && mask == 1 ? 4 : 1;
    COPY_RS(SCISSORTESTENABLE, bands > 1);
    TRY("Begin sample writes", IDirect3DDevice9_BeginScene(dev));
    for (unsigned j = 0; j < count * bands; ++j) {
        unsigned i = j / bands, band = j % bands;
        if (bands > 1) {
            RECT row = {0, 64*band/bands, 64, 64*(band+1)/bands};
            TRY("Stencil band", IDirect3DDevice9_SetScissorRect(dev, &row));
        }
        COPY_RS(MULTISAMPLEMASK, 1u << i);
        COPY_RS(STENCILREF, zcopy_reference(i, mask, band, reverse));
        // Three float ulps above a 20e4 value round back to that value
        // in D24FS8, but not in D24S8. Read with the exact value below.
        float z = zcopy_depth(i, reverse) + (zcopy_24f ? 3*0x1p-26f : 0);
        if (!aa_draw(0, 0, z, 0xff0000ff, FALSE)) return FALSE;
    }
    TRY("End sample writes", IDirect3DDevice9_EndScene(dev));
    COPY_RS(SCISSORTESTENABLE, FALSE);
    if (reverse) TRY("Rebind sample destination", IDirect3DDevice9_SetDepthStencilSurface(dev, dst));
    TRY("Copy samples", IDirect3DDevice9_StretchRect(dev, src, NULL, dst, NULL, D3DTEXF_NONE));
    if (!reverse) {
        TRY("Overwrite samples", IDirect3DDevice9_Clear(dev, 0, NULL, clear, 0, 0, 0));
        TRY("Test samples", IDirect3DDevice9_SetDepthStencilSurface(dev, dst));
    }
    COPY_RS(ZWRITEENABLE, FALSE);
    COPY_RS(ZFUNC, D3DCMP_EQUAL);
    COPY_RS(STENCILFUNC, D3DCMP_EQUAL);
    COPY_RS(STENCILPASS, D3DSTENCILOP_KEEP);
    COPY_RS(SCISSORTESTENABLE, TRUE);
    TRY("Begin sample reads", IDirect3DDevice9_BeginScene(dev));
    for (unsigned j = 0; j < count * bands; ++j) {
        unsigned i = j / bands, band = j % bands;
        RECT strip = {64*i/count, 64*band/bands, 64*(i+1)/count, 64*(band+1)/bands};
        TRY("Scissor", IDirect3DDevice9_SetScissorRect(dev, &strip));
        COPY_RS(MULTISAMPLEMASK, 1u << i);
        DWORD ref = zcopy_reference(i, mask, band, reverse);
        COPY_RS(STENCILREF, ref);
        float z = zcopy_depth(i, reverse);
        if (!aa_draw(0, 0, z, 0xffff0000, FALSE)) return FALSE;
        if (zcopy_nine || zcopy_24f || zcopy_32) {
            // A disabled comparison would otherwise look like a correct copy.
            // Neither a wrong Z nor a wrong stencil reference may replace red.
            float step = zcopy_32 ? 0x1p-26f : zcopy_24f ? 0x1p-23f : 1.0f/32;
            if (!aa_draw(0, 0, z + step, 0xff00ff00, FALSE)) return FALSE;
            if (masked) {
                COPY_RS(STENCILREF, ref ^ mask);
                if (!aa_draw(0, 0, z, 0xffffffff, FALSE)) return FALSE;
            }
        }
    }
    TRY("End sample reads", IDirect3DDevice9_EndScene(dev));
    COPY_RS(SCISSORTESTENABLE, FALSE);
    COPY_RS(MULTISAMPLEMASK, ~0u);
    TRY("Detach samples", IDirect3DDevice9_SetDepthStencilSurface(dev, NULL));
    TRY("Restore back", IDirect3DDevice9_SetRenderTarget(dev, 0, back));
    IDirect3DSurface9_Release(back);
    back = NULL;
    TRY("Resolve samples", IDirect3DDevice9_StretchRect(dev, target, NULL, plain, NULL, D3DTEXF_NONE));
    TRY("Copy resolved", IDirect3DDevice9_GetRenderTargetData(dev, plain, readback));
    D3DLOCKED_RECT r;
    TRY("Read samples", IDirect3DSurface9_LockRect(readback, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(64*bits/8) && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff/64;
    unsigned max = bits == 16 ? 31 : 255;
    expected = ((max + count/2)/count << (bits == 16 ? 11 : 16)) | ((max*(count-1) + count/2)/count);
    for (unsigned y = 0; ok && y < 64; ++y) {
        const BYTE *row = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < 64; ++x) {
            actual = bits == 16 ? ((const WORD *)row)[x] : ((const DWORD *)row)[x] & 0xffffff;
            if (actual != expected) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock samples", IDirect3DSurface9_UnlockRect(readback));
    return ok || fail(count == 2 ? "Copied 2x samples" : count == 4 ? "Copied 4x samples" : "Copied 9x samples");
}

#undef COPY_RS

static BOOL zcopy_pair(IDirect3DSurface9 *original, D3DFORMAT fmt, D3DMULTISAMPLE_TYPE count)
{
    IDirect3DSurface9 *a = NULL, *b = NULL;
    unsigned w = count ? 64 : width, h = count ? 64 : height;
    operation = "Create depth pair";
    hr = IDirect3DDevice9_CreateDepthStencilSurface(dev, w, h, fmt, count, 0, FALSE, &a, NULL);
    if (SUCCEEDED(hr)) hr = IDirect3DDevice9_CreateDepthStencilSurface(dev, w, h, fmt, count, 0, FALSE, &b, NULL);
    BOOL ok = SUCCEEDED(hr) && (count ? zcopy_ms_pass(a, b, fmt, count, FALSE) :
                               zcopy_pass(a, b, fmt, FALSE) && zcopy_pass(b, a, fmt, TRUE));
    if (ok && (count == D3DMULTISAMPLE_9_SAMPLES || ((zcopy_24f || zcopy_32) && count))) {
        release_surfaces();
        ok = zcopy_ms_pass(b, a, fmt, count, TRUE);
    }
    HRESULT restore = IDirect3DDevice9_SetDepthStencilSurface(dev, original);
    if (a) IDirect3DSurface9_Release(a);
    if (b) IDirect3DSurface9_Release(b);
    if (count) release_surfaces();
    if (ok && FAILED(restore)) { operation = "Restore original Z"; hr = restore; ok = FALSE; }
    return ok;
}

static BOOL zcopy_mode(void)
{
    const D3DFORMAT formats[] = {D3DFMT_D16_LOCKABLE, D3DFMT_D16, D3DFMT_D24X8,
                                 D3DFMT_D24S8, D3DFMT_D24X4S4, D3DFMT_D15S1};
    IDirect3DSurface9 *original;
    TRY("Get original Z", IDirect3DDevice9_GetDepthStencilSurface(dev, &original));
    BOOL ok = TRUE;
    if (zcopy_24f || zcopy_32) {
        D3DFORMAT fmt = zcopy_24f ? D3DFMT_D24FS8 : D3DFMT_D32;
        ok = zcopy_pair(original, fmt, D3DMULTISAMPLE_2_SAMPLES) &&
             zcopy_pair(original, fmt, D3DMULTISAMPLE_4_SAMPLES) &&
             zcopy_pair(original, fmt, D3DMULTISAMPLE_9_SAMPLES) &&
             zcopy_pair(original, fmt, D3DMULTISAMPLE_NONE);
    }
    for (unsigned i = 0; !zcopy_24f && !zcopy_32 && ok && i < sizeof formats / sizeof *formats; ++i) {
        if (zcopy_nine) {
            if (formats[i] != D3DFMT_D16_LOCKABLE)
                ok = zcopy_pair(original, formats[i], D3DMULTISAMPLE_9_SAMPLES);
            continue;
        }
        if ((formats[i] == D3DFMT_D15S1) != zcopy_s1) continue;
        if (formats[i] != D3DFMT_D16_LOCKABLE)
            ok = zcopy_pair(original, formats[i], D3DMULTISAMPLE_2_SAMPLES) &&
                 zcopy_pair(original, formats[i], D3DMULTISAMPLE_4_SAMPLES);
        if (ok) ok = zcopy_pair(original, formats[i], D3DMULTISAMPLE_NONE);
    }
    // Keep two full-size flips per mode for the independent display check.
    if (ok && zcopy_nine) ok = zcopy_pair(original, D3DFMT_D15S1, D3DMULTISAMPLE_NONE);
    IDirect3DSurface9_Release(original);
    return ok;
}
