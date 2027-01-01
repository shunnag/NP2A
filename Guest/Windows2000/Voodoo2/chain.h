/* Full-screen Direct3D 8/9 flip chains. The oracle follows the order
 * visible through the runtime. It knows neither addresses nor handles.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

static BOOL chain_test, modes_test;
static unsigned chain_frames, chain_pixels;
static const DWORD chain_colors[8] = {
    0xffff0000,0xff00ff00,0xff0000ff,0xffffff00,0xffff00ff,0xff00ffff,0xff000000,0xffffffff
};

// A 64 x 16 strip straddles the left edge of the quad. The display
// copy always uses ARGB. Lockable backs use the native display format.
static BOOL chain_read(ZSurface *page, unsigned frame, BOOL front)
{
    D3DLOCKED_RECT r;
    unsigned bytes = front ? 4 : bits / 8;
    TRY("Lock chain", page->lpVtbl->LockRect(page, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(width * bytes) && !(r.Pitch & (bytes - 1)) &&
              (unsigned)r.Pitch <= 0x7fffffffu/height;
    // In the mode sweep sample the right and bottom edges, including
    // the very last pixel. A padded or stale pitch must not go unnoticed.
    unsigned top = modes_test ? height - 16 : 40;
    unsigned edge = modes_test ? width - 64 : 64;
    for (aa_y = top; ok && aa_y < top + 16; ++aa_y) {
        const BYTE *row = (const BYTE *)r.pBits + aa_y * r.Pitch;
        for (aa_x = edge - 32; aa_x < edge + (modes_test ? 64 : 32); ++aa_x) {
            DWORD rgb = chain_colors[frame] ^ (aa_x < edge ? 0 : 0xffffff);
            expected = bytes == 4 ? rgb & 0xffffff :
                       ((rgb>>8)&0xf800) | ((rgb>>5)&0x7e0) | ((rgb>>3)&31);
            actual = bytes == 4 ? ((const DWORD *)row)[aa_x] & 0xffffff : ((const WORD *)row)[aa_x];
            if (expected != actual) {
                page->lpVtbl->UnlockRect(page);
                return aa_error(front ? "Visible page" : "Back page");
            }
            ++chain_pixels;
        }
    }
    TRY("Unlock chain", page->lpVtbl->UnlockRect(page));
    return ok || aa_error("Chain pitch");
}

static BOOL chain_surface(unsigned index, ZSurface **out)
{
#if DIRECT3D_VERSION >= 0x0900
    AA_CALL(GetBackBuffer, 0, index, D3DBACKBUFFER_TYPE_MONO, out);
#else
    AA_CALL(GetBackBuffer, index, D3DBACKBUFFER_TYPE_MONO, out);
#endif
    return TRUE;
}

static BOOL chain_back(unsigned index, unsigned frame)
{
    ZSurface *page;
    if (!chain_surface(index, &page)) return FALSE;
    BOOL ok = chain_read(page, frame, FALSE);
    page->lpVtbl->Release(page);
    return ok;
}

static BOOL chain_select(unsigned index)
{
    ZSurface *page;
    if (!chain_surface(index, &page)) return FALSE;
#if DIRECT3D_VERSION >= 0x0900
    hr = dev->lpVtbl->SetRenderTarget(dev, 0, page);
#else
    ZSurface *z = NULL;
    hr = bits == 16 ? dev->lpVtbl->GetDepthStencilSurface(dev, &z) : S_OK;
    if (SUCCEEDED(hr)) hr = dev->lpVtbl->SetRenderTarget(dev, page, z);
    if (z) z->lpVtbl->Release(z);
#endif
    page->lpVtbl->Release(page);
    operation = "Select back page";
    return SUCCEEDED(hr);
}

static BOOL chain_mode(ZApi *api, unsigned backs)
{
    BOOL depth = bits == 16;
    D3DPRESENT_PARAMETERS p = {
        .BackBufferWidth=width,.BackBufferHeight=height,.BackBufferCount=backs,
        .BackBufferFormat=bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8,
        .SwapEffect=D3DSWAPEFFECT_FLIP,.hDeviceWindow=window,.Flags=D3DPRESENTFLAG_LOCKABLE_BACKBUFFER,
        .EnableAutoDepthStencil=depth,.AutoDepthStencilFormat=D3DFMT_D16
    };
    aa_count = 1;
    if (!aa_open(api, &p)) return FALSE;
    AA_STATE(ZENABLE,depth);
    AA_STATE(DITHERENABLE,FALSE);
    for (unsigned i = 0; i < 8; ++i) {
        if (!pump(FALSE)) return aa_error("Cancelled");
        // Before Present, index zero receives frame i and index j
        // will receive i+j. Ignore pages with no prior contents.
        for (unsigned j = 0; j < backs; ++j) {
            if (i+j > backs && !chain_back(j, i+j-backs-1)) return FALSE;
        }
        // Visit each back directly before and after the first flip.
        // This includes the former primary. The other six frames
        // exercise automatic rotation without SetRenderTarget.
        unsigned count = i < 2 ? backs : 1;
        for (unsigned k = count; k; --k) {
            if (count > 1 && !chain_select(k-1)) return FALSE;
            DWORD rgb = chain_colors[i + 3*(k-1)];
            AA_CALL(Clear, 0, NULL, D3DCLEAR_TARGET | (depth ? D3DCLEAR_ZBUFFER : 0), rgb, 1.f, 0);
            TRY("Begin chain", dev->lpVtbl->BeginScene(dev));
            if (!aa_draw(64,32,.25f,rgb^0xffffff,FALSE)) return FALSE;
            TRY("End chain", dev->lpVtbl->EndScene(dev));
        }
        for (unsigned j = 0; j < count; ++j) if (!chain_back(j, i + 3*j)) return FALSE;
        AA_CALL(Present, NULL, NULL, NULL, NULL);
        if (!aa_capture() || !chain_read(aa_front, i, TRUE)) return FALSE;
        ++chain_frames;
    }
    aa_front->lpVtbl->Release(aa_front);
    aa_front = NULL;
    return TRUE;
}

static BOOL game_mode(ZApi *api, unsigned frame)
{
    D3DFORMAT color = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
#if DIRECT3D_VERSION >= 0x0900
    UINT count = api->lpVtbl->GetAdapterModeCount(api, 0, color);
#else
    UINT count = api->lpVtbl->GetAdapterModeCount(api, 0);
#endif
    BOOL found = FALSE;
    for (UINT i = 0; i < count; ++i) {
        D3DDISPLAYMODE m;
#if DIRECT3D_VERSION >= 0x0900
        TRY("Enumerate modes", api->lpVtbl->EnumAdapterModes(api, 0, color, i, &m));
#else
        TRY("Enumerate modes", api->lpVtbl->EnumAdapterModes(api, 0, i, &m));
#endif
        if (m.Width == width && m.Height == height && m.Format == color) { found = TRUE; break; }
    }
    if (!found) return aa_error("Missing mode");
    D3DPRESENT_PARAMETERS p = {
        .BackBufferWidth=width,.BackBufferHeight=height,.BackBufferCount=1,.BackBufferFormat=color,
        .SwapEffect=D3DSWAPEFFECT_FLIP,.hDeviceWindow=window,.Flags=D3DPRESENTFLAG_LOCKABLE_BACKBUFFER
    };
    if (!aa_open(api, &p)) return FALSE;
    D3DDISPLAYMODE current;
#if DIRECT3D_VERSION >= 0x0900
    AA_CALL(GetDisplayMode, 0, &current);
#else
    AA_CALL(GetDisplayMode, &current);
#endif
    if (current.Width != width || current.Height != height || current.Format != color)
        return aa_error("Wrong display mode");
    if (!pump(FALSE)) return aa_error("Cancelled");
    AA_STATE(ZENABLE,FALSE);
    AA_STATE(DITHERENABLE,FALSE);
    DWORD rgb = chain_colors[frame];
    AA_CALL(Clear, 0, NULL, D3DCLEAR_TARGET, rgb, 1.f, 0);
    TRY("Begin mode", dev->lpVtbl->BeginScene(dev));
    if (!aa_draw(width - 64, height - 64, .25f, rgb ^ 0xffffff, FALSE)) return FALSE;
    TRY("End mode", dev->lpVtbl->EndScene(dev));
    if (!chain_back(0, frame)) return FALSE;
    AA_CALL(Present, NULL, NULL, NULL, NULL);
    if (!aa_capture() || !chain_read(aa_front, frame, TRUE)) return FALSE;
    aa_front->lpVtbl->Release(aa_front);
    aa_front = NULL;
    ++chain_frames;
    return TRUE;
}

static BOOL game_modes(ZApi *api)
{
    // An independent list, ending on the usual desktop size.
    static const unsigned sizes[][2] = {
        {320,200},{320,240},{400,256},{400,300},{512,256},{512,384},{640,200},
        {640,350},{640,400},{640,480},{800,600},{856,480},{960,720},{1024,768}
    };
    aa_count = 1;
    for (unsigned i = 0; i < 2 * sizeof sizes / sizeof sizes[0]; ++i) {
        width = sizes[i/2][0];
        height = sizes[i/2][1];
        bits = i & 1 ? 32 : 16;
        if (!game_mode(api, i & 7)) return FALSE;
    }
    return TRUE;
}
