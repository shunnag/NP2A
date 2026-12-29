// Volume rows in RGB, luminance, alpha and block-compressed formats.
// Seven formats per group. Each row shows RGB and alpha for 16 or 9 slices
// at level zero, then all slices of each of the four smaller levels.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static const TextureCase volume_cases[] = {
    {D3DFMT_R5G6B5,   2, 0x07e0,     0xff00ff00, 0xff000000, ~0u, "R5G6B5"},
    {D3DFMT_X1R5G5B5, 2, 0x03e0,     0xff00ff00, 0xff000000, ~0u, "X1R5G5B5"},
    {D3DFMT_A1R5G5B5, 2, 0x83e0,     0xff00ff00, 0,          ~0u, "A1R5G5B5"},
    {D3DFMT_A4R4G4B4, 2, 0x80f0,     0x8800ff00, 0,          ~0u, "A4R4G4B4"},
    {D3DFMT_X8R8G8B8, 4, 0x00443322, 0xff443322, 0xff000000, ~0u, "X8R8G8B8"},
    {D3DFMT_A8R8G8B8, 4, 0x88443322, 0x88443322, 0,          ~0u, "A8R8G8B8"},
    {D3DFMT_DXT1,     8, 0xf800,     0xffff0000, 0,          ~0u, "DXT1"},
    {D3DFMT_DXT2,    16, 0x7800,     0x887b0000, 0,          ~0u, "DXT2"},
    {D3DFMT_DXT3,    16, 0xf800,     0x88ff0000, 0,          ~0u, "DXT3"},
    {D3DFMT_DXT4,    16, 0x7800,     0x887b0000, 0,          ~0u, "DXT4"},
    {D3DFMT_DXT5,    16, 0xf800,     0x88ff0000, 0,          ~0u, "DXT5"}
};
enum { VOLUME_BASE = sizeof volume_cases / sizeof *volume_cases, VOLUME_STRIPS = 7 };
_Static_assert(VOLUME_BASE + CHANNEL_CASES == 3 * VOLUME_STRIPS, "volume groups");

static const TextureCase *volume_case(unsigned i)
{
    return i < VOLUME_BASE ? volume_cases + i : channel_cases + i - VOLUME_BASE;
}

static BOOL check_volume_formats(IDirect3D9 *api, D3DFORMAT desktop)
{
    for (unsigned i = 0; i < VOLUME_BASE + CHANNEL_CASES; ++i) {
        const TextureCase *c = volume_case(i);
        TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
            0, D3DRTYPE_VOLUMETEXTURE, c->format));
        TRY(c->name, IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
            D3DUSAGE_DYNAMIC, D3DRTYPE_VOLUMETEXTURE, c->format));
    }
    if (SUCCEEDED(IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                  0, D3DRTYPE_VOLUMETEXTURE, D3DFMT_D16))) return fail("Depth volume");
    return TRUE;
}

static void texture_unit(BYTE *p, const TextureCase *c, unsigned value)
{
    DWORD bits = value == 0 ? 0 : value == 1 ? c->texel : ~0u;
    if (c->bytes <= 4) {
        for (unsigned j = 0; j < c->bytes; ++j) p[j] = (BYTE)(bits >> (j*8));
        return;
    }
    // Select colour endpoint zero throughout, except for transparent DXT1.
    for (unsigned j = 0; j < c->bytes; ++j) p[j] = 0;
    if (c->bytes == 16) {
        BYTE a = value == 1 ? 0x88 : (BYTE)bits;
        if (c->format == D3DFMT_DXT2 || c->format == D3DFMT_DXT3) {
            for (unsigned j = 0; j < 8; ++j) p[j] = a;
        } else p[0] = a;
        p += 8;
    } else if (!value) {
        p[4] = p[5] = p[6] = p[7] = 255;
    }
    p[0] = (BYTE)bits;
    p[1] = (BYTE)(bits >> 8);
}

static const unsigned volume_pattern[] = {0, 1, 2, 1};

