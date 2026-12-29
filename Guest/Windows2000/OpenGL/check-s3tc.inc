/* Extra cases for /s3tc. Use red and green endpoints so that all
 * expected colours survive RGB565 on the display.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
case 27: case 28: case 29: case 30: case 31: case 32:
case 33: case 34: case 35: case 36: case 37: case 38: {
    enum { RGB1 = 0x83f0, RGBA1, RGBA3, RGBA5, COMPRESSED_SIZE = 0x86a0,
           COMPRESSED = 0x86a1, MIPMAP_SGIS = 0x8191 };
    const unsigned test = i - COUNT;
    unsigned fmt = test < 8 ? RGB1 + test%4 :
                   test == 8 ? RGBA5 : test == 10 ? RGB1 : RGBA1;
    unsigned w = test == 8 ? 1 : test == 9 ? 16 : test >= 10 ? 4 : 8;
    unsigned h = test == 8 || test == 9 ? 1 : 4;
    unsigned words = fmt >= RGBA3 ? 4 : 2, len = words*((w+3)/4);
    DWORD bytes[16], copy[17], pixels[65];
    for (unsigned p = 0; p < 16; ++p) bytes[p] = 0;
    GLint compressed = 0, size = 0, format = 0;
    GLuint name;
    pglGenTextures(1, &name);
    pglBindTexture(GL_TEXTURE_2D, name);
    pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    pglEnable(GL_TEXTURE_2D);
    pglEnable(GL_ALPHA_TEST);
    pglAlphaFunc(GL_GREATER, 0.5f);
    if (test >= 4 && test < 8) {
        // Store with a skipped row and column, then change half the blocks.
        DWORD source[5*10];
        for (unsigned p = 0; p < 5*10; ++p) source[p] = 0;
        for (unsigned y = 0; y < 4; ++y)
            for (unsigned x = 0; x < 8; ++x)
                source[(y+1)*10+x+1] = x < 4 ? 0xff0000ffu : 0xffff0000u;
        pglPixelStorei(GL_UNPACK_ROW_LENGTH, 10);
        pglPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
        pglPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
        pglTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, source);
        pglPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        pglPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        pglPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        for (unsigned p = 0; p < 16; ++p) source[p] = 0xff00ff00u;
        pglTexSubImage2D(GL_TEXTURE_2D, 0, 4, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, source);
    } else {
        for (unsigned k = 0; k < len; k += words) {
            bytes[k+words-2] = k < len/2 ? RED : GREEN;
            if (fmt >= RGBA3) bytes[k] = bytes[k+1] = 0xffffffffu;
        }
        if (test == 1 || test == 10) {
            bytes[0] = 0;
            bytes[1] = 0xffffffffu;
        }
        if (test == 2) {
            bytes[0] = bytes[1] = 0x88888888u;
            bytes[4] = bytes[5] = 0x77777777u;
        }
        if (test == 3) {
            bytes[0] = 127;
            bytes[4] = 128;
            bytes[1] = bytes[5] = 0;
        }
        if (test == 11) pglTexParameteri(GL_TEXTURE_2D, MIPMAP_SGIS, GL_TRUE);
        pglCompressedTexImage2DARB(GL_TEXTURE_2D, 0, fmt, w, h, 0, 4*len, bytes);
        if (!test) {
            // Neither a partial block nor an unaligned rectangle may alter the two blocks read back below.
            pglCompressedTexSubImage2DARB(GL_TEXTURE_2D, 0, 2, 0, 4, 4, fmt, 8, bytes+2);
            if (pglGetError() != GL_INVALID_OPERATION) { stage("S3TC alignment"); goto quit; }
            pglCompressedTexSubImage2DARB(GL_TEXTURE_2D, 0, 0, 0, 2, 4, fmt, 8, bytes+2);
            if (pglGetError() != GL_INVALID_OPERATION) { stage("S3TC extent"); goto quit; }
        }
        if (test == 8) {
            bytes[2] = GREEN;
            pglCompressedTexSubImage2DARB(GL_TEXTURE_2D, 0, 0, 0, 1, 1, fmt, 4*len, bytes);
        }
    }
    pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, COMPRESSED, &compressed);
    pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, COMPRESSED_SIZE, &size);
    pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    if (size != (int)(4*len) || compressed != 1 || format != (int)fmt) {
        wsprintfA(report, "%u: size %d compressed %d format %04X", i, size, compressed, format);
        stage("Compressed texture properties");
        goto quit;
    }
    copy[len] = 0xbadffeedu;
    pglGetCompressedTexImageARB(GL_TEXTURE_2D, 0, copy);
    if (copy[len] != 0xbadffeedu) { stage("Compressed texture overrun"); goto quit; }
    if (test < 4 || test >= 8) {
        for (unsigned k = 0; k < len; ++k)
            if (bytes[k] != copy[k]) {
                wsprintfA(report, "%u: word %u got %08X expected %08X", i, k, copy[k], bytes[k]);
                stage("Compressed block readback");
                goto quit;
            }
    }
    pixels[w*h] = 0xbadffeedu;
    pglGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (pixels[w*h] != 0xbadffeedu) { stage("Texture overrun"); goto quit; }
    for (unsigned p = 0; p < w*h; ++p) {
        BOOL right = p%w >= w/2;
        DWORD expected = right ? 0xff00ff00u : 0xff0000ffu;
        if (test == 1 && !right) expected = 0;
        if (test == 2) expected = right ? 0x7700ff00u : 0x880000ffu;
        if (test == 3) expected = right ? 0x8000ff00u : 0x7f0000ffu;
        if (test == 10) expected = 0xff000000u;
        if (test == 11) expected = 0xff0000ffu;
        if (pixels[p] != expected) {
            wsprintfA(report, "%u: texel %u got %08X expected %08X", i, p, pixels[p], expected);
            stage("Texel readback");
            goto quit;
        }
    }
    if (test == 11) {
        for (unsigned level = 1; level <= 2; ++level) {
            pglGetTexLevelParameteriv(GL_TEXTURE_2D, level, COMPRESSED_SIZE, &size);
            if (size != 8) { stage("Generated mipmap size"); goto quit; }
            pixels[0] = 0;
            pglGetTexImage(GL_TEXTURE_2D, level, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            if (pixels[0] != 0xff0000ffu) { stage("Generated mipmap texel"); goto quit; }
        }
    }
    if (test == 9 || test == 10) QUAD(32,32,96,96,0,1);
    else QUAD(0,0,W,H,0,1);
    pglDisable(GL_ALPHA_TEST);
    pglDisable(GL_TEXTURE_2D);
    pglBindTexture(GL_TEXTURE_2D, 0);
    pglDeleteTextures(1, &name);
    break;
}
