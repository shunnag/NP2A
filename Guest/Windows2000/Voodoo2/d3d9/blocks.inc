// Sample each level of a block-compressed texture, including 2x2 and
// 1x1 levels, through all three classes of CPU-accessible resource.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DBaseTexture9 *block_local, *block_source;
static DWORD block_base[6];

static const TextureCase *block_format(unsigned i)
{
    return volume_cases + VOLUME_BASE - 5 + i; // DXT1 through DXT5
}

static void release_blocks(void)
{
    if (block_source) IDirect3DBaseTexture9_Release(block_source);
    if (block_local) IDirect3DBaseTexture9_Release(block_local);
    block_source = block_local = NULL;
}

// At level 2 the rectangle is 3x2. Leave one column and two rows
// unused. Put different values there on the UpdateTexture path.
static void block_pattern(BYTE *p, D3DFORMAT format)
{
    // Red endpoints and colour indices. DXT1 uses 013 / 130, with
    // transparent black at 3. DXT2-5 use 012 / 321, red 123 to black.
    BOOL one = format == D3DFMT_DXT1;
    DWORD data[4] = {0, 0, one ? 0xf8000000 : 0x7800, one ? 0x0d34 : 0x1b24};
    if (format == D3DFMT_DXT2 || format == D3DFMT_DXT3)
        data[0] = 0x0eda09cf; // Four-bit alpha, low nibble first.
    if (format == D3DFMT_DXT4) {
        data[0] = 0xb08887f0; // 240 to 135, selectors 012 / 357.
        data[1] = 0x1e;
    }
    if (format == D3DFMT_DXT5) {
        data[0] = 0x90f7e61e; // 30 to 230, selectors 763 / 150.
        data[1] = 2;
    }
    if (block_source) {
        data[3] |= 0xffffc0c0;
        BOOL explicit_alpha = format == D3DFMT_DXT2 || format == D3DFMT_DXT3;
        data[0] |= explicit_alpha ? 0xf000f000 : 0x0e000000;
        data[1] |= explicit_alpha ? 0xffffffff : 0xffffffe0;
    }
    for (unsigned i = one ? 8 : 0; i < 16; ++i) *p++ = (BYTE)(data[i/4] >> (8*(i%4)));
}

static DWORD filtered_block(unsigned row, unsigned x, BOOL alpha)
{
    // Decoded texels, independent of the compressed layout. At V=-1/16
    // the sample lies 3/8 of the way from the last row to the first.
    static const BYTE red[][6] = {{0,255,0, 255,0,0}, {123,0,82, 41,82,0}};
    static const BYTE opacity[][6] = {
        {255,255,0, 255,0,255}, {255,204,153, 170,221,238},
        {240,135,225, 210,180,150}, {255,0,110, 230,190,30}
    };
    const BYTE *t = alpha ? opacity[row > 1 ? row-1 : row] : red[row != 0];
    // U runs from -1 to 0. Add two periods before taking the remainder.
    unsigned pos = 6*x + 83, i = (pos/32)%3, j = (i+1)%3, w = pos%32;
    unsigned a = 3*t[i] + 5*t[i+3], b = 3*t[j] + 5*t[j+3];
    unsigned c = (a*(32-w) + b*w + 128)/256;
    return alpha ? c*0x010101 : c << 16;
}

static unsigned block_color(unsigned pass, unsigned x, unsigned y)
{
    unsigned faces = pass >= BLOCK_FIRST+3 ? 6 : 1;
    unsigned row = ((y+1)*5*faces-1)/SIDE, level = (x%64)/16;
    const TextureCase *c = block_format(row/faces);
    static const BYTE original[6][4] = {
        {0,1,2,0}, {1,2,0,1}, {2,0,1,2}, {0,2,2,1}, {1,0,0,2}, {2,1,1,0}
    };
    unsigned code = original[row%faces][level];
    // The modified block lies in the middle third of a 12x8 texture
    // and in the right half of the sampled span on a cube face.
    unsigned u = x%16;
    if (faces == 1 && bits == 32 && level == 2) return filtered_block(row, u, x >= 64);
    if (!level && (faces == 1 ? u >= 5 && u <= 10 : u >= 8)) code = (code+2)%3;
    DWORD argb = code == 0 ? c->zero : code == 1 ? c->argb : c->ones;
    return x >= 64 ? (argb >> 24)*0x010101 : argb & 0xffffff;
}

