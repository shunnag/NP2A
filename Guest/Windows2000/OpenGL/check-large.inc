/* Real GL uploads including an RGBA8 square larger than a separate
 * Voodoo texture bank. Keep the object resident for the subimage.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
case 27: case 28: case 29: case 30:
case 31: case 32: case 33: case 34: case 38: case 40: {
    // Test 38 keeps a 1 MiB image resident to split the space
    // available to the two 16 MiB images in test 39.
    unsigned test = i == 38 ? 0 : i == 40 ? 6 : i - COUNT;
    static const unsigned widths[] = {512, 2048, 512, 2048};
    static const unsigned heights[] = {512, 512, 2048, 2048};
    unsigned w = widths[test/2], h = heights[test/2];
    const DWORD colors[] = {0xffff0000, 0xff00ff00, 0xff00ffff, 0xffffff00};
    pglEnable(GL_TEXTURE_2D);
    pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    if (!(test & 1)) {
        stage("Large RGBA8");
        pglGenTextures(1, &large_object);
        pglBindTexture(GL_TEXTURE_2D, large_object);
        pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        DWORD *data = HeapAlloc(GetProcessHeap(), 0, w*h*sizeof *data);
        if (!data) goto quit;
        for (unsigned y = 0; y < h; ++y) {
            unsigned base = y >= h/2 ? 2 : 0;
            for (unsigned x = 0; x < w; ++x)
                data[y*w+x] = colors[base + (x >= w/2)];
        }
        pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, BGRA, UINT_8888_REV, data);
        HeapFree(GetProcessHeap(), 0, data);
        GLint u = 0, v = 0;
        pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &u);
        pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &v);
        if (u != (GLint)w || v != (GLint)h) goto quit;
    } else {
        stage("Large subimage");
        // Change the middle half in both axes after the first swap.
        DWORD *data = HeapAlloc(GetProcessHeap(), 0, (w/2)*(h/2)*sizeof *data);
        if (!data) goto quit;
        for (unsigned k = 0; k < (w/2)*(h/2); ++k)
            data[k] = k < (w/2)*(h/4) ? 0xffff00ff : 0xffffffff;
        pglTexSubImage2D(GL_TEXTURE_2D, 0, w/4, h/4, w/2, h/2, BGRA, UINT_8888_REV, data);
        HeapFree(GetProcessHeap(), 0, data);
    }
    QUAD(0, 0, W, H, 0, 1);
    pglDisable(GL_TEXTURE_2D);
    if (test & 1) {
        pglBindTexture(GL_TEXTURE_2D, 0);
        pglDeleteTextures(1, &large_object);
    }
    break;
}
case 35: case 36: case 37: case 39: {
    // Placing two full RGBA8 squares tests the final 8 bytes
    // of the shared store. Adding a mip exceeds the store's capacity.
    BOOL mips = i == 36 || i == 37;
    static const DWORD base[] = {0xff00ffff, 0xffffff00};
    static const DWORD next[] = {0xffff00ff, 0xffffff00};
    GLuint pair[2];
    stage(mips ? "Large mip pair" : "Large pair");
    DWORD *data = HeapAlloc(GetProcessHeap(), 0, 2048*2048*4);
    if (!data) goto quit;
    pglGenTextures(2, pair);
    for (unsigned u = 0; u < 2; ++u) {
        pglActiveTextureARB(TEX0_ARB + u);
        pglBindTexture(GL_TEXTURE_2D, pair[u]);
        pglEnable(GL_TEXTURE_2D);
        pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        // Exercise NEAREST on both sides of the min/mag decision:
        // test 36 magnifies on unit 1, test 37 minifies on unit 0.
        BOOL minify = i == 37 && !u;
        pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                         mips && !minify ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST);
        pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, i == 37 ? GL_LINEAR : GL_NEAREST);
        pglTexParameteri(GL_TEXTURE_2D, 0x813d, mips ? 1 : 0); // GL_TEXTURE_MAX_LEVEL
        for (unsigned l = 0; l <= (unsigned)mips; ++l) {
            unsigned edge = 2048 >> l;
            DWORD color = l ? next[u] : base[u];
            for (unsigned k = 0; k < edge*edge; ++k) data[k] = color;
            pglTexImage2D(GL_TEXTURE_2D, l, GL_RGBA8, edge, edge, 0, BGRA, UINT_8888_REV, data);
        }
    }
    HeapFree(GetProcessHeap(), 0, data);
    pglActiveTextureARB(TEX0_ARB);
    // Unit 0 is heavily minified. Unit 1 uses the current coordinate.
    QUAD(32, 32, 96, 96, 0, 1);
    for (unsigned u = 0; u < 2; ++u) {
        pglActiveTextureARB(TEX0_ARB + u);
        pglDisable(GL_TEXTURE_2D);
        pglBindTexture(GL_TEXTURE_2D, 0);
    }
    pglActiveTextureARB(TEX0_ARB);
    pglDeleteTextures(2, pair);
    if (i == 39) pglDeleteTextures(1, &large_object);
    break;
}
case 41:
    // Upgrade one resident copy to a binding on both units. The
    // default coordinates on unit 1 select the red quadrant.
    stage("Shared RGBA8");
    pglEnable(GL_TEXTURE_2D);
    pglActiveTextureARB(TEX0_ARB + 1);
    pglBindTexture(GL_TEXTURE_2D, large_object);
    pglEnable(GL_TEXTURE_2D);
    pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    pglActiveTextureARB(TEX0_ARB);
    QUAD(0, 0, W, H, 0, 1);
    for (unsigned u = 0; u < 2; ++u) {
        pglActiveTextureARB(TEX0_ARB + u);
        pglDisable(GL_TEXTURE_2D);
        pglBindTexture(GL_TEXTURE_2D, 0);
    }
    pglActiveTextureARB(TEX0_ARB);
    pglDeleteTextures(1, &large_object);
    break;
