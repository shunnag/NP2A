/* Full-screen Direct3D 8/9 flip chains. The oracle follows the order
 * visible through the runtime. It knows neither addresses nor handles.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

static BOOL chain_test;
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
    for (aa_y = 40; ok && aa_y < 56; ++aa_y) {
        const BYTE *row = (const BYTE *)r.pBits + aa_y * r.Pitch;
        for (aa_x = 32; aa_x < 96; ++aa_x) {
            DWORD rgb = chain_colors[frame] ^ (aa_x < 64 ? 0 : 0xffffff);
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
