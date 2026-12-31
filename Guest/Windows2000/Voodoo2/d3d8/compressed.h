/* Direct3D 8 managed DXT textures, down to the 1x1 mip. Use only D3D
 * entry points and observe the locked pitch returned by the runtime.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL transparent(unsigned image, unsigned mip)
{
    return image == 5 || (image == 2 && !mip) || (image == 4 && mip == 1);
}

// The two visible rows of an 8x2 mip use selectors 0123 and 3210.
// Transpose the pattern for 2x8. Change only the padding between modes.
static void tail_pattern(DWORD *block, BOOL tall, BOOL second)
{
    block[0] = second ? 0x001f : 0xf800; // Blue or red to black.
    block[1] = tall ? 0x0306090c : 0x00001be4;
    if (width == 800) block[1] |= tall ? 0x50505050 : 0x55550000;
}

static DWORD tail_color(unsigned along, unsigned across)
{
    // At texel centres along the long side. On the short side,
    // 2 * ((pixel + .5) / 8 - 1/8) - .5 = (2 * pixel - 5) / 8.
    // Wrap over two texels. The weight of the second rises and falls.
    static const unsigned first[] = {255, 0, 170, 85};
    static const unsigned weight[] = {5, 3, 1, 1, 3, 5, 7, 7};
    unsigned w = weight[across & 7];
    unsigned c = (first[along & 3] * (8 - w) + first[3 - (along & 3)] * w + 4) / 8;
    return along & 4 ? c : c << 16;
}

static BOOL compressed_textures(IDirect3D8 *api)
{
    static const D3DFORMAT types[IMAGES] = {
        D3DFMT_DXT1, D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5, D3DFMT_DXT1
    };
    static const char *names[IMAGES] = {"DXT1", "DXT2", "DXT3", "DXT4", "DXT5", "DXT1 alpha"};
    for (unsigned n = 0; n < IMAGES; n++) {
        D3DFORMAT fmt = types[n];
        TRY(names[n], IDirect3D8_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, pp.BackBufferFormat, 0,
                                                   D3DRTYPE_TEXTURE, fmt));
        unsigned w = dxt_tail ? (n & 1 ? 256 : 1024) : 128;
        unsigned h = dxt_tail ? (n & 1 ? 1024 : 256) : 128;
        unsigned levels = dxt_tail ? 11 : 8;
        TRY("Create DXT texture", IDirect3DDevice8_CreateTexture(dev, w, h, 0, 0, fmt,
                                                                 D3DPOOL_MANAGED, images + n));
        if (!check_levels(images[n], levels)) return FALSE;
        for (unsigned level = 0, size = dxt_tail ? 1024 : 128; size; level++, size >>= 1) {
            D3DLOCKED_RECT rect;
            unsigned side = size > 4 ? size >> 2 : 1;
            unsigned columns = ((w < h ? side : size) + 3) / 4;
            unsigned rows = ((h < w ? side : size) + 3) / 4;
            unsigned words = fmt == D3DFMT_DXT1 ? 2 : 4;
            if (!lock_texture(images[n], level, &rect, columns * words * 4, rows, 4)) return FALSE;
            unsigned slot = !dxt_tail ? level : level == 7 ? 0 : level == 8 ? 1 : level == 10 ? 2 : 4;
            DWORD rgb = colors[(n + slot) % IMAGES];
            BOOL hidden = transparent(n, slot);
            for (unsigned y = 0; y < rows; ++y) {
                DWORD *p = (DWORD *)((BYTE *)rect.pBits + y * rect.Pitch);
                for (unsigned x = 0; x < columns; ++x, p += words) {
                    if (dxt_tail && level == 7 && (x || y)) rgb = colors[(n + 3) % IMAGES];
                    if (fmt == D3DFMT_DXT2 || fmt == D3DFMT_DXT3) {
                        p[0] = p[1] = hidden ? 0x77777777u : 0xffffffffu;
                    } else if (fmt == D3DFMT_DXT4 || fmt == D3DFMT_DXT5) {
                        // All selector bits one. Interpolate 1/7 of 255,
                        // or select the explicit opaque entry.
                        p[0] = hidden ? 0xffff00ffu : 0xffffff00u;
                        p[1] = 0xffffffffu;
                    }
                    p[words - 2] = rgb | (rgb << 16);
                    p[words - 1] = n == 5 ? 0xffffffffu : 0;
                    if (dxt_tail && bits == 32 && level == 7 && n < 2)
                        tail_pattern(p + words - 2, n == 1, x || y);
                }
            }
            TRY("Unlock DXT", IDirect3DTexture8_UnlockRect(images[n], level));
        }
    }
    if (dxt_tail && bits == 32) {
        union { float f; DWORD u; } bias = {-.25f};
        TRY("Linear minification", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MINFILTER, D3DTEXF_LINEAR));
        TRY("DXT mip bias", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MIPMAPLODBIAS, bias.u));
    }
    TRY("Alpha test", IDirect3DDevice8_SetRenderState(dev, D3DRS_ALPHATESTENABLE, TRUE));
    TRY("Alpha function", IDirect3DDevice8_SetRenderState(dev, D3DRS_ALPHAFUNC, D3DCMP_GREATER));
    TRY("Alpha reference", IDirect3DDevice8_SetRenderState(dev, D3DRS_ALPHAREF, 127));
    return TRUE;
}
