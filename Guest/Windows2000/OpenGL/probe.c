/* Isolated MesaFX / Glide 3 test for Windows 2000. No OpenGL import.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <GL/gl.h>
int _fltused;
static BYTE rgb[1024 * 768 * 4];
static char info[160], step[64], msg[1024], src[MAX_PATH], tmp[MAX_PATH], path[MAX_PATH];
static unsigned wrong, samples, glerror, W, H;
static HMODULE glide;
static BOOL window_test;
static BOOL created, wide_test, combine_test, s3tc_test, fxt1_test, ycbcr_test, large_test, fog_test, blend_test;

static void stage(const char *what)
{
    lstrcpynA(step, what, sizeof step);
    SetLastError(0);
}

// The archive holds one DLL. Pin the matching local Glide driver before
// loading the decompressed file. Never install to the system directory.
static HMODULE load_mesa(void)
{
    stage("Driver location");
    DWORD n = GetModuleFileNameA(NULL, src, MAX_PATH);
    if (!n || n >= MAX_PATH) return NULL;
    while (n && src[n - 1] != '\\')
        --n;
    if (!n || n > MAX_PATH - sizeof("GLIDE3X.DLL")) return NULL;
    lstrcpyA(src + n, "GLIDE3X.DLL");
    stage("Glide 3");
    glide = LoadLibraryA(src);
    if (!glide) return NULL;
    lstrcpyA(src + n, "MESA.CAB");
    stage("Temporary file");
    n = GetTempPathA(MAX_PATH, tmp);
    if (!n || n > MAX_PATH - 16 || !GetTempFileNameA(tmp, "rfx", 0, path)) return NULL;
    created = TRUE;
    stage("Cabinet");
    UINT type = FILE_COMPRESSION_MSZIP;
    DWORD rc = SetupDecompressOrCopyFileA(src, path, &type);
    if (rc != ERROR_SUCCESS) {
        SetLastError(rc);
        return NULL;
    }
    stage("Load Mesa");
    return LoadLibraryA(path);
}

enum {
    COUNT = 27, ENV_CASES = 20, FOG_CASES = 5, BLEND_CASES = 8,
    FOG_SOURCE_EXT = 0x8450, FOG_COORD_EXT = 0x8451, FRAGMENT_DEPTH_EXT = 0x8452,
    ENV_COMBINE = 0x8570, ENV_RGB = 0x8571, ENV_ALPHA = 0x8572,
    ENV_RGB_SCALE = 0x8573, ENV_ADD_SIGNED = 0x8574, ENV_INTERPOLATE = 0x8575,
    ENV_CONSTANT = 0x8576, ENV_PRIMARY = 0x8577, ENV_PREVIOUS = 0x8578,
    ENV_SOURCE_RGB = 0x8580, ENV_SOURCE_ALPHA = 0x8588,
    ENV_OPERAND_RGB = 0x8590, ENV_OPERAND_ALPHA = 0x8598, ENV_SUBTRACT = 0x84e7,
    BGRA = 0x80e1,
    UINT_8888_REV = 0x8367,
    TEX0_ARB = 0x84c0,
    CI8_EXT = 0x80e5,
    MIRRORED_REPEAT_ARB = 0x8370,
    RED = 0xf800,
    GREEN = 0x07e0,
    BLUE = 0x001f,
    YELLOW = 0xffe0,
    MAGENTA = 0xf81f,
    CYAN = 0x07ff,
    WHITE = 0xffff
};
static char report[448];
static unsigned refcolor(unsigned i, unsigned x, unsigned y)
{
    if (blend_test && i >= COUNT) {
        // Source red over destination blue. Squaring a source red of
        // 128 gives 64, or 8 after packing to the 5-bit red field.
        static const WORD expected[BLEND_CASES] = {
            MAGENTA, RED, BLUE, 0x401f, BLUE, MAGENTA, RED, MAGENTA
        };
        return expected[i-COUNT];
    }
    if (fog_test && i >= COUNT) {
        // Red in blue fog. The linear weights are 1, .8, .4, 0.
        // For EXP and EXP2 use exp(-z/2) and exp(-(z/2)^2).
        static const BYTE red[FOG_CASES][4] = {
            {31,25,12,0}, {12,12,12,12}, {31,25,12,0}, {31,19,11,4}, {31,24,11,0}
        };
        unsigned r = red[i-COUNT][x / (W/4)];
        return (r << 11) | (31-r);
    }
    if (large_test && i >= COUNT) {
        if (i == 41) return ((x < W/2) == (y < H/2)) ? RED : 0;
        if ((i >= 35 && i <= 37) || i == 39) {
            if (x < 32 || x >= 96 || y < 32 || y >= 96) return BLUE;
            return i == 36 ? RED : GREEN;
        }
        if (i <= 34 && ((i - COUNT) & 1) && x >= W/4 && x < 3*W/4 && y >= H/4 && y < 3*H/4)
            return y < H/2 ? MAGENTA : WHITE;
        if (y < H/2) return x < W/2 ? RED : GREEN;
        return x < W/2 ? CYAN : YELLOW;
    }
    if (ycbcr_test && i >= COUNT) {
        unsigned test = i-COUNT;
        if (test >= 6) {
            if (x < 32 || x >= 96 || y < 32 || y >= 96) return BLUE;
            if (test == 6) return y < 64 ? WHITE : 0;
            return x < 64 ? RED : GREEN;
        }
        if (test == 1 && y >= H/2) return x < W/2 ? GREEN : RED;
        if (test == 2 && y >= H/2 && x >= W/2) return WHITE;
        if (test == 4) return 0xf924;
        return x < W/2 ? RED : GREEN;
    }
    if (fxt1_test && i >= COUNT) {
        unsigned test = i-COUNT;
        if (test == 4) return y < H/2 ? RED : GREEN;
        if (test == 6) return BLUE;
        if (test == 7) {
            if (x < 32 || x >= 96 || y < 32 || y >= 96) return BLUE;
            return x < 64 ? RED : GREEN;
        }
        if (test == 8) return GREEN;
        if (x >= W/2) return test == 2 ? BLUE : GREEN;
        return test == 1 || test == 3 ? BLUE : RED;
    }
    if (s3tc_test && i >= COUNT) {
        unsigned test = i - COUNT;
        if (test == 9 || test == 10) {
            if (x < 32 || x >= 96 || y < 32 || y >= 96) return BLUE;
            return test == 10 ? 0 : x >= 64 ? GREEN : RED;
        }
        if (test == 8) return GREEN;
        if (test == 11) return RED;
        if (x >= W/2) return test == 2 ? BLUE : GREEN;
        return test == 1 || test == 3 ? BLUE : RED;
    }
    if (i >= COUNT) {
        static const WORD env[ENV_CASES] = {
            CYAN, RED, MAGENTA, 0x4017, 0x7be0, GREEN, YELLOW, RED,
            RED, RED, RED, YELLOW, RED, 0x7fef, RED, MAGENTA,
            MAGENTA, RED, WHITE, RED
        };
        if (i >= 43 && (x < 32 || x >= 96 || y < 32 || y >= 96)) return BLUE;
        return env[i-COUNT];
    }
    switch (i) {
    case 0:
        return (2 * x + 1) * H + (2 * y + 1) * W < 2 * W * H ? RED : BLUE;
    case 1:
        if (x >= W / 8 && x < 5 * W / 8 && y >= H / 4 && y < 3 * H / 4) return GREEN;
        if (x >= 3 * W / 8 && x < 7 * W / 8 && y >= H / 8 && y < 5 * H / 8) return RED;
        return BLUE;
    case 2:
    case 3:
    case 13: case 14: case 15: case 16: {
        static const WORD colors[] = {RED, GREEN, CYAN, YELLOW};
        unsigned u = x * 4 / W, v = y * 4 / H;
        // Two texels per period. Only the odd periods reverse the pair.
        if ((i == 13 && u >= 2) || (i == 15 && u < 2)) u ^= 1;
        if ((i == 14 && v >= 2) || (i == 15 && v < 2)) v ^= 1;
        unsigned index = (u & 1) + 2 * (v & 1);
        return i == 3 && (index == 1 || index == 2) ? BLUE : colors[index];
    }
    case 4:
        return x >= 19 && x < W - 53 && y >= 11 && y < H - 121 ? YELLOW : BLUE;
    case 5:
        return x >= W / 4 && x < 3 * W / 4 ? 0x800f : BLUE;
    case 6:
        return x >= W / 4 && x < 3 * W / 4 && y >= H / 8 && y < 3 * H / 8 ? CYAN : BLUE;
    case 8:
        return x >= W / 4 && x < 3 * W / 4 && y >= H / 4 && y < 3 * H / 4 ? RED : BLUE;
    case 9:
        return x < W / 2 && y >= H / 2 ? MAGENTA : BLUE;
    case 10:
        return x < W / 2 ? (y >= H / 2 ? GREEN : WHITE) : BLUE;
    case 11:
        return y == 0 ? MAGENTA : BLUE;
    case 12:
        return x >= 13 && x < W - 5 && y >= 9 && y < 51 ? MAGENTA : BLUE;
    case 17: return RED;
    case 18: return GREEN;
    case 19: return BLUE;
    case 20: case 21: case 22:
    case 23: case 24: case 25:
        if (i >= 23) i -= 3;
        if (x < W / 2) return y < H / 2 ? MAGENTA : i == 21 ? BLUE : RED;
        if (i == 22) return y < H / 2 ? RED : GREEN;
        return y < H / 2 ? (i == 21 ? BLUE : YELLOW) : CYAN;
    case 7:
    case 26:
        return x >= W / 8 && x < 7 * W / 8 && y >= H / 4 && y < 3 * H / 4
                   ? x < W / 2 ? (y < H / 2 ? RED : CYAN) : (y < H / 2 ? GREEN : YELLOW)
                   : BLUE;
    default:
        return 0;
    }
}
static const DWORD tex[] = {0xff0000ff, 0xff00ff00, 0xffffff00, 0xff00ffff};
static BOOL has_extension(const GLubyte *list, const char *name)
{
    while (list && *list) {
        while (*list == ' ') ++list;
        unsigned n = 0;
        while (name[n] && name[n] == list[n]) ++n;
        if (!name[n] && (!list[n] || list[n] == ' ')) return TRUE;
        while (*list && *list != ' ') ++list;
    }
    return FALSE;
}

// MesaFX reads this opt-in with MSVCRT getenv. The CRT can already
// have its own copy of the environment by the time the EXE starts.
static BOOL enable_pointcast(void)
{
    HMODULE crt = GetModuleHandleA("msvcrt.dll");
    if (!crt) return FALSE;
    int (__cdecl *put)(const char *) = (void *)GetProcAddress(crt, "_putenv");
    char *(__cdecl *get)(const char *) = (void *)GetProcAddress(crt, "getenv");
    if (!put || !get || put("MESA_FX_POINTCAST=1")) return FALSE;
    const char *value = get("MESA_FX_POINTCAST");
    if (!value || value[0] != '1' || value[1]) return FALSE;
    if (!window_test) return TRUE;
    if (put("MESA_GLX_FX=w")) return FALSE;
    value = get("MESA_GLX_FX");
    return value && value[0] == 'w' && !value[1];
}

static BOOL probe(HMODULE m, BOOL front)
{
#define BIND(ret, name, ...)                                                                           \
    stage(#name);                                                                                      \
    ret(WINAPI *p##name)(__VA_ARGS__) = (void *)GetProcAddress(m, #name);                              \
    if (!p##name) return FALSE
    BIND(int, wglChoosePixelFormat, HDC, const PIXELFORMATDESCRIPTOR *);
    BIND(BOOL, wglSetPixelFormat, HDC, int, const PIXELFORMATDESCRIPTOR *);
    BIND(HGLRC, wglCreateContext, HDC);
    BIND(BOOL, wglMakeCurrent, HDC, HGLRC);
    BIND(BOOL, wglDeleteContext, HGLRC);
    BIND(BOOL, wglSwapBuffers, HDC);
    BIND(PROC, wglGetProcAddress, LPCSTR);
#define GL(fn)                                                                                         \
    stage(#fn);                                                                                        \
    __typeof__(&fn) p##fn = (void *)GetProcAddress(m, #fn);                                            \
    if (!p##fn) return FALSE
    BIND(int, wglDescribePixelFormat, HDC, int, UINT, PIXELFORMATDESCRIPTOR *);
    BIND(int, wglGetPixelFormat, HDC);
    GL(glFogi);
    GL(glFogf);
    GL(glFogfv);
    BIND(void, glFogCoordfEXT, GLfloat);
    GL(glGetIntegerv);
    GL(glClearDepth);
    GL(glClearStencil);
    GL(glStencilFunc);
    GL(glStencilMask);
    GL(glStencilOp);
    GL(glGetString);
    GL(glGetTexImage);
    GL(glGetTexLevelParameteriv);
    GL(glPixelStorei);
    BIND(void, glCompressedTexImage2DARB, GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const GLvoid *);
    BIND(void, glCompressedTexSubImage2DARB, GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLsizei, const GLvoid *);
    BIND(void, glGetCompressedTexImageARB, GLenum, GLint, GLvoid *);
    GL(glGetError);
    GL(glViewport);
    GL(glClearColor);
    GL(glClear);
    GL(glColor3f);
    GL(glTexEnvi);
    GL(glTexEnvfv);
    GL(glBegin);
    GL(glVertex3f);
    GL(glEnd);
    GL(glReadPixels);
    GL(glFinish);
    GL(glEnable);
    GL(glDisable);
    GL(glMatrixMode);
    GL(glOrtho);
    GL(glLoadIdentity);
    GL(glDepthFunc);
    GL(glScissor);
    GL(glBlendFunc);
    GL(glAlphaFunc);
    GL(glReadBuffer);
    GL(glTexCoord2f);
    GL(glTexImage2D);
    GL(glTexParameteri);
    GL(glColor4ub);
    GL(glTranslatef);
    GL(glScalef);
    GL(glDrawArrays);
    GL(glVertexPointer);
    GL(glFrustum);
    GL(glPushMatrix);
    GL(glPopMatrix);
    GL(glColorMask);
    GL(glDrawElements);
    GL(glEnableClientState);
    GL(glDisableClientState);
    GL(glTexSubImage2D);
    GL(glCopyTexSubImage2D);
    GL(glGenTextures);
    GL(glDeleteTextures);
    GL(glBindTexture);
    BIND(void, glBlendEquationEXT, GLenum);
    BIND(void, glActiveTextureARB, GLenum);
    BIND(void, glColorTableEXT, GLenum, GLenum, GLsizei, GLenum, GLenum, const GLvoid *);
#define QUAD(x0, y0, x1, y1, z, t)                                                                     \
    do {                                                                                               \
        pglBegin(GL_QUADS);                                                                            \
        pglTexCoord2f(0, 0);                                                                           \
        pglVertex3f(x0, y0, z);                                                                        \
        pglTexCoord2f(t, 0);                                                                           \
        pglVertex3f(x1, y0, z);                                                                        \
        pglTexCoord2f(t, t);                                                                           \
        pglVertex3f(x1, y1, z);                                                                        \
        pglTexCoord2f(0, t);                                                                           \
        pglVertex3f(x0, y1, z);                                                                        \
        pglEnd();                                                                                      \
    } while (0)
    stage("Window");
    DWORD style = (window_test ? WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX : WS_POPUP) | WS_VISIBLE;
    RECT bounds = {0, 0, W, H};
    if (window_test && (!AdjustWindowRect(&bounds, style, FALSE) || !OffsetRect(&bounds, 144, 104))) return FALSE;
    HWND window = CreateWindowExA(0, "RSOpenGL", "RS OpenGL", style, bounds.left, bounds.top,
                                  bounds.right - bounds.left, bounds.bottom - bounds.top, NULL,
                                  NULL, GetModuleHandleA(NULL), NULL);
    if (!window) return FALSE;
    stage("Device context");
    HDC dc = GetDC(window);
    HGLRC rc = NULL;
    BOOL ok = FALSE;
    if (!dc) goto quit;
    stage("Choose pixel format");
    PIXELFORMATDESCRIPTOR pfd = {.nSize = sizeof(pfd),
                                 .nVersion = 1,
                                 .dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                 .iPixelType = PFD_TYPE_RGBA,
                                 .cColorBits = 16,
                                 .cDepthBits = 16,
                                 .iLayerType = PFD_MAIN_PLANE};
    int count_pfd = pwglDescribePixelFormat(dc, 1, 0, NULL);
    stage("WGL table");
    if (count_pfd != 2 && count_pfd != 4) goto quit;
    PIXELFORMATDESCRIPTOR partial = {0};
    if (pwglDescribePixelFormat(dc, 1, sizeof partial, NULL) != count_pfd ||
        pwglDescribePixelFormat(dc, count_pfd + 1, sizeof partial, &partial) ||
        pwglDescribePixelFormat(dc, 1, sizeof(WORD), &partial) != count_pfd ||
        partial.nSize != sizeof(WORD) || partial.nVersion) goto quit;
    for (int i = 1; i <= count_pfd; ++i) {
        PIXELFORMATDESCRIPTOR f = {0};
        if (pwglDescribePixelFormat(dc, i, sizeof f, &f) != count_pfd ||
            !!(f.dwFlags & PFD_DOUBLEBUFFER) != !(i & 1) ||
            f.cColorBits != (i < 3 ? 16 : 32) || f.cDepthBits != (i < 3 ? 16 : 24) ||
            (i > 2 && (f.cAlphaBits != 8 || f.cStencilBits != 8))) goto quit;
    }
    if (wide_test) {
        if (count_pfd != 4) {
            stage("32/24/8 unavailable");
            goto quit;
        }
        if (front) pfd.dwFlags &= ~PFD_DOUBLEBUFFER;
        pfd.cColorBits = 32;
        pfd.cAlphaBits = 8;
        pfd.cDepthBits = 24;
        pfd.cStencilBits = 8;
    }
    stage("Set pixel format");
    int fmt = pwglChoosePixelFormat(dc, &pfd);
    if (fmt != (front ? 3 : wide_test ? 4 : 2) || !pwglSetPixelFormat(dc, fmt, &pfd)) goto quit;
    if (pwglSetPixelFormat(dc, count_pfd + 1, &pfd) ||
        pwglSetPixelFormat(dc, 0, NULL) || pwglGetPixelFormat(dc) != fmt) goto quit;
    stage("Create context");
    rc = pwglCreateContext(dc);
    if (!rc) goto quit;
    stage("Make current");
    if (!pwglMakeCurrent(dc, rc)) goto quit;
    stage("GL_RENDERER");
    const GLubyte *s = pglGetString(GL_RENDERER);
    if (!s) goto quit;
    lstrcpynA(info, (const char *)s, sizeof info);
    stage("GL_ARB_texture_mirrored_repeat");
    const GLubyte *ext = pglGetString(GL_EXTENSIONS);
    if (!has_extension(ext, "GL_ARB_texture_mirrored_repeat")) goto quit;
    if (blend_test) {
        stage("GL_EXT_blend_subtract");
        if (!has_extension(ext, "GL_EXT_blend_subtract")) goto quit;
        stage("GL_NV_blend_square");
        if (!has_extension(ext, "GL_NV_blend_square")) goto quit;
    }
    if (fog_test) {
        stage("GL_EXT_fog_coord");
        if (!has_extension(ext, "GL_EXT_fog_coord")) goto quit;
    }
    if (large_test) {
        GLint limit = 0;
        stage("GL_MAX_TEXTURE_SIZE 2048");
        pglGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
        if (limit != 2048) goto quit;
    }
    if (ycbcr_test) {
        stage("GL_MESA_ycbcr_texture");
        if (!has_extension(ext, "GL_MESA_ycbcr_texture") ||
            !has_extension(ext, "GL_SGIS_generate_mipmap")) goto quit;
    }
    if (fxt1_test) {
        stage("GL_3DFX_texture_compression_FXT1");
        if (!has_extension(ext, "GL_ARB_texture_compression") ||
            !has_extension(ext, "GL_3DFX_texture_compression_FXT1")) goto quit;
    }
    if (s3tc_test) {
        stage("GL_EXT_texture_compression_s3tc");
        if (!has_extension(ext, "GL_ARB_texture_compression") ||
            !has_extension(ext, "GL_EXT_texture_compression_s3tc") ||
            !has_extension(ext, "GL_SGIS_generate_mipmap")) goto quit;
    }
    if (combine_test) {
        stage("GL_ARB_texture_env_combine");
        if (!has_extension(ext, "GL_ARB_texture_env_combine") ||
            !has_extension(ext, "GL_EXT_texture_env_combine")) goto quit;
    }
    stage("GL_ARB_multitexture");
    if (!has_extension(ext, "GL_ARB_multitexture")) goto quit;
    stage("GL_EXT_paletted_texture");
    if (!has_extension(ext, "GL_EXT_paletted_texture")) goto quit;
    GLuint objects[2], large_object = 0;
    // Keep the system pointer visible over alternating pages until
    // the final swap. It must never contaminate the GL back buffer.
    SetCursorPos(110, 220);
    SetCursor(LoadCursorA(NULL, W == 800 ? IDC_WAIT : IDC_ARROW));
    stage("Render");
    pglViewport(0, 0, W, H);
    pglMatrixMode(GL_PROJECTION);
    pglLoadIdentity();
    pglOrtho(0, W, 0, H, -1, 1);
    pglMatrixMode(GL_MODELVIEW);
    pglDisable(GL_DITHER);
    pglReadBuffer(front ? GL_FRONT : GL_BACK);
    if (wide_test) {
#include "check-rgba.inc"
        goto readback;
    }
    int len = 0;
    unsigned count = COUNT + (blend_test ? BLEND_CASES : fog_test ? FOG_CASES : large_test ? 15 : ycbcr_test ? 8 :
                              fxt1_test ? 10 : s3tc_test ? 12 : combine_test ? ENV_CASES : 0);
    for (unsigned pass = 0; pass < count; ++pass) {
        // Return to the original modulate and default texture for the
        // final swap, so both routes check the same on-screen image.
        unsigned i = pass < COUNT-1 ? pass : pass+1 == count ? COUNT-1 : pass+1;
        pglLoadIdentity();
        pglColor3f(1, 1, 1);
        pglClearColor(0, 0, i == 19 ? 0 : 1, 1);
        pglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (blend_test && i >= COUNT) {
            unsigned idx = i-COUNT;
            enum { EQ_ADD = 0x8006, EQ_SUB = 0x800a, EQ_REV = 0x800b };
            pglEnable(GL_BLEND);
            pglBlendEquationEXT(idx == 1 ? EQ_SUB : idx == 2 ? EQ_REV : EQ_ADD);
            pglBlendFunc(idx == 3 ? GL_SRC_COLOR : idx == 4 ? GL_ONE_MINUS_SRC_COLOR : GL_ONE,
                         idx == 5 ? GL_DST_COLOR : idx == 6 ? GL_ONE_MINUS_DST_COLOR : GL_ONE);
            pglColor4ub(idx == 3 ? 128 : 255, 0, 0, 255);
            QUAD(0, 0, W, H, 0, 1);
            pglDisable(GL_BLEND);
        } else if (fog_test && i >= COUNT) {
            // At a common eye depth of four the four strips have
            // independent fog distances. Switch sources without
            // changing the linear ramp or the projection.
            static const GLfloat fog_color[] = {0, 0, 1, 1};
            static const GLfloat distances[3][4] = {{0,2,4,7}, {0,1,2,4}, {0,1,2,6}};
            unsigned j = i - COUNT;
            pglMatrixMode(GL_PROJECTION);
            pglPushMatrix();
            pglLoadIdentity();
            pglFrustum(-1, 1, -1, 1, 1, 16);
            pglMatrixMode(GL_MODELVIEW);
            pglFogi(FOG_SOURCE_EXT, j == 1 ? FRAGMENT_DEPTH_EXT : FOG_COORD_EXT);
            pglFogi(GL_FOG_MODE, j < 3 ? GL_LINEAR : j == 3 ? GL_EXP : GL_EXP2);
            pglFogfv(GL_FOG_COLOR, fog_color);
            pglFogf(GL_FOG_START, 1);
            pglFogf(GL_FOG_END, 6);
            pglFogf(GL_FOG_DENSITY, .5f);
            pglEnable(GL_FOG);
            pglColor3f(1, 0, 0);
            pglBegin(GL_QUADS);
            for (int col = 0; col < 4; ++col) {
                int x = 2*col - 4;
                pglFogCoordfEXT(distances[j < 3 ? 0 : j-2][col]);
                pglVertex3f(x, -4, -4);
                pglVertex3f(x+2, -4, -4);
                pglVertex3f(x+2, 4, -4);
                pglVertex3f(x, 4, -4);
            }
            pglEnd();
            if (j + 1 == FOG_CASES) {
                pglDisable(GL_FOG);
                pglFogi(FOG_SOURCE_EXT, FRAGMENT_DEPTH_EXT);
            }
            pglMatrixMode(GL_PROJECTION);
            pglPopMatrix();
            pglMatrixMode(GL_MODELVIEW);
        } else if (large_test && i >= COUNT) switch (i) {
#include "check-large.inc"
        } else if (ycbcr_test && i >= COUNT) switch (i) {
#include "check-ycbcr.inc"
        } else if (fxt1_test && i >= COUNT) switch (i) {
#include "check-fxt1.inc"
        } else if (s3tc_test && i >= COUNT) switch (i) {
#include "check-s3tc.inc"
        } else switch (i) {
        case 0:
            pglColor3f(1, 0, 0);
            pglBegin(GL_TRIANGLES);
            pglVertex3f(0, 0, 0);
            pglVertex3f(W, 0, 0);
            pglVertex3f(0, H, 0);
            pglEnd();
            break;
        case 1:
            pglEnable(GL_DEPTH_TEST);
            pglDepthFunc(GL_LESS);
            pglColor3f(0, 1, 0);
            QUAD(W / 8, H / 4, 5 * W / 8, 3 * H / 4, .5f, 1);
            pglColor3f(1, 0, 0);
            QUAD(3 * W / 8, H / 8, 7 * W / 8, 5 * H / 8, -.5f, 1);
            pglDisable(GL_DEPTH_TEST);
            break;
        case 2:
        case 3:
        case 7:
        case 26:
            pglEnable(GL_TEXTURE_2D);
            if (i == 2) {
                pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, tex);
            } else if (i == 3) {
                const DWORD alpha[] = {0xff0000ff, 0x0000ff00, 0x00ffff00, 0xff00ffff};
                pglTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, alpha);
                pglEnable(GL_ALPHA_TEST);
                pglAlphaFunc(GL_GREATER, .5f);
            }
            if (i == 7 || i == 26)
                QUAD(W / 8, H / 4, 7 * W / 8, 3 * H / 4, 0, 1);
            else
                QUAD(0, 0, W, H, 0, 2);
            pglDisable(GL_ALPHA_TEST);
            pglDisable(GL_TEXTURE_2D);
            break;
        case 13: case 14: case 15: case 16: {
            // Test each wrap axis, both on negative coordinates, then
            // restore ordinary repeat without reloading the texture.
            unsigned axes = i-12;
            pglEnable(GL_TEXTURE_2D);
            pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (axes & 1) ? MIRRORED_REPEAT_ARB : GL_REPEAT);
            pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (axes & 2) ? MIRRORED_REPEAT_ARB : GL_REPEAT);
            if (i == 15) {
                pglMatrixMode(GL_TEXTURE);
                pglTranslatef(-1, -1, 0);
            }
            QUAD(0, 0, W, H, 0, 2);
            if (i == 15) {
                pglLoadIdentity();
                pglMatrixMode(GL_MODELVIEW);
            }
            pglDisable(GL_TEXTURE_2D);
            break;
        }
        case 20: case 21: case 22:
        case 23: case 24: case 25: {
            // Packed BGRA uses ARGB8888 unconditionally. The same
            // values in GL_RGBA8 need TEXFMT to avoid ARGB4444.
            unsigned phase = (i - 20) % 3;
            static const BYTE rgba[] = {255,0,255,129, 255,255,0,128, 255,0,0,127, 0,255,255,255};
            static const BYTE update[] = {255,0,0,255, 0,255,0,255};
            static const DWORD packed[] = {0x81ff00ff, 0x80ffff00, 0x7fff0000, 0xff00ffff};
            static const DWORD column[] = {0xffff0000, 0xff00ff00};
            if (!phase) {
                pglGenTextures(1, objects);
                pglBindTexture(GL_TEXTURE_2D, objects[0]);
                pglEnable(GL_TEXTURE_2D);
                pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                if (i == 20)
                    pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, BGRA, UINT_8888_REV, packed);
                else
                    pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            } else if (phase == 1) {
                pglEnable(GL_ALPHA_TEST);
                pglAlphaFunc(GL_GREATER, 128.f / 255.f);
            } else {
                pglDisable(GL_ALPHA_TEST);
                if (i == 22)
                    pglTexSubImage2D(GL_TEXTURE_2D, 0, 1, 0, 1, 2, BGRA, UINT_8888_REV, column);
                else
                    pglTexSubImage2D(GL_TEXTURE_2D, 0, 1, 0, 1, 2, GL_RGBA, GL_UNSIGNED_BYTE, update);
            }
            QUAD(0, 0, W, H, 0, 1);
            if (phase == 2) {
                pglDisable(GL_TEXTURE_2D);
                pglBindTexture(GL_TEXTURE_2D, 0);
                pglDeleteTextures(1, objects);
            }
            break;
        }
        case 17: case 18: case 19: {
            // Both units read index 37. Yellow times magenta is red.
            // Change only the second palette, then only the first.
            static const BYTE indices[] = {37,37,0,0, 37,37,0,0};
            static DWORD table[256];
            if (i == 17) {
                pglGenTextures(2, objects);
                for (unsigned u = 0; u < 2; ++u) {
                    pglActiveTextureARB(TEX0_ARB + u);
                    pglBindTexture(GL_TEXTURE_2D, objects[u]);
                    pglEnable(GL_TEXTURE_2D);
                    pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                    pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                    pglTexImage2D(GL_TEXTURE_2D, 0, CI8_EXT, 2, 2, 0, GL_COLOR_INDEX, GL_UNSIGNED_BYTE, indices);
                    table[37] = u ? 0xffff00ff : 0xff00ffff;
                    pglColorTableEXT(GL_TEXTURE_2D, GL_RGBA, 256, GL_RGBA, GL_UNSIGNED_BYTE, table);
                }
            } else {
                pglActiveTextureARB(TEX0_ARB + (i == 18));
                table[37] = i == 18 ? 0xffffff00 : 0xffff00ff;
                pglColorTableEXT(GL_TEXTURE_2D, GL_RGBA, 256, GL_RGBA, GL_UNSIGNED_BYTE, table);
            }
            pglActiveTextureARB(TEX0_ARB);
            QUAD(0, 0, W, H, 0, 1);
            if (i == 19) {
                for (int u = 1; u >= 0; --u) {
                    pglActiveTextureARB(TEX0_ARB + u);
                    pglDisable(GL_TEXTURE_2D);
                    pglBindTexture(GL_TEXTURE_2D, 0);
                }
                pglDeleteTextures(2, objects);
            }
            break;
        }
        case 4:
            pglEnable(GL_SCISSOR_TEST);
            pglScissor(19, 11, W - 72, H - 132);
            pglClearColor(1, 1, 0, 1);
            pglClear(GL_COLOR_BUFFER_BIT);
            pglDisable(GL_SCISSOR_TEST);
            break;
        case 5:
            pglEnable(GL_BLEND);
            pglBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            pglColor4ub(255, 0, 0, 128);
            QUAD(W / 4, 0, 3 * W / 4, H, 0, 1);
            pglDisable(GL_BLEND);
            break;
        case 8:
            pglMatrixMode(GL_PROJECTION);
            pglPushMatrix();
            pglLoadIdentity();
            pglFrustum(-1, 1, -1, 1, 1, 8);
            pglColor3f(1, 0, 0);
            QUAD(-1, -1, 1, 1, -2, 1);
            pglPopMatrix();
            pglMatrixMode(GL_MODELVIEW);
            break;
        case 9:
        case 11:
        case 12:
            pglEnable(GL_SCISSOR_TEST);
            if (i == 9)
                pglScissor(0, H / 2, W / 2, H / 2);
            else if (i == 11)
                pglScissor(0, 0, W, 1);
            else
                pglScissor(13, 9, W - 18, 42);
            pglColorMask(GL_TRUE, GL_FALSE, GL_FALSE, GL_FALSE);
            pglClearColor(1, 1, 0, 1);
            pglClear(GL_COLOR_BUFFER_BIT);
            pglColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            pglDisable(GL_SCISSOR_TEST);
            break;
        case 10: {
            static const GLubyte index[] = {0, 1, 2, 2, 1, 3};
            static const GLfloat v[] = {-1, 0, 1, 0, -1, 1, 1, 1};
            pglScalef(W / 2, H / 2, 1);
            pglEnableClientState(GL_VERTEX_ARRAY);
            pglVertexPointer(2, GL_FLOAT, 0, v);
            pglDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_BYTE, index);
            pglTranslatef(0, 1, 0);
            pglColor3f(0, 1, 0);
            pglDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_BYTE, index);
            pglDisableClientState(GL_VERTEX_ARRAY);
            break;
        }
        case 27: case 28: case 29: case 30:
        case 31: case 32: case 33: case 34:
        case 35: case 36: case 37: case 38:
        case 39: case 40: case 41: case 42:
        case 43: case 44: case 45: case 46: {
            // Test OpenGL commands, independently of the Glide probe.
            // A single texel avoids coupling combiner checks to filtering.
            GLuint image[2];
            unsigned units = i == 42 ? 2 : 1;
            pglGenTextures(units, image);
            for (unsigned u = 0; u < units; ++u) {
                DWORD rgba = u ? 0xffff0000u : 0xff0000ffu;
                pglActiveTextureARB(TEX0_ARB + u);
                pglBindTexture(GL_TEXTURE_2D, image[u]);
                pglEnable(GL_TEXTURE_2D);
                pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                pglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                pglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &rgba);
                pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
            }
            GLenum color = GL_REPLACE, alpha = GL_REPLACE;
            GLenum arg[] = {GL_TEXTURE, ENV_CONSTANT, ENV_PRIMARY};
            GLenum rgb_op[] = {GL_SRC_COLOR, GL_SRC_COLOR, GL_SRC_ALPHA};
            GLenum a_op[] = {GL_SRC_ALPHA, GL_SRC_ALPHA, GL_SRC_ALPHA};
            GLfloat constant[] = {0,0,1,0};
            int scale_rgb = 1, scale_a = 1;
            pglColor4ub(255,255,255,64);
            switch (i) {
            case 27: rgb_op[0] = GL_ONE_MINUS_SRC_COLOR; break;
            case 28:
                pglColor4ub(128,128,128,255);
                color = GL_MODULATE;
                arg[1] = ENV_PRIMARY;
                scale_rgb = 2;
                break;
            case 29: color = GL_ADD; break;
            case 30: color = ENV_INTERPOLATE; break;
            case 31:
                color = ENV_ADD_SIGNED;
                constant[1] = 1;
                constant[2] = 0;
                break;
            case 32:
                color = ENV_SUBTRACT;
                constant[0] = constant[1] = 1;
                constant[2] = 0;
                arg[0] = ENV_CONSTANT;
                arg[1] = GL_TEXTURE;
                break;
            case 33:
                pglColor4ub(255,0,255,255);
                color = ENV_INTERPOLATE;
                constant[1] = 1;
                rgb_op[2] = GL_SRC_COLOR;
                break;
            case 34:
                pglColor4ub(255,255,255,0);
                color = ENV_INTERPOLATE;
                rgb_op[2] = GL_ONE_MINUS_SRC_ALPHA;
                break;
            case 35: alpha = ENV_INTERPOLATE; break;
            case 36: alpha = ENV_ADD_SIGNED; break;
            case 37:
                alpha = ENV_SUBTRACT;
                constant[3] = 192.f / 255.f;
                scale_a = 2;
                break;
            case 38:
                pglColor4ub(255,255,255,0);
                color = ENV_INTERPOLATE;
                rgb_op[1] = GL_ONE_MINUS_SRC_COLOR;
                break;
            case 39:
                color = ENV_SUBTRACT;
                arg[0] = ENV_PRIMARY;
                arg[1] = GL_TEXTURE;
                rgb_op[1] = GL_ONE_MINUS_SRC_COLOR;
                break;
            case 40:
                color = ENV_ADD_SIGNED;
                rgb_op[0] = GL_ONE_MINUS_SRC_COLOR;
                constant[0] = constant[1] = 1;
                constant[2] = 0;
                break;
            case 41: a_op[0] = GL_ONE_MINUS_SRC_ALPHA; break;
            case 42:
                color = GL_ADD;
                arg[1] = ENV_PREVIOUS;
                break;
            case 43:
                pglColor4ub(0,255,0,255);
                constant[1] = 1;
                constant[2] = 0;
                arg[0] = ENV_PRIMARY;
                rgb_op[0] = rgb_op[1] = GL_ONE_MINUS_SRC_COLOR;
                color = ENV_ADD_SIGNED;
                break;
            case 44:
                color = ENV_SUBTRACT;
                arg[0] = ENV_PRIMARY;
                arg[1] = GL_TEXTURE;
                rgb_op[1] = GL_ONE_MINUS_SRC_COLOR;
                scale_rgb = 2;
                break;
            case 45:
                pglColor4ub(255,255,255,128);
                constant[1] = 1;
                constant[2] = 0;
                color = ENV_INTERPOLATE;
                rgb_op[0] = rgb_op[1] = GL_ONE_MINUS_SRC_COLOR;
                scale_rgb = 2;
                break;
            case 46:
                alpha = ENV_SUBTRACT;
                a_op[1] = GL_ONE_MINUS_SRC_ALPHA;
                scale_a = 2;
                break;
            }
            pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, ENV_COMBINE);
            pglTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, constant);
            pglTexEnvi(GL_TEXTURE_ENV, ENV_RGB, color);
            pglTexEnvi(GL_TEXTURE_ENV, ENV_ALPHA, alpha);
            pglTexEnvi(GL_TEXTURE_ENV, ENV_RGB_SCALE, scale_rgb);
            pglTexEnvi(GL_TEXTURE_ENV, GL_ALPHA_SCALE, scale_a);
            for (unsigned a = 0; a < 3; ++a) {
                pglTexEnvi(GL_TEXTURE_ENV, ENV_SOURCE_RGB+a, arg[a]);
                pglTexEnvi(GL_TEXTURE_ENV, ENV_SOURCE_ALPHA+a, arg[a]);
                pglTexEnvi(GL_TEXTURE_ENV, ENV_OPERAND_RGB+a, rgb_op[a]);
                pglTexEnvi(GL_TEXTURE_ENV, ENV_OPERAND_ALPHA+a, a_op[a]);
            }
            if ((i >= 35 && i <= 37) || i == 41 || i == 46) {
                pglEnable(GL_ALPHA_TEST);
                pglAlphaFunc(GL_LESS, .75f);
            }
            if (i >= 43) QUAD(32, 32, 96, 96, 0, 1);
            else QUAD(0, 0, W, H, 0, 1);
            pglDisable(GL_ALPHA_TEST);
            for (unsigned u = 0; u < units; ++u) {
                pglActiveTextureARB(TEX0_ARB+u);
                pglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
                pglDisable(GL_TEXTURE_2D);
                pglBindTexture(GL_TEXTURE_2D, 0);
            }
            pglActiveTextureARB(TEX0_ARB);
            pglDeleteTextures(units, image);
            break;
        }
        case 6: {
            static const float coords[] = {-1, -1, 1, -1, -1, 1, 1, 1};
            pglTranslatef(W / 2, H / 4, 0);
            pglScalef(W / 4, H / 8, 1);
            pglColor3f(0, 1, 1);
            pglEnableClientState(GL_VERTEX_ARRAY);
            pglVertexPointer(2, GL_FLOAT, 0, coords);
            pglDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            pglDisableClientState(GL_VERTEX_ARRAY);
            break;
        }
        }
        pglFinish();
        unsigned rt = pglGetError();
        pglReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgb);
        unsigned rd = pglGetError(), n = 0, first = 0, actual = 0, expected = 0;
        glerror |= rt | rd;
        for (unsigned y = 0; y < H; ++y)
            for (unsigned x = 0; x < W; ++x) {
                const BYTE *p = rgb + 4 * (y * W + x);
                unsigned col = (p[0] >> 3) * 2048 + (p[1] >> 2) * 32 + (p[2] >> 3);
                unsigned ref = refcolor(i, x, y);
                if (col == ref) continue;
                if (++n == 1) {
                    first = y * W + x;
                    actual = col;
                    expected = ref;
                }
            }
        wrong += n;
        samples += W * H;
        if ((n || rt || rd) && len < 320)
            len += wsprintfA(report + len, "\n%u  GL %04X / %04X  %u at %u,%u got %04X need %04X", i,
                             rt, rd, n, first % W, first / W, actual, expected);
        if (i + 1 == COUNT) SetCursor(NULL);
        stage("Swap");
        if (!pwglSwapBuffers(dc)) goto quit;
    }
readback:
    stage("Readback");
    ok = !wrong && !glerror;
    if (ok && !front && W == (window_test ? 640 : 1024)) {
        MSG ev;
        while (GetMessageA(&ev, NULL, 0, 0) > 0 && ev.message != WM_CLOSE && ev.message != WM_KEYDOWN) {
            TranslateMessage(&ev);
            DispatchMessageA(&ev);
        }
    }
quit:;
    DWORD err = GetLastError();
    if (rc) {
        if (!pwglMakeCurrent(NULL, NULL)) ok = FALSE;
        if (!pwglDeleteContext(rc)) ok = FALSE;
    }
    if (dc) ReleaseDC(window, dc);
    DestroyWindow(window);
    SetLastError(err);
    return ok;
}

void start(void)
{
    for (const char *arg = GetCommandLineA(); *arg; ++arg)
        if (*arg == ' ' && !lstrcmpiA(arg+1, "/combine")) combine_test = TRUE;
        else if (*arg == ' ' && !lstrcmpiA(arg+1, "/s3tc")) s3tc_test = TRUE;
        else if (*arg == ' ' && !lstrcmpiA(arg+1, "/fxt1")) fxt1_test = TRUE;
        else if (*arg == ' ' && !lstrcmpiA(arg+1, "/ycbcr")) ycbcr_test = TRUE;
        else if (*arg == ' ' && !lstrcmpiA(arg+1, "/large")) large_test = TRUE;
        else if (*arg == ' ' && !lstrcmpiA(arg+1, "/rgba")) wide_test = TRUE;
        else if (*arg == ' ' && !lstrcmpiA(arg+1, "/window")) window_test = wide_test = TRUE;
        else if (*arg == ' ' && !lstrcmpiA(arg+1, "/fog")) fog_test = TRUE;
        else if (*arg == ' ' && !lstrcmpiA(arg+1, "/blend")) blend_test = TRUE;
    WNDCLASSA wc = {.style = CS_OWNDC,
                    .lpfnWndProc = DefWindowProcA,
                    .hInstance = GetModuleHandleA(NULL),
                    .lpszClassName = "RSOpenGL"};
    POINT original;
    BOOL got_position = GetCursorPos(&original);
    HMODULE m = load_mesa();
    if (m) stage("Pointcast");
    BOOL ok = m && enable_pointcast();
    if (ok) {
        stage("Window class");
        ok = RegisterClassA(&wc);
    }
    static const UINT dims[][2] = {{640, 480}, {800, 600}, {1024, 768}};
    for (unsigned i = 0; ok && i < 3; ++i) {
        static const UINT clients[][2] = {{384, 224}, {512, 320}, {640, 400}};
        W = window_test ? clients[i][0] : dims[i][0];
        H = window_test ? clients[i][1] : dims[i][1];
        // A single-buffer visual presents directly. Exercise it before
        // the double-buffered visual, which holds the last swap.
        ok = (!wide_test || window_test || probe(m, TRUE)) && probe(m, FALSE);
    }
    DWORD err = GetLastError();
    if (m && !FreeLibrary(m) && ok) {
        err = GetLastError();
        lstrcpyA(step, "Unload Mesa");
        ok = FALSE;
    }
    if (created && !DeleteFileA(path) && ok) {
        err = GetLastError();
        lstrcpyA(step, "Remove temporary file");
        ok = FALSE;
    }
    if (glide) FreeLibrary(glide);
    if (got_position) SetCursorPos(original.x, original.y);
    wsprintfA(msg, "%s  %s  %ux%u  Windows %lu  GL %04X\n%s\n%u / %u differ%s", ok ? "PASS" : "FAIL",
              step, W, H, ok ? 0 : err, glerror, info, wrong, samples, report);
    MessageBoxA(NULL, msg, "RS OpenGL", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    ExitProcess(!ok);
}
