/* Public GL_MESA_ycbcr_texture calls. Verify raw words separately from
 * the RGB rendering so swapping the same two channels twice cannot pass.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
case 27: case 28: case 29: case 30:
case 31: case 32: case 33: case 34: {
    enum { YCBCR = 0x8757, PAIR = 0x85ba, REV = 0x85bb, GENERATE = 0x8191 };
    unsigned test = i-COUNT;
    unsigned w = test == 6 ? 1 : 4;
    WORD reference[] = {0x515a,0x51f0,0x9136,0x9122, 0x515a,0x51f0,0x9136,0x9122};
    WORD source[18] = {0}, result[9];
    GLuint name;
    GLint value = -1;
    if (test == 1) {
        for (unsigned x = 0; x < 4; ++x) reference[x+4] = reference[x^2];
    } else if (test == 4) reference[1] = reference[5] = 0x91f0;
    else if (test == 6) {
        reference[0] = 0xeb80;
        reference[1] = 0x1080;
    }
    pglGenTextures(1, &name);
    pglBindTexture(GL_TEXTURE_2D, name);
    pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, test == 4 ? GL_LINEAR : GL_NEAREST);
    pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, test == 4 ? GL_LINEAR : GL_NEAREST);
    if (test == 7) pglTexParameteri(GL_TEXTURE_2D, GENERATE, GL_TRUE);
    pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    pglEnable(GL_TEXTURE_2D);
    pglPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    pglPixelStorei(GL_UNPACK_ROW_LENGTH, 6);
    pglPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
    pglPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
    pglPixelStorei(GL_UNPACK_SWAP_BYTES, test == 3);
    for (unsigned j = 0; j < w*2; ++j) {
        WORD a = reference[j];
        source[7 + 6*(j/w) + j%w] = test == 1 || test == 3 ? (WORD)(a >> 8 | a << 8) : a;
    }
    pglTexImage2D(GL_TEXTURE_2D, 0, YCBCR, w, 2, 0, YCBCR, test == 1 ? REV : PAIR, source);
    pglPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    pglPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    pglPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    pglPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    pglPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
    if (pglGetError() != GL_NO_ERROR) { stage("YCbCr upload"); goto quit; }
    if (test == 2) {
        WORD white[] = {0x80eb,0x80eb};
        pglTexSubImage2D(GL_TEXTURE_2D, 0, 2, 1, 2, 1, YCBCR, REV, white);
        reference[6] = reference[7] = 0xeb80;
    }
    if (test == 5) {
        pglTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, source);
        if (pglGetError() != GL_INVALID_OPERATION) { stage("YCbCr RGB update"); goto quit; }
        pglCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 2, 1);
        if (pglGetError() != GL_INVALID_OPERATION) { stage("YCbCr copy"); goto quit; }
    }
    pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &value);
    if (value != YCBCR) { stage("YCbCr format"); goto quit; }
    pglGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_RED_SIZE, &value);
    if (value) { stage("YCbCr channel"); goto quit; }
    pglPixelStorei(GL_PACK_ALIGNMENT, 2);
    for (unsigned kind = 0; kind < 4; ++kind) {
        pglPixelStorei(GL_PACK_SWAP_BYTES, kind >> 1);
        result[w*2] = 0xa539;
        pglGetTexImage(GL_TEXTURE_2D, 0, YCBCR, kind & 1 ? REV : PAIR, result);
        if (pglGetError() || result[w*2] != 0xa539) { stage("YCbCr readback"); goto quit; }
        for (unsigned j = 0; j < w*2; ++j) {
            WORD a = reference[j];
            WORD expect = kind == 1 || kind == 2 ? (WORD)(a >> 8 | a << 8) : a;
            if (result[j] != expect) {
                wsprintfA(report, "%u/%u word %u: %04X instead of %04X", test, kind, j, result[j], expect);
                stage("YCbCr order");
                goto quit;
            }
        }
    }
    pglPixelStorei(GL_PACK_ALIGNMENT, 4);
    pglPixelStorei(GL_PACK_SWAP_BYTES, GL_FALSE);
    if (test == 7) {
        pglGetTexImage(GL_TEXTURE_2D, 1, YCBCR, PAIR, result);
        pglGetTexImage(GL_TEXTURE_2D, 2, YCBCR, PAIR, result+2);
        if (result[0] != 0x5148 || result[1] != 0x9189 || result[2] != 0x7148 || pglGetError()) {
            wsprintfA(report, "%04X %04X %04X", result[0], result[1], result[2]);
            stage("YCbCr mip"); goto quit;
        }
    }
    if (test == 4) {
        pglBegin(GL_QUADS);
        for (unsigned j = 0; j < 4; ++j) {
            pglTexCoord2f(.25f, .5f);
            pglVertex3f(j == 1 || j == 2 ? W : 0, j >= 2 ? H : 0, 0);
        }
        pglEnd();
    } else if (test >= 6) QUAD(32,32,96,96,0,1);
    else QUAD(0,0,W,H,0,1);
    pglDisable(GL_TEXTURE_2D);
    pglBindTexture(GL_TEXTURE_2D, 0);
    pglDeleteTextures(1, &name);
    break;
}
