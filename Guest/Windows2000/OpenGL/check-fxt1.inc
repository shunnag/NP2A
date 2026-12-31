/* FXT1 block layout, conversion, readback and rendering. The expected
 * values below are independent of the Glide and Mesa decoders.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
case 27: case 28: case 29: case 30: case 31:
case 32: case 33: case 34: case 35: case 36: {
    enum { RGB_FXT = 0x86b0, RGBA_FXT, SIZE = 0x86a0 };
    // First four cases use CHROMA, HI, ALPHA and MIXED, respectively.
    static const DWORD raw[4][4] = {
        {0, 0x55555555, 0x01f07c00, 0x40000000},
        {0xffffffff, 0x0000ffff, 0, 0x000003e0},
        {0, 0xffffffff, 0x00007c00, 0x6003e000},
        {0xffffffff, 0, 0, 0x900000f8}
    };
    unsigned test = i-COUNT;
    unsigned fmt = (test >= 1 && test <= 3) || test == 6 || test == 9 ? RGBA_FXT : RGB_FXT;
    unsigned w = test == 4 || test == 5 ? 4 : test == 6 || test == 8 ? 1 : test == 7 ? 16 : 8;
    unsigned h = test == 4 ? 8 : test < 4 || test == 9 ? 4 : 1;
    unsigned count = test == 4 || test == 7 ? 8 : 4;
    DWORD pixels[40], data[8], copy[9];
    GLint size = 0, format = 0;
    GLuint name;
    pglGenTextures(1, &name);
    pglBindTexture(GL_TEXTURE_2D, name);
    pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    pglEnable(GL_TEXTURE_2D);
    pglEnable(GL_ALPHA_TEST);
    pglAlphaFunc(GL_GREATER, 0.5f);
    if (test <= 4 || test == 7) {
        for (unsigned k = 0; k < count; ++k)
            data[k] = raw[test < 4 ? test : 0][k & 3];
        if (count == 8) {
            data[1] = data[4] = 0;
            data[5] = 0x55555555;
        }
        pglCompressedTexImage2DARB(GL_TEXTURE_2D, 0, fmt, w, h, 0, 4*count, data);
        if (count == 8) {
            data[4] = 0x55555555;
            pglCompressedTexSubImage2DARB(GL_TEXTURE_2D, 0, 0, 0, w, h, fmt, 4*count, data);
        }
    } else {
        for (unsigned j = 0; j < w*h; ++j)
            pixels[1+j] = test == 6 ? 0 : j%w < w/2 ? 0xff0000ffu : 0xff00ff00u;
        pglPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
        pglTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        pglPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    }
    pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, SIZE, &size);
    pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    if (size != (int)(4*count) || format != (int)fmt) {
        wsprintfA(report, "%u: FXT1 size %d format %04X", i, size, format);
        stage("FXT1 properties");
        goto quit;
    }
    copy[count] = 0xbadffeedu;
    pglGetCompressedTexImageARB(GL_TEXTURE_2D, 0, copy);
    if (copy[count] != 0xbadffeedu) { stage("FXT1 compressed size"); goto quit; }
    if (test <= 4 || test == 7) {
        for (unsigned k = 0; k < count; ++k)
            if (data[k] != copy[k]) { stage("FXT1 block readback"); goto quit; }
    }
    pixels[w*h] = 0xbadffeedu;
    pglGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (pixels[w*h] != 0xbadffeedu) { stage("FXT1 pixel count"); goto quit; }
    for (unsigned p = 0; p < w*h; ++p) {
        BOOL right = test == 4 ? p >= w*h/2 : p%w >= w/2;
        DWORD expected = right ? 0xff00ff00u : 0xff0000ffu;
        if (((test == 1 || test == 3) && !right) || (test == 2 && right) || test == 6)
            expected = 0;
        if (pixels[p] != expected) {
            wsprintfA(report, "%u: texel %u got %08X expected %08X", i, p, pixels[p], expected);
            stage("FXT1 readback");
            goto quit;
        }
    }
    if (test == 7) QUAD(32,32,96,96,0,1);
    else QUAD(0,0,W,H,0,1);
    pglDisable(GL_ALPHA_TEST);
    pglDisable(GL_TEXTURE_2D);
    pglBindTexture(GL_TEXTURE_2D, 0);
    pglDeleteTextures(1, &name);
    break;
}
