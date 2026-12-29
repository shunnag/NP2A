// Both sizes end in 1x1x2 and 1x1x1. Keep the managed copy over
// five resets, modifying a small region on every mode switch.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVolumeTexture9 *managed_volume, *local_volume, *source_volume;
static IDirect3DPixelShader9 *volume_shader;
static DWORD changed_volume;

static void release_volumes(void)
{
    if (source_volume) IDirect3DVolumeTexture9_Release(source_volume);
    if (local_volume) IDirect3DVolumeTexture9_Release(local_volume);
    source_volume = local_volume = NULL;
}

static BOOL check_volumes(IDirect3D9 *api, D3DFORMAT desktop)
{
    DWORD types = D3DPTEXTURECAPS_VOLUMEMAP | D3DPTEXTURECAPS_MIPVOLUMEMAP;
    DWORD filters = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MAGFPOINT |
                    D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFLINEAR |
                    D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR;
    DWORD modes = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_BORDER;
    if (volnpot && ((caps.TextureCaps & D3DPTEXTURECAPS_VOLUMEMAP_POW2) || caps.MaxVolumeExtent < 20))
        return fail("NPOT volume caps");
    if ((caps.TextureCaps & types) != types || caps.MaxVolumeExtent < 16 ||
        (caps.VolumeTextureFilterCaps & filters) != filters || (caps.VolumeTextureAddressCaps & modes) != modes)
        return fail("Volume caps");
    TRY("ARGB volume", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
        0, D3DRTYPE_VOLUMETEXTURE, D3DFMT_A8R8G8B8));
    TRY("Dynamic XRGB volume", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
        D3DUSAGE_DYNAMIC, D3DRTYPE_VOLUMETEXTURE, D3DFMT_X8R8G8B8));
    return TRUE;
}

static BOOL fill_volume(IDirect3DVolumeTexture9 *tex, BOOL partial)
{
    if (IDirect3DVolumeTexture9_GetLevelCount(tex) != 5) return fail("Volume mip count");
    D3DBOX dirty = {.Left=4, .Top=1, .Front=8, .Right=5, .Bottom=3, .Back=10};
    if (volnpot) dirty = (D3DBOX){.Left=10, .Top=6, .Front=18, .Right=11, .Bottom=7, .Back=19};
    if (partial) changed_volume = changed_volume == 0xe01870 ? 0x60d0c0 : 0xe01870;
    for (unsigned level = 0; level < (partial ? 1u : 5u); ++level) {
        unsigned w = (volnpot ? 11u : 8u) >> level, h = (volnpot ? 7u : 4u) >> level;
        unsigned d = (volnpot ? 19u : 16u) >> level;
        if (!w) w = 1;
        if (!h) h = 1;
        D3DVOLUME_DESC desc;
        TRY("Volume level", IDirect3DVolumeTexture9_GetLevelDesc(tex, level, &desc));
        if (desc.Width != w || desc.Height != h || desc.Depth != d) return fail("Volume dimensions");
        D3DLOCKED_BOX b;
        TRY("Lock volume", IDirect3DVolumeTexture9_LockBox(tex, level, &b, partial ? &dirty : NULL, 0));
        BOOL ok = b.pBits && b.RowPitch >= (int)w*4 && b.RowPitch <= 8192 && !(b.RowPitch & 3) &&
                  b.SlicePitch >= b.RowPitch*(int)h && b.SlicePitch <= 32768 && !(b.SlicePitch & 3);
        if (partial) { w = 1; h = d = volnpot ? 1 : 2; }
        for (unsigned z = 0; ok && z < d; ++z) for (unsigned y = 0; y < h; ++y) {
            DWORD *row = (DWORD *)((BYTE *)b.pBits + z*b.SlicePitch + y*b.RowPitch);
            for (unsigned x = 0; x < w; ++x) {
                unsigned location = volnpot ? (12*y+x)*0x200 + z*10 : (8*y+x)*0x800 + z*16;
                // Red identifies the mip, green marks slice zero and
                // blue marks the first quarter of each W period.
                if (volaniso) location = (!z ? 0x4000 : 0) + (z < d/4 ? 0xc0 : 0);
                row[x] = 0xff000000 | (partial ? changed_volume : (level+1)*0x200000 + location);
            }
        }
        TRY("Unlock volume", IDirect3DVolumeTexture9_UnlockBox(tex, level));
        if (!ok) return fail("Volume pitches");
    }
    return TRUE;
}