static BOOL block_resource(BOOL cube, const TextureCase *c, D3DPOOL pool,
                           DWORD use, IDirect3DBaseTexture9 **out)
{
    if (cube) {
        IDirect3DCubeTexture9 *m = NULL;
        TRY(c->name, IDirect3DDevice9_CreateCubeTexture(dev, cubenpot ? 12 : 8,0,use,c->format,pool,&m,NULL));
        *out = (IDirect3DBaseTexture9 *)m;
    } else {
        IDirect3DTexture9 *m = NULL;
        TRY(c->name, IDirect3DDevice9_CreateTexture(dev, 12,8,0,use,c->format,pool,&m,NULL));
        *out = (IDirect3DBaseTexture9 *)m;
    }
    if (IDirect3DBaseTexture9_GetLevelCount(*out) != 4) return fail("DXT levels");
    return TRUE;
}

static BOOL block_fill(BOOL cube, const TextureCase *c, IDirect3DBaseTexture9 *t, BOOL partial)
{
    BOOL odd = cube && cubenpot;
    unsigned width0 = cube && !odd ? 8 : 12, height0 = odd ? 12 : 8;
    RECT box = odd ? (RECT){8,8,12,12} : (RECT){4,4,8,8};
    const RECT *area = partial ? &box : NULL;
    for (unsigned f = 0; f < (cube ? 6u : 1u); ++f) {
        for (unsigned level = 0; level < (partial ? 1u : 4u); ++level) {
            D3DLOCKED_RECT r;
            if (cube) {
                TRY(c->name, IDirect3DCubeTexture9_LockRect((IDirect3DCubeTexture9 *)t,f,level,&r,area,0));
            } else {
                TRY(c->name, IDirect3DTexture9_LockRect((IDirect3DTexture9 *)t,level,&r,area,0));
            }
            unsigned columns = ((width0 >> level)+3)/4;
            unsigned rows = ((height0 >> level)+3)/4;
            BOOL ok = r.pBits && r.Pitch >= (int)(columns*c->bytes) && r.Pitch <= 8192;
            if (partial) {
                // This NT5 probe never discards or replaces the mapping.
                // Check the pointer before touching an older driver's lock.
                ok = ok && (DWORD)r.pBits - block_base[f] == (odd ? 2u : 1u)*((DWORD)r.Pitch + c->bytes);
                columns = rows = 1;
            } else if (!level) block_base[f] = (DWORD)r.pBits;
            unsigned value = partial ? f+2 : f + level + (f >= 3 && (level&1));
            for (unsigned y = 0; ok && y < rows; ++y) for (unsigned x = 0; x < columns; ++x) {
                BYTE *p = (BYTE *)r.pBits + y*r.Pitch + x*c->bytes;
                if (!cube && bits == 32 && level == 2) block_pattern(p, c->format);
                else texture_unit(p, c, value%3);
            }
            if (cube) {
                TRY(c->name, IDirect3DCubeTexture9_UnlockRect((IDirect3DCubeTexture9 *)t,f,level));
            } else {
                TRY(c->name, IDirect3DTexture9_UnlockRect((IDirect3DTexture9 *)t,level));
            }
            if (!ok) return fail("DXT row pitch or rectangle offset");
        }
    }
    return TRUE;
}