static BOOL fill_volume_format(IDirect3DVolumeTexture9 *tex, const TextureCase *c)
{
    if (IDirect3DVolumeTexture9_GetLevelCount(tex) != 5) return fail("Volume format levels");
    for (unsigned i = 0; i < 5; ++i) {
        unsigned w = (volnpot ? 12u : 8u) >> i, h = (volnpot ? 20u : 8u) >> i;
        unsigned d = (volnpot ? 9u : 16u) >> i;
        if (!w) w = 1;
        if (!h) h = 1;
        if (!d) d = 1;
        D3DVOLUME_DESC desc;
        TRY(c->name, IDirect3DVolumeTexture9_GetLevelDesc(tex, i, &desc));
        if (desc.Width != w || desc.Height != h || desc.Depth != d) return fail("Volume format dimensions");
        unsigned groups = c->bytes > 4 ? (w+3)/4 : w;
        unsigned rows = c->bytes > 4 ? (h+3)/4 : h;
        D3DLOCKED_BOX b;
        TRY(c->name, IDirect3DVolumeTexture9_LockBox(tex, i, &b, NULL, 0));
        BOOL ok = b.pBits && b.RowPitch >= (int)(groups*c->bytes) && b.RowPitch <= 8192 &&
                  b.SlicePitch >= b.RowPitch*(int)rows && b.SlicePitch <= 65536;
        for (unsigned z = 0; ok && z < d; ++z) for (unsigned y = 0; y < rows; ++y) {
            BYTE *row = (BYTE *)b.pBits + z*b.SlicePitch + y*b.RowPitch;
            for (unsigned x = 0; x < groups; ++x)
                texture_unit(row + x*c->bytes, c, i == 4 ? 2 : volume_pattern[(z + 2*y + x + i) & 3]);
        }
        TRY(c->name, IDirect3DVolumeTexture9_UnlockBox(tex, i));
        if (!ok) return fail("Volume format pitches");
    }
    return TRUE;
}

// Touch just one 4x4 block in each of four consecutive slices. In the
// system-memory pass the full chain has already been uploaded once.
static BOOL patch_volume_format(IDirect3DVolumeTexture9 *tex, const TextureCase *c)
{
    D3DBOX box = {.Left=4,.Top=4,.Front=4,.Right=8,.Bottom=8,.Back=8};
    if (volnpot) box = (D3DBOX){.Left=8,.Top=16,.Front=5,.Right=12,.Bottom=20,.Back=9};
    D3DLOCKED_BOX b;
    TRY(c->name, IDirect3DVolumeTexture9_LockBox(tex, 0, &b, &box, 0));
    unsigned n = c->bytes > 4 ? 1 : 4;
    BOOL ok = b.pBits && b.RowPitch >= (int)((box.Right/4)*n*c->bytes) && b.RowPitch <= 8192 &&
              b.SlicePitch >= b.RowPitch*(int)((box.Bottom/4)*n) && b.SlicePitch <= 65536;
    for (unsigned z = 0; ok && z < 4; ++z) for (unsigned y = 0; y < n; ++y) {
        BYTE *row = (BYTE *)b.pBits + z*b.SlicePitch + y*b.RowPitch;
        for (unsigned x = 0; x < n; ++x) texture_unit(row + x*c->bytes,c,z&1 ? 0 : 2);
    }
    TRY(c->name, IDirect3DVolumeTexture9_UnlockBox(tex, 0));
    return ok || fail("Volume box pitch");
}

static unsigned volume_format_color(unsigned pass, unsigned x, unsigned y)
{
    unsigned row = y >= 108 ? 6 : y/18;
    const TextureCase *c = volume_case((pass-VFMT_FIRST)%3 * VOLUME_STRIPS + row);
    unsigned col = x < 64 ? x/32 : x/16 - 2;
    unsigned level = col < 2 ? 0 : col-1;
    unsigned z = col < 2 ? (x%32)/2 : (x%16) >> level;
    // Independently locate the sample in the raw image or a DXT block.
    unsigned offset = 0;
    if (!level) offset = c->bytes > 4 ? 3 : 18;
    if (col == 2 && c->bytes <= 4) offset = 9;
    if (col == 3 && c->bytes <= 4) offset = 3;
    if (volnpot) {
        // UV = 7/8. W runs from 0 to 1 across each of the six strips.
        static const unsigned depth[] = {9,4,2,1,1};
        static const unsigned raw[] = {44,21,10,2,0}, blocks[] = {10,5,2,0,0};
        offset = c->bytes > 4 ? blocks[level] : raw[level];
        unsigned span = col < 2 ? 32 : 16;
        z = (2*(x%span)+1)*depth[level]/(2*span);
    }
    unsigned k = col == 5 ? 2 : volume_pattern[(offset + z + level) % 4];
    unsigned front = volnpot ? 5 : 4;
    if (!level && z >= front && z < front+4) k = (z-front)&1 ? 0 : 2;
    DWORD argb = k == 0 ? c->zero : k == 1 ? c->argb : c->ones;
    return col == 1 ? (argb >> 24)*0x010101 : argb & 0xffffff;
}

