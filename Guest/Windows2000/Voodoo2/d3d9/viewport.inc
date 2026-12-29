// Check the DDI 9 back buffer after Present without reissuing viewport
// or scissor state. Querying only the runtime misses driver-side resets.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL viewport_test;
static unsigned viewport_frames, viewport_samples;

static BOOL viewport_pixels(unsigned pass)
{
    D3DLOCKED_RECT lock;
    TRY("Lock viewport", IDirect3DSurface9_LockRect(back, &lock, NULL, D3DLOCK_READONLY));
    BOOL ok = lock.pBits && lock.Pitch >= (int)(width * bits / 8) && !(lock.Pitch & (bits / 8 - 1)) &&
              (unsigned)lock.Pitch <= 0x7fffffff / height;
    const char *error = "Viewport pitch";
    static const char *const errors[] = {"Initial scissor", "Scissor after Present",
                                         "Viewport after Present", "Explicit SetRenderTarget"};
    DWORD white = bits == 16 ? 0xffff : 0xffffff;
    for (unsigned y = 0; ok && y < height; ++y) {
        const BYTE *row = (const BYTE *)lock.pBits + y * lock.Pitch;
        for (unsigned x = 0; x < width; ++x) {
            BOOL inside = pass < 2 ? x >= 50 && x < 192 && y >= 71 && y < 168 :
                          pass == 2 ? x >= 16 && x < 272 && y >= 24 && y < 216 : TRUE;
            expected = inside ? white : 0;
            actual = bits == 16 ? ((const WORD *)row)[x] : ((const DWORD *)row)[x] & 0xffffff;
            if (actual != expected) {
                bad_x = x;
                bad_y = y;
                error = errors[pass];
                ok = FALSE;
                break;
            }
        }
    }
    TRY("Unlock viewport", IDirect3DSurface9_UnlockRect(back));
    return ok || fail(error);
}

static BOOL check_viewport(void)
{
    static const struct { float x, y, z; DWORD color; } quad[] = {
        {-1, 1, .75f, 0xffffffff}, {1, 1, .75f, 0xffffffff},
        {-1,-1, .75f, 0xffffffff}, {1,-1, .75f, 0xffffffff}
    };
    D3DVIEWPORT9 vp = {16, 24, 256, 192, .125f, .375f};
    RECT scissor = {50, 71, 192, 168};
    TRY("Viewport buffer", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    TRY("Viewport FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZ | D3DFVF_DIFFUSE));
    TRY("SetViewport", IDirect3DDevice9_SetViewport(dev, &vp));
    TRY("SetScissorRect", IDirect3DDevice9_SetScissorRect(dev, &scissor));
    TRY("Scissor on", IDirect3DDevice9_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, TRUE));
    for (unsigned pass = 0; pass < 4; ++pass) {
        if (!pump(FALSE)) return fail("Cancelled");
        if (pass == 2)
            TRY("Scissor off", IDirect3DDevice9_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, FALSE));
        if (pass == 3) {
            TRY("Scissor on", IDirect3DDevice9_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, TRUE));
            TRY("Depth after reset", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_GREATER));
            TRY("Reselect back", IDirect3DDevice9_SetRenderTarget(dev, 0, back));
        }
        // DISCARD leaves the new page undefined. ColorFill reaches the
        // whole surface, including the border outside the viewport.
        TRY("Viewport fill", IDirect3DDevice9_ColorFill(dev, back, NULL, 0xff000000));
        // Projected depth must stay below 1/2 until the explicit reset.
        TRY("Viewport Z", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_ZBUFFER, 0, .5f, 0));
        TRY("Viewport begin", IDirect3DDevice9_BeginScene(dev));
        HRESULT draw = IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, quad, sizeof quad[0]);
        HRESULT end = IDirect3DDevice9_EndScene(dev);
        TRY("Viewport strip", draw);
        TRY("Viewport end", end);
        if (!viewport_pixels(pass)) return FALSE;
        TRY("Viewport Present", IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL));
        ++viewport_frames;
        viewport_samples += width * height;
    }
    IDirect3DSurface9_Release(back);
    back = NULL;
    TRY("Restore depth", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESS));
    TRY("Scissor off", IDirect3DDevice9_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, FALSE));
    return TRUE;
}