static BOOL draw_blocks(unsigned pass)
{
    BOOL cube = pass >= BLOCK_FIRST+3;
    unsigned faces = cube ? 6 : 1, pool = (pass-BLOCK_FIRST)%3;
    TRY("DXT layout", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE |
        D3DFVF_TEX1 | D3DFVF_TEXCOORDSIZE3(0)));
    TRY("DXT filter", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MIPFILTER,D3DTEXF_POINT));
    for (unsigned k = 0; k < 5; ++k) {
        const TextureCase *c = block_format(k);
        // Exercise both allocation orders. A lightweight destination
        // needs its mip storage even when the source does not exist yet.
        if (pool == 2 && bits == 32 && !block_resource(cube,c,D3DPOOL_SYSTEMMEM,0,&block_source)) return FALSE;
        if (!block_resource(cube,c,pool == 1 ? D3DPOOL_MANAGED : D3DPOOL_DEFAULT,
                            pool ? 0 : D3DUSAGE_DYNAMIC,&block_local)) return FALSE;
        if (pool == 2 && bits == 16 && !block_resource(cube,c,D3DPOOL_SYSTEMMEM,0,&block_source)) return FALSE;
        for (unsigned m = 0; m < 2; ++m) {
            if (!block_fill(cube,c,block_source ? block_source : block_local,m)) return FALSE;
            if (block_source) TRY(c->name, IDirect3DDevice9_UpdateTexture(dev, block_source, block_local));
        }
        TRY("DXT bind", IDirect3DDevice9_SetTexture(dev,0,block_local));
        for (unsigned col = 0; col < 8; ++col) {
            BOOL pattern = !cube && bits == 32 && col%4 == 2;
            if (!cube && bits == 32 && col%4 >= 2) {
                DWORD filter = pattern ? D3DTEXF_LINEAR : D3DTEXF_POINT;
                TRY("DXT mag", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAGFILTER,filter));
                TRY("DXT min", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MINFILTER,filter));
            }
            TRY("DXT channel", IDirect3DDevice9_SetTextureStageState(dev,0,D3DTSS_COLORARG1,
                D3DTA_TEXTURE | (col >= 4 ? D3DTA_ALPHAREPLICATE : 0)));
            TRY("DXT level", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAXMIPLEVEL,col%4));
            for (unsigned f = 0; f < faces; ++f) {
                struct { float x,y,z,rhw; DWORD color; float t[3]; } v[4];
                for (unsigned j = 0; j < 4; ++j) {
                    unsigned row = k*faces + f + (j>>1);
                    v[j].x = (width-SIDE)/2.f + (col+(j&1))*16 - .5f;
                    v[j].y = (height-SIDE)/2.f + row*SIDE/(5*faces) - .5f;
                    v[j].z = .5f;
                    v[j].rhw = 1.f;
                    v[j].color = ~0u;
                    if (cube) {
                        float u = j&1 ? .5f : -.5f, sign = f&1 ? -1.f : 1.f;
                        // For 12x12 sample columns 6..9, row 9.
                        // The right half crosses into the last block.
                        if (cubenpot) u = j&1 ? 2.f/3.f : 0.f;
                        v[j].t[0] = f < 2 ? sign : f < 4 ? u : sign*u;
                        v[j].t[1] = f/2 == 1 ? sign : -.5f;
                        v[j].t[2] = f < 2 ? -sign*u : f < 4 ? sign*.5f : sign;
                    } else {
                        v[j].t[0] = (float)(j&1) - (pattern ? 1.f : 0.f);
                        v[j].t[1] = pattern ? -.0625f : .75f;
                        v[j].t[2] = 0.f;
                    }
                }
                TRY(c->name, IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,v,sizeof v[0]));
            }
        }
        TRY("DXT unbind", IDirect3DDevice9_SetTexture(dev,0,NULL));
        release_blocks();
    }
    TRY("DXT reset arg", IDirect3DDevice9_SetTextureStageState(dev,0,D3DTSS_COLORARG1,D3DTA_TEXTURE));
    TRY("DXT reset level", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAXMIPLEVEL,0));
    TRY("DXT reset mip", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MIPFILTER,D3DTEXF_NONE));
    return TRUE;
}
