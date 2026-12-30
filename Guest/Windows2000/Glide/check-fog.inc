/* Screen-linear Q is interpolated before lookup. An endpoint-only
 * calculation gives different colours on almost every column here.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static WORD fog_pixel(unsigned slot, unsigned x)
{
    unsigned n = slot - 40, k = x % SIDE, f;
    if ((n == 6 || n == 7) && (k < 8 || k >= 24)) return 0;
    if (n >= 16 && n < 20) f = k * 8 + 4;
    else if (n == 22) f = 177;
    else {
        // At a sample centre Q = (63 - 2*k) / (64 * 2^n).
        // Each octave advances four knots. The second table is
        // seven times steeper, with a flat tail after entry nine.
        unsigned pos = (n < 16 ? n : 0) * 32, num = 63 - 2*k;
        while (num < 32) { num <<= 1; pos += 32; }
        f = (pos + 64 - num) * (n >= 20 ? 7 : 1) / 2;
        if (f > 252) f = 252;
    }
    unsigned red = n == 4 || n == 18 ? 0 : f;
    unsigned blue = n == 5 || n == 19 ? 0 : 254 - f;
    return (WORD)(((red >> 3) << 11) | (blue >> 3));
}

static BOOL fog_tiles(void)
{
    step = "Per-pixel fog";
    BYTE restore[sizeof saved], table[64];
    grGlideGetState(restore);
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grDepthBufferFunction(7);
    grDepthMask(FALSE);
    grFogColorValue(0xffff0000);
    for (unsigned i = 0; i < 64; ++i) table[i] = (BYTE)(4*i);
    grFogTable(table);
#ifdef RS_GLIDE3
    grVertexLayout(5, offsetof(Vertex2, z), 1);
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x50, offsetof(Vertex2, uv[0].q), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
#else
    grHints(0, 2 | 8 | 16);
#endif
    for (unsigned n = 0; n < 24; ++n) {
        unsigned mode = n == 16 || n == 18 ? FOG_ALPHA : n == 17 || n == 19 ? 3 : 2;
#ifdef RS_GLIDE3
        if (n >= 12 && n < 16) mode = 1;
#endif
        if (n == 4 || n == 18) mode |= 0x200;
        if (n == 5 || n == 19) mode |= 0x100;
        grFogMode(mode);
        grDepthBufferMode(n == 8 || n == 9 ? 1 : n == 10 || n == 11 ? 2 : 0);
        unsigned x = LEFT + (n % 8) * SIDE, y = TOP + (5 + n / 8) * SIDE;
        if (n == 6 || n == 7) grClipWindow(x+8, y, x+24, y+SIDE);
        else grClipWindow(0, 0, width, width * 3 / 4);
        if (n == 20) {
            for (unsigned i = 0; i < 64; ++i) table[i] = i < 9 ? (BYTE)(28*i) : 252;
            grFogTable(table);
            grChromakeyValue(0xff00ff00);
            grChromakeyMode(1);
        }
        if (n == 21) {
            grChromakeyMode(0);
            WORD data[85];
            for (unsigned i = 0; i < 85; ++i) data[i] = 0x001f;
            Texture2 tex = {LOD_1, LOD_8, SQUARE, RGB565, data};
            for (unsigned j = 0; j < 2; ++j) {
                grTexDownloadMipMap(j, 4096, 3, &tex);
                grTexSource(j, 4096, 3, &tex);
                grTexFilterMode(j, 0, 0);
                grTexMipMapMode(j, 1, FALSE);
            }
            grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
            grTexCombine(0, 7, 4, 7, 4, FALSE, FALSE);
            grTexDetailControl(0, 6, 6, 1.f);
            grColorCombine(3, 8, 0, 1, FALSE);
            grGlideGetState(saved);
        }
        if (n == 22) {
            for (unsigned i = 0; i < 64; ++i) table[i] = 177;
            grFogTable(table);
        }
        if (n == 23) grGlideSetState(saved);
        BOOL linear = n >= 16 && n < 20;
        Vertex2 p[4];
        for (unsigned j = 0; j < 4; ++j) {
            float q = j & 1 ? 0.f : 1.f / (float)(1u << (n < 16 ? n : 0));
            p[j] = (Vertex2){.x = (float)(x + SIDE*(j & 1)),
                            .y = (float)(y + (linear ? SIDE/2 : SIDE)*(j >> 1)),
                            .b = 255, .a = j & 1 ? 256.f : 0.f,
                            .ooz = j & 1 ? 65536.f : 0.f, .oow = q, .z = q,
                            .uv = {{j & 1 ? 1024.f : 0.f, 0.f, 1.f}, {0.f, 0.f, .25f}}};
#ifdef RS_GLIDE3
            if (n >= 12 && n < 16) p[j].oow = 1.f;
#endif
        }
        grDrawTriangle(p, p+1, p+2);
        grDrawTriangle(p+2, p+1, p+3);
        if (linear) {
            // The lower half comes only from LFB writes, with either
            // per-pixel ARGB or the high byte of the supplied D16.
            Mapping2 m = {.size = sizeof m};
            unsigned format = n & 1 ? 12 : 5;
            if (!grLfbLock(WRITE_BUFFER, BACK, format, 0, TRUE, &m)) return FALSE;
            for (unsigned row = y + SIDE/2; row < y + SIDE; ++row) {
                volatile DWORD *line = (DWORD *)((BYTE *)m.pixels + row * m.stride);
                for (unsigned k = 0; k < SIDE; ++k)
                    line[x+k] = ((8*k + 4) << 24) | (n & 1 ? 0x001f : 0x0000ff);
            }
            if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
        }
    }
    grGlideSetState(restore);
    return TRUE;
}
