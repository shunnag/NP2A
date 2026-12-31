/* MesaFX RGBA8 and packed depth/stencil conformance checks.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
// Check the selected WGL visual rather than assuming the requested
// format was granted. Older drivers also accept 32-bit requests at 16.
const GLenum caps[] = {GL_RED_BITS, GL_GREEN_BITS, GL_BLUE_BITS, GL_ALPHA_BITS,
                       GL_DEPTH_BITS, GL_STENCIL_BITS, GL_DOUBLEBUFFER};
const int bits[] = {8, 8, 8, 8, 24, 8, !front};
stage("GL format");
for (unsigned i = 0; i < sizeof caps / sizeof *caps; ++i) {
    GLint result = 0;
    pglGetIntegerv(caps[i], &result);
    if (result != bits[i]) {
        wsprintfA(report, "\nGet %x returned %d", caps[i], result);
        goto quit;
    }
}
// This extension is reached through WGL after binding a context.
stage("GL_EXT_blend_equation_separate");
void (WINAPI *equation)(GLenum, GLenum) = (void *)pwglGetProcAddress("glBlendEquationSeparateEXT");
if (!equation || !has_extension(ext, "GL_EXT_blend_equation_separate")) goto quit;
stage("GL_EXT_blend_func_separate");
void (WINAPI *factors)(GLenum, GLenum, GLenum, GLenum) = (void *)pwglGetProcAddress("glBlendFuncSeparateEXT");
if (!factors || !has_extension(ext, "GL_EXT_blend_func_separate")) goto quit;
enum { ADD = 0x8006, SUB = 0x800a, REV = 0x800b };
// Byte order is RGBA, including the high byte of the destination.
// A conversion through RGB565 changes every swatch in this chart.
static const BYTE ink[][4] = {
    {23, 129, 212, 94}, {39, 97, 13, 184}, {215, 64, 101, 187},
    {33, 206, 124, 71}, {29, 192, 217, 95}, {247, 192, 66, 224}
};
enum { STEPS = 6 };
int len = 0;
for (unsigned i = 0; i < STEPS; ++i) {
    stage("RGBA draw");
    pglClearColor(23.f/255, 129.f/255, 212.f/255, 94.f/255);
    pglClearDepth(1);
    pglClearStencil(0xa5);
    pglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    pglColor4ub(39, 97, 13, 184);
    switch (i) {
    case 0:
    case 1:
        pglEnable(GL_DEPTH_TEST);
        pglDepthFunc(GL_LESS);
        pglEnable(GL_STENCIL_TEST);
        pglStencilFunc(GL_EQUAL, 0xa5, 255);
        pglStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
        QUAD(0, 0, W/2, H/2, 0, 1);
        if (i == 1) {
            // The same Z fails on the lower left. The other three
            // quadrants fail the stencil test before comparing Z.
            pglStencilFunc(GL_EQUAL, 0xa6, 255);
            pglStencilOp(GL_INVERT, GL_DECR, GL_KEEP);
            pglColor4ub(213, 32, 94, 168);
            QUAD(0, 0, W, H, 0, 1);
        }
        pglDisable(GL_STENCIL_TEST);
        pglDisable(GL_DEPTH_TEST);
        break;
    case 2:
        pglEnable(GL_SCISSOR_TEST);
        pglScissor(3, 9, W-9, H-13);
        pglColorMask(GL_TRUE, GL_FALSE, GL_FALSE, GL_TRUE);
        pglStencilMask(15);
        pglClearStencil(0x3c);
        pglClearColor(211.f/255, 1, 1, 153.f/255);
        pglClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        pglStencilMask(255);
        pglColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        pglDisable(GL_SCISSOR_TEST);
        break;
    case 3:
        // 85/255 gives an integral blended result in all four channels.
        pglClearColor(15.f/255, 120.f/255, 216.f/255, 91.f/255);
        pglClear(GL_COLOR_BUFFER_BIT);
        pglEnable(GL_BLEND);
        pglBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        pglColor4ub(210, 12, 84, 85);
        QUAD(0, 0, W/2, H/2, 0, 1);
        // Change the alpha equation alone, then make the RGB and A
        // terms disagree. Restore the common factors and equation.
        pglBlendFunc(GL_ONE, GL_ONE);
        equation(ADD, REV);
        QUAD(W/2, 0, W, H/2, 0, 1);
        equation(SUB, ADD);
        factors(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
        QUAD(0, H/2, W/2, H, 0, 1);
        pglBlendFunc(GL_ONE, GL_ONE);
        pglColor4ub(210, 12, 84, 211);
        equation(REV, SUB);
        QUAD(W/2, H/2, W, H, 0, 1);
        pglBlendEquationEXT(ADD);
        pglDisable(GL_BLEND);
        break;
    case 4:
        pglEnable(GL_TEXTURE_2D);
        pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
        pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, ink + 2);
        QUAD(0, 0, W, H, 0, 1);
        pglDisable(GL_TEXTURE_2D);
        break;
    case 5:
        for (unsigned j = 0; j < 4; ++j) {
            const BYTE *c = ink[j+2];
            unsigned a = j & 1 ? W/2 : W/8, b = j & 2 ? H/2 : H/4;
            pglColor4ub(c[0], c[1], c[2], c[3]);
            QUAD(a, b, a+W*3/8, b+H/4, 0, 1);
        }
        break;
    }
    pglFinish();
    stage("RGBA read");
    pglReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgb);
    static const BYTE mask[] = {211, 129, 212, 153};
    static const BYTE blend[][4] = {
        {80, 84, 172, 89}, {225, 132, 255, 6}, {195, 0, 0, 91}, {0, 108, 132, 120}
    };
    unsigned n = 0;
    for (unsigned y = 0; y < H; ++y)
        for (unsigned x = 0; x < W; ++x) {
            const BYTE *p = rgb + 4 * (y * W + x), *ref = ink[0];
            if (i < 2 && x < W/2 && y < H/2) ref = ink[1];
            if (i == 2 && x >= 3 && y >= 9 && x < W-6 && y < H-4) ref = mask;
            if (i == 3) ref = blend[(x >= W/2) + 2 * (y >= H/2)];
            if (i == 4 || (i == 5 && x >= W/8 && x < W*7/8 && y >= H/4 && y < H*3/4))
                ref = ink[2 + (x >= W/2) + 2 * (y >= H/2)];
            if (p[0] == ref[0] && p[1] == ref[1] && p[2] == ref[2] && p[3] == ref[3]) continue;
            if (!n++ && len < 315)
                len += wsprintfA(report + len, "\n%u at %u,%u got %02X%02X%02X%02X need %02X%02X%02X%02X",
                                 i, x, y, p[0], p[1], p[2], p[3], ref[0], ref[1], ref[2], ref[3]);
        }
    wrong += n;
    samples += W * H;
    for (unsigned j = 0; j < 4; ++j) {
        GLuint d = 0;
        BYTE s = 0;
        unsigned x = j & 1 ? W-1 : W/4, y = j & 2 ? H-1 : H/4;
        pglReadPixels(x, y, 1, 1, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, &d);
        pglReadPixels(x, y, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
        unsigned want = i == 0 && !j ? 0xa6 : i == 1 && j ? 0x5a : i == 2 && !j ? 0xac : 0xa5;
        // Allow one D24 unit at the midpoint after float expansion.
        BOOL depth = i < 2 && !j ? d >= 0x7ffffeffu && d <= 0x80000100u : d == 0xffffffffu;
        if (!depth || s != want) {
            if (len < 315)
                len += wsprintfA(report + len, "\n%u/%u Z %08X S %02X need %02X", i, j, d, s, want);
            ++wrong;
        }
        ++samples;
    }
    glerror |= pglGetError();
    if (i + 1 == STEPS) SetCursor(NULL);
    if (!front) {
        stage("RGBA swap");
        if (!pwglSwapBuffers(dc)) goto quit;
    }
}
