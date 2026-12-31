// Exercise real default-pool allocations, independent of the driver's
// memory estimate. Sample both ends, then discard every other texture.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL heap_test;
enum { HEAP_TILES = 40 };

static unsigned heap_rgb(unsigned tile, unsigned right, unsigned pass)
{
    // Expand 5:6:5 to bytes so the same values survive either scanout.
    unsigned step = (pass && (tile & 1) ? 2 : 0) + right;
    unsigned r = (tile*7 + step*11 + 5) & 31;
    unsigned g = (tile*13 + step*19 + 9) & 63;
    unsigned b = (tile*5 + step*3 + (software ? 12 : 3)) & 31;
    return ((r*8 + r/4) << 16) | ((g*4 + g/16) << 8) | (b*8 + b/4);
}

static BOOL heap_write(IDirect3DTexture9 *map, unsigned tile, unsigned side, unsigned pass)
{
    D3DLOCKED_RECT r;
    TRY("Lock heap texture", IDirect3DTexture9_LockRect(map,0,&r,NULL,D3DLOCK_DISCARD));
    BOOL ok = r.pBits && r.Pitch >= (int)(side*4) && !(r.Pitch & 3) && (unsigned)r.Pitch <= 0x7fffffffu/side;
    if (ok) {
        DWORD *row = r.pBits;
        row[0] = 0xff000000 | heap_rgb(tile,0,pass);
        row[(side-1)*(r.Pitch/4)+side-1] = 0xff000000 | heap_rgb(tile,1,pass);
    }
    TRY("Unlock heap texture", IDirect3DTexture9_UnlockRect(map,0));
    return ok || fail("Heap texture pitch");
}

static BOOL heap_draw(IDirect3DTexture9 **maps, unsigned count, unsigned side)
{
    for (unsigned i = 0; i < count; ++i) {
        TRY("Bind heap texture", IDirect3DDevice9_SetTexture(dev,0,(IDirect3DBaseTexture9 *)maps[i]));
        for (unsigned j = 0; j < 2; ++j) {
            float l = (width-640)/2 + (i%8)*80 + 4 + j*36 - .5f;
            float t = (height-480)/2 + (i/8)*96 + 4 - .5f;
            float u = j ? 1-.5f/side : .5f/side;
            Screen quad[4];
            for (unsigned k = 0; k < 4; ++k)
                quad[k] = (Screen){l+36*(k&1),t+88*(k>>1),.5f,1,~0u,u,u};
            TRY("Sample heap corners", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,quad,sizeof *quad));
        }
    }
    return TRUE;
}

static BOOL heap_read(unsigned count, unsigned pass)
{
    D3DLOCKED_RECT r;
    TRY("Lock heap result", IDirect3DSurface9_LockRect(back,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(width*bits/8) && (unsigned)r.Pitch <= 0x7fffffffu/height;
    for (unsigned y = 0; ok && y < height; ++y) {
        const BYTE *row = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < width; ++x) {
            unsigned u = x - (width-640)/2, v = y - (height-480)/2;
            unsigned tile = (v/96)*8 + u/80;
            expected = 0;
            if (u < 640 && v < 480 && tile < count && u%80 >= 4 && u%80 < 76 && v%96 >= 4 && v%96 < 92)
                expected = pack_pixel(heap_rgb(tile,u%80 >= 40,pass));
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
    TRY("Unlock heap result", IDirect3DSurface9_UnlockRect(back));
    return ok || fail("Heap result");
}

static BOOL heap_set(IDirect3DTexture9 **maps, unsigned count, unsigned side)
{
    for (unsigned i = 0; i < count; ++i)
        TRY("Allocate heap texture", IDirect3DDevice9_CreateTexture(dev,side,side,1,D3DUSAGE_DYNAMIC,
            D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,maps+i,NULL));
    unsigned passes = count == HEAP_TILES ? 2 : 1;
    for (unsigned pass = 0; pass < passes; ++pass) {
        if (!pump(FALSE)) return fail("Cancelled");
        for (unsigned i = 0; i < count; ++i)
            if ((!pass || (i & 1)) && !heap_write(maps[i],i,side,pass)) return FALSE;
        TRY("Clear heap result", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff000000,1,0));
        TRY("Begin heap", IDirect3DDevice9_BeginScene(dev));
        BOOL ok = heap_draw(maps,count,side);
        HRESULT done = IDirect3DDevice9_EndScene(dev);
        if (!ok) return FALSE;
        TRY("End heap", done);
        TRY("Unbind heap texture", IDirect3DDevice9_SetTexture(dev,0,NULL));
        if (!heap_read(count,pass)) return FALSE;
        TRY("Present heap", IDirect3DDevice9_Present(dev,NULL,NULL,NULL,NULL));
        ++frames;
    }
    return TRUE;
}

static BOOL heap_mode(void)
{
    TRY("Heap back buffer", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY("No heap depth", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,D3DZB_FALSE));
    TRY("No heap lighting", IDirect3DDevice9_SetRenderState(dev,D3DRS_LIGHTING,FALSE));
    TRY("No heap culling", IDirect3DDevice9_SetRenderState(dev,D3DRS_CULLMODE,D3DCULL_NONE));
    TRY("Heap FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    TRY("Select heap texture", IDirect3DDevice9_SetTextureStageState(dev,0,D3DTSS_COLOROP,D3DTOP_SELECTARG1));
    TRY("Point min", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MINFILTER,D3DTEXF_POINT));
    TRY("Point mag", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAGFILTER,D3DTEXF_POINT));
    // First fill the entire upper heap with two 64 MiB images. Then
    // require a further 32 MiB from the original heap in a fresh run.
    BOOL ok = TRUE;
    for (unsigned i = 0; ok && i < 2; ++i) {
        IDirect3DTexture9 *maps[HEAP_TILES] = {0};
        ok = heap_set(maps,i ? HEAP_TILES : 2,i ? 1024 : 4096);
        for (unsigned k = 0; k < HEAP_TILES; ++k) if (maps[k]) IDirect3DTexture9_Release(maps[k]);
    }
    IDirect3DSurface9_Release(back);
    back = NULL;
    return ok;
}