static BOOL draw_volume_formats(unsigned pass)
{
    unsigned group = (pass-VFMT_FIRST)%3, pool = (pass-VFMT_FIRST)/3;
    unsigned vw = volnpot ? 12 : 8, vh = volnpot ? 20 : 8, vd = volnpot ? 9 : 16;
    TRY("Volume format layout", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE |
        D3DFVF_TEX1 | D3DFVF_TEXCOORDSIZE3(0)));
    TRY("Volume format sampler", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_POINT));
    for (unsigned i = 0; i < VOLUME_STRIPS; ++i) {
        const TextureCase *c = volume_case(group*VOLUME_STRIPS+i);
        if (pool == 2) {
            TRY(c->name, IDirect3DDevice9_CreateVolumeTexture(dev, vw,vh,vd,0, 0, c->format,
                D3DPOOL_SYSTEMMEM, &source_volume, NULL));
            if (!fill_volume_format(source_volume, c)) return FALSE;
        }
        TRY(c->name, IDirect3DDevice9_CreateVolumeTexture(dev, vw,vh,vd,0, pool ? 0 : D3DUSAGE_DYNAMIC,
            c->format, pool == 1 ? D3DPOOL_MANAGED : D3DPOOL_DEFAULT, &local_volume, NULL));
        if (pool == 2) {
            TRY(c->name, IDirect3DDevice9_UpdateTexture(dev, (IDirect3DBaseTexture9 *)source_volume,
                (IDirect3DBaseTexture9 *)local_volume));
        } else if (!fill_volume_format(local_volume, c)) return FALSE;
        if (!patch_volume_format(pool == 2 ? source_volume : local_volume, c)) return FALSE;
        if (pool == 2) {
            TRY(c->name, IDirect3DDevice9_UpdateTexture(dev, (IDirect3DBaseTexture9 *)source_volume,
                (IDirect3DBaseTexture9 *)local_volume));
        }
        TRY(c->name, IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)local_volume));
        for (unsigned col = 0; col < 6; ++col) {
            TRY("Volume RGB or alpha", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1,
                D3DTA_TEXTURE | (col == 1 ? D3DTA_ALPHAREPLICATE : 0)));
            TRY("Volume mip level", IDirect3DDevice9_SetSamplerState(dev, 0,
                D3DSAMP_MAXMIPLEVEL, col < 2 ? 0 : col-1));
            struct { float x,y,z,rhw; DWORD color; float u,v,w; } v[4];
            for (unsigned k = 0; k < 4; ++k) {
                unsigned dy = 18*(i+(k>>1));
                unsigned dx = col < 2 ? (col+(k&1))*32 : (col+2+(k&1))*16;
                v[k].x = (width-SIDE)/2.f + dx - .5f;
                v[k].y = (height-SIDE)/2.f + (dy == 18*VOLUME_STRIPS ? SIDE : dy) - .5f;
                v[k].z = .5f;
                v[k].rhw = 1.f;
                v[k].color = 0xffffffff;
                v[k].u = v[k].v = volnpot ? .875f : .75f;
                v[k].w = (float)(k & 1);
            }
            TRY(c->name, IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof v[0]));
        }
        TRY("Unbind volume format", IDirect3DDevice9_SetTexture(dev, 0, NULL));
        release_volumes();
    }
    TRY("Restore volume mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Restore volume level", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, 0));
    return TRUE;
}