static unsigned volume_color(unsigned pass, unsigned x, unsigned y)
{
    if (volaniso) {
        static const unsigned colors[] = {0xa04000,0x802000,0x601030,0x400830,0x200430,0x500c30};
        return colors[volfallback ? 0 : pass - VOL_DYNAMIC];
    }
    if (volnpot) {
        if (pass == VOL_LINEAR) return x < SIDE/2 ? 0x20a740 : 0x20525a;
        if (pass == VOL_MIP) return 0x600000 + (x & 3)*10;
        if (pass == VOL_SYSTEM) return 0x800000 + (x >= SIDE/2 ? 10 : 0);
        unsigned u = (2*x+1)*11/(2*SIDE), v = (2*y+1)*7/(2*SIDE), w = (2*x+1)*19/(2*SIDE);
        if (pass != VOL_DYNAMIC && changed_volume && u == 10 && v == 6 && w == 18) return changed_volume;
        return 0x200000 + (12*v+u)*0x200 + w*10;
    }
    if (pass == VOL_LINEAR) return x < SIDE/2 ? 0x209040 : 0x202478;
    if (pass == VOL_MIP) return 0x600000 + (x & 3)*16;
    if (pass == VOL_SYSTEM) return 0x800000 + (x >= SIDE/2 ? 16 : 0);
    if (pass != VOL_DYNAMIC && changed_volume && x >= 64 && x < 80 && y >= 32 && y < 96)
        return changed_volume;
    return 0x200000 + (y/32)*0x4000 + (x/16)*0x800 + (x/8)*16;
}

static BOOL draw_volume_span(unsigned pass, unsigned unit)
{
    // One pixel spans all 16 slices. The last pass also moves 12
    // texels along U. Length 20 / 10 taps selects mip 1 before bias.
    static const DWORD limits[] = {1,2,4,8,16,10};
    TRY("Volume mag", IDirect3DDevice9_SetSamplerState(dev,unit,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR));
    TRY("Volume min", IDirect3DDevice9_SetSamplerState(dev,unit,D3DSAMP_MINFILTER,D3DTEXF_ANISOTROPIC));
    TRY("Volume limit", IDirect3DDevice9_SetSamplerState(dev,unit,D3DSAMP_MAXANISOTROPY,limits[pass-VOL_DYNAMIC]));
    TRY("Volume mip", IDirect3DDevice9_SetSamplerState(dev,unit,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR));
    TRY("Volume bias", IDirect3DDevice9_SetSamplerState(dev,unit,D3DSAMP_MIPMAPLODBIAS,pass == VOL_LINEAR ? 0x3f000000 : 0));
    TRY("Volume W", IDirect3DDevice9_SetSamplerState(dev,unit,D3DSAMP_ADDRESSW,D3DTADDRESS_WRAP));
    for (unsigned i = 0; i < 2; ++i) {
        struct { float x,y,z,rhw; DWORD color; float u,v,w; } v[4];
        for (unsigned j = 0; j < 4; ++j) {
            float a = (float)(j & 1), b = (float)(j >> 1);
            float t = i ? -b*(SIDE/2) : a*SIDE;
            v[j].x = (width-SIDE)/2.f + a*SIDE - .5f;
            v[j].y = (height-SIDE)/2.f + (i+b)*(SIDE/2) - .5f;
            v[j].z = .5f;
            v[j].rhw = 1;
            v[j].color = 0xffffffff;
            v[j].u = pass == VOL_LINEAR ? 1.5f*t : .5f;
            v[j].v = .5f;
            v[j].w = t;
        }
        TRY("Draw volume span", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,v,sizeof v[0]));
    }
    TRY("Reset volume bias", IDirect3DDevice9_SetSamplerState(dev,unit,D3DSAMP_MIPMAPLODBIAS,0));
    TRY("Reset volume limit", IDirect3DDevice9_SetSamplerState(dev,unit,D3DSAMP_MAXANISOTROPY,1));
    return TRUE;
}

static BOOL draw_volume(unsigned pass)
{
    static const DWORD shader[] = {
        D3DPS_VERSION(2,0),
        0x0200001f,0x80000000,0xb0070000, // dcl t0.xyz
        0x0200001f,0xa0000000,0xa00f080f, // dcl_volume s15
        0x03000042,0x800f0000,0xb0e40000,0xa0e4080f,
        0x02000001,0x800f0800,0x80e40000, D3DSIO_END
    };
    unsigned vw = volnpot ? 11 : 8, vh = volnpot ? 7 : 4, vd = volnpot ? 19 : 16;
    if (volaniso || pass == VOL_DYNAMIC) {
        TRY("Dynamic volume", IDirect3DDevice9_CreateVolumeTexture(dev, vw,vh,vd,0, D3DUSAGE_DYNAMIC,
            D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &local_volume, NULL));
        if (!fill_volume(local_volume,FALSE)) return FALSE;
    } else if (pass == VOL_SYSTEM) {
        TRY("Staging volume", IDirect3DDevice9_CreateVolumeTexture(dev, vw,vh,vd,0, 0, D3DFMT_A8R8G8B8,
            D3DPOOL_SYSTEMMEM, &source_volume, NULL));
        TRY("Local volume", IDirect3DDevice9_CreateVolumeTexture(dev, vw,vh,vd,0, 0, D3DFMT_A8R8G8B8,
            D3DPOOL_DEFAULT, &local_volume, NULL));
        if (!fill_volume(source_volume,FALSE)) return FALSE;
        TRY("Update volume", IDirect3DDevice9_UpdateTexture(dev, (IDirect3DBaseTexture9 *)source_volume,
            (IDirect3DBaseTexture9 *)local_volume));
    } else if (!managed_volume) {
        TRY("Managed volume", IDirect3DDevice9_CreateVolumeTexture(dev, vw,vh,vd,0, 0, D3DFMT_A8R8G8B8,
            D3DPOOL_MANAGED, &managed_volume, NULL));
        if (!fill_volume(managed_volume,FALSE)) return FALSE;
    } else if (pass == VOL_DIRTY && !fill_volume(managed_volume,TRUE)) return FALSE;

    unsigned unit = pass >= VOL_DIRTY ? 15 : 0;
    if (unit && !volume_shader)
        TRY("Volume shader", IDirect3DDevice9_CreatePixelShader(dev, shader, &volume_shader));
    TRY("Volume FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1 |
        D3DFVF_TEXCOORDSIZE3(0)));
    TRY("Volume program", IDirect3DDevice9_SetPixelShader(dev, unit ? volume_shader : NULL));
    TRY("Bind volume", IDirect3DDevice9_SetTexture(dev, unit,
        (IDirect3DBaseTexture9 *)(local_volume ? local_volume : managed_volume)));
    BOOL linear = pass == VOL_LINEAR;
    if (volaniso) {
        if (!draw_volume_span(pass,unit)) return FALSE;
    } else {
        DWORD filter = linear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
        TRY("Volume mag", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_MAGFILTER, filter));
        TRY("Volume min", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_MINFILTER, filter));
        TRY("Volume mip", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_MIPFILTER, D3DTEXF_POINT));
        TRY("Volume finest", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_MAXMIPLEVEL, pass == VOL_SYSTEM ? 3 : 0));
        TRY("Volume W", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_ADDRESSW,
            linear ? D3DTADDRESS_BORDER : D3DTADDRESS_WRAP));
        TRY("Volume border", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_BORDERCOLOR, 0xff20fc80));
        for (unsigned i = 0; i <= (unsigned)linear; ++i) {
            struct { float x,y,z,rhw; DWORD color; float u,v,w; } v[4];
            for (unsigned j = 0; j < 4; ++j) {
                float a = (float)(j & 1), b = (float)(j >> 1);
                v[j].x = (width-SIDE)/2.f + (linear ? (i+a)*64.f : a*SIDE) - .5f;
                v[j].y = (height-SIDE)/2.f + b*SIDE - .5f;
                v[j].z = .5f;
                v[j].rhw = 1;
                v[j].color = 0xffffffff;
                v[j].u = linear ? (volnpot ? .5f : .125f) : pass == VOL_MIP ? .25f : a;
                v[j].v = linear ? (volnpot ? .5f : .25f) : pass == VOL_MIP ? .5f : b;
                v[j].w = linear ? .5f*i : pass == VOL_MIP ? 32.f*a : a;
                if (volnpot && pass == VOL_DYNAMIC) v[j].w -= 1.f;
            }
            TRY("Draw volume", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof v[0]));
        }
    }
    TRY("Unbind volume", IDirect3DDevice9_SetTexture(dev, unit, NULL));
    TRY("Reset volume mip", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Reset finest", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_MAXMIPLEVEL, 0));
    TRY("Reset border", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_BORDERCOLOR, 0));
    if (linear || volaniso) {
        // The later 2D TEXLDP probe also uses s15 at a texel edge.
        TRY("Reset mag", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
        TRY("Reset min", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_MINFILTER, D3DTEXF_POINT));
        TRY("Reset W", IDirect3DDevice9_SetSamplerState(dev, unit, D3DSAMP_ADDRESSW, D3DTADDRESS_WRAP));
    }
    TRY("Reset volume shader", IDirect3DDevice9_SetPixelShader(dev, NULL));
    return TRUE;
}
