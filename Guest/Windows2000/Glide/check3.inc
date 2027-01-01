/* Glide 3 conformance cases using application-defined records.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "../../../Sources/NP2Core/rs/voodoo2/glide8.h"
typedef struct { int mode, rate, colors, aux; } Query;
API(BOOL, grSstWinClose, unsigned);
API(void, grEnable, unsigned);
API(void, grDisable, unsigned);
API(BOOL, grSelectContext, unsigned);
API(void, grTexDownloadTable, unsigned, const void *);
API(void, grTexDownloadTablePartial, unsigned, const void *, int, int);
API(BOOL, grLfbWriteRegion, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, BOOL, int, const void *);
API(unsigned, grGet, unsigned, unsigned, int *);
API(const char *, grGetString, unsigned);
API(FARPROC, grGetProcAddress, const char *);
API(int, grQueryResolutions, const Query *, Query *);
API(BOOL, grReset, unsigned);
API(void, grGlideGetVertexLayout, void *);
API(void, grGlideSetVertexLayout, const void *);
API(void, grVertexLayout, unsigned, int, unsigned);
API(void, grDrawVertexArray, unsigned, unsigned, const void *);
API(void, grDrawVertexArrayContiguous, unsigned, unsigned, const void *, unsigned);
API(void, grViewport, int, int, int, int);
API(void, grCoordinateSpace, unsigned);
API(void, grDepthRange, float, float);
API(void, grFlush, void);
API(void, grFinish, void);
API(void, grSetNumPendingBuffers, int);

static BYTE layout_bytes[128];
static BOOL smooth_test;
#include "check-smooth.inc"

static BOOL smooth_tiles3(void)
{
    step = "Video filter";
    // Alternate the requested setting. Restore it only via the opaque
    // state, then compare with the unmodified memory on each page.
    if (frames & 1) grEnable(5);
    else grDisable(5);
    grGlideGetState(saved);
    if (frames & 1) grDisable(5);
    else grEnable(5);
    grGlideSetState(saved);
    for (unsigned y = 0; y < SIDE; ++y) for (unsigned x = 0; x < W; ++x)
        pixels[y][x] = stripe(x, y);
    grLfbWriteColorSwizzle(FALSE, FALSE);
    return grLfbWriteRegion(BACK, LEFT, TOP + 6*SIDE, 0, W, SIDE, FALSE, sizeof pixels[0], pixels);
}

static BOOL read_stripes3(unsigned page)
{
    for (unsigned y = 0; y < SIDE; ++y) for (unsigned x = 0; x < W; ++x)
        pixels[y][x] = 0;
    if (!grLfbReadRegion(page, LEFT, TOP + 6*SIDE, W, SIDE, sizeof pixels[0], pixels)) return FALSE;
    for (unsigned y = 0; y < SIDE; ++y) for (unsigned x = 0; x < W; ++x) {
        wanted = stripe(x, y);
        actual = pixels[y][x];
        if (wanted != actual) {
            failed_x = x;
            failed_y = y + 6*SIDE;
            return FALSE;
        }
        ++samples;
    }
    return TRUE;
}

static BOOL has_extension(const char *name)
{
    const char *list = grGetString(0xa0);
    while (list && *list) {
        while (*list == ' ') ++list;
        unsigned n = 0;
        while (name[n] && list[n] == name[n]) ++n;
        if (!name[n] && (!list[n] || list[n] == ' ')) return TRUE;
        while (*list && *list != ' ') ++list;
    }
    return FALSE;
}

static const char *missing_extension;

static BOOL extensions3(void)
{
    if (has_extension("PIXEXT")) {
        static const char *const functions[] = {
            "grSstWinOpenExt", "grColorMaskExt", "grStencilFuncExt", "grStencilMaskExt",
            "grStencilOpExt", "grBufferClearExt", "grLfbConstantStencilExt",
            "grTBufferWriteMaskExt", "grAlphaBlendFunctionExt"
        };
        step = "PIXEXT negotiation";
        int reply;
        if (grGet(RS8_GLIDE_EQ_QUERY, sizeof reply, &reply) != sizeof reply ||
            reply != RS8_GLIDE_EQ_REPLY) return FALSE;
        for (unsigned j = 0; j < sizeof functions / sizeof *functions; ++j)
            if (!grGetProcAddress(functions[j])) return FALSE;
    }
    if (buffer_test || no_buffer_test) {
        static const char *const functions[] = {"grTextureBufferExt", "grTextureAuxBufferExt", "grAuxBufferExt"};
        step = "TEXTUREBUFFER negotiation";
        if (!!has_extension("TEXTUREBUFFER") != !!buffer_test) {
            if (buffer_test) missing_extension = "TEXTUREBUFFER";
            return FALSE;
        }
        for (unsigned j = 0; j < 3; ++j)
            if (!!grGetProcAddress(functions[j]) != !!buffer_test) return FALSE;
    }
    if (combine_test || no_combine_test) {
        static const char *const functions[] = {"grColorCombineExt", "grAlphaCombineExt",
            "grTexColorCombineExt", "grTexAlphaCombineExt", "grConstantColorValueExt"};
        step = "COMBINE negotiation";
        if (!!has_extension("COMBINE") != !!combine_test) return FALSE;
        for (unsigned j = 0; j < 5; ++j)
            if (!!grGetProcAddress(functions[j]) != !!combine_test) return FALSE;
    }
    const char *name = uma_test ? "TEXUMA" : (fxt1_test || dxt_test || video_test) ? "TEXFMT" : texchroma_test ? "TEXCHROMA" :
                       range_test ? "CHROMARANGE" : fog_test ? "FOGCOORD" :
                       mirror_test ? "TEXMIRROR" : (palette_test || pointcast_test) ? "PALETTE6666" :
                       gamma_test ? "GETGAMMA" : NULL;
    if (!name || has_extension(name)) return TRUE;
    missing_extension = name;
    return FALSE;
}

typedef struct { DWORD id; HMONITOR monitor; DWORD reserved; } DeviceRecord3;
typedef unsigned (WINAPI *QueryDevices3)(DeviceRecord3 *, unsigned);

typedef char *(WINAPI *Setting3)(const char *);

static BOOL settings3(void)
{
    const char *before = step;
    step = "Glide 3 settings";
    Setting3 query = (Setting3)grGetProcAddress("grGetRegistryOrEnvironmentStringExt");
    if (!query || query(NULL) || query("")) return FALSE;

    // Use a new name in this process only. Leave user settings alone.
    char name[64];
    wsprintfA(name, "FX_GLIDE_RS_TEST_%08lx", GetCurrentProcessId());
    if (query(name) || !SetEnvironmentVariableA(name, "17")) return FALSE;
    const char *p = query(name);
    BOOL ok = p && !lstrcmpA(p, "17") && SetEnvironmentVariableA(name, "3");
    if (ok) {
        p = query(name);
        ok = p && !lstrcmpA(p, "3");
    }
    if (!SetEnvironmentVariableA(name, NULL) || !ok || query(name)) return FALSE;
    step = before;
    return TRUE;
}

static BOOL devices3(void)
{
    const char *before = step;
    step = "Glide device and primary monitor";
    QueryDevices3 query = (QueryDevices3)grGetProcAddress("grDeviceQueryExt");
    if (!query || has_extension("SURFACE") || query(NULL, 0) != 1 || query(NULL, 1) != 1)
        return FALSE;
    DeviceRecord3 list[2] = {{7, NULL, 0x13579bdf}, {8, NULL, 0x2468ace0}};
    if (query(list, 0) != 1 || list[0].id != 7 || list[0].monitor) return FALSE;
    HMONITOR primary = MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTONULL);
    if (!primary) return FALSE;
    for (unsigned n = 1; n <= 2; ++n) {
        list[0].id = 7;
        list[0].monitor = NULL;
        if (query(list, n) != 1 || list[0].id != 0 || list[0].monitor != primary ||
            list[0].reserved != 0x13579bdf || list[1].id != 8 || list[1].monitor ||
            list[1].reserved != 0x2468ace0) return FALSE;
    }
    step = before;
    return TRUE;
}

static BOOL query3(void)
{
    if (!extensions3() || !devices3() || !settings3()) return FALSE;
    if (texchroma_test && (!grGetProcAddress("grTexChromaRangeExt") || !grGetProcAddress("grTexChromaModeExt"))) {
        step = "TEXCHROMA entry points";
        return FALSE;
    }
    if (range_test && (!grGetProcAddress("grChromaRangeExt") || !grGetProcAddress("grChromaRangeModeExt"))) {
        step = "CHROMARANGE entry points";
        return FALSE;
    }
    int value = -1;
    if (grGet(0x0f, 3, &value) || value != -1 ||
        grGet(0x0f, 4, &value) != 4 || value != 1 ||
        grGet(6, 4, &value) != 4 || value <= 0 || (unsigned)value >= sizeof saved) return FALSE;
    state_bytes = (unsigned)value;
    if (!grGetString(0xa4) || !grGetProcAddress("grDrawVertexArray") ||
        !grGetProcAddress("guFogGenerateExp") || !grGetProcAddress("guFogGenerateExp2") ||
        !grGetProcAddress("grSetNumPendingBuffers") || !grGetProcAddress("grSplash") ||
        grGetProcAddress("grMissing"))
        return FALSE;
    // Check the wildcard count before writing the list, including on
    // older six-mode miniports where only three RGB565 sizes exist.
    static const int ids[] = {7,8,12,0,1,2,3,4,5,6,9,10,11,15};
    Query q = {-1, 0, triple_test ? 3 : 2, 1};
    static Query modes[15];
    int bytes = grQueryResolutions(&q, NULL);
    if (bytes != 3 * sizeof(Query) && bytes != 14 * sizeof(Query)) return FALSE;
    unsigned count = (unsigned)bytes / sizeof(Query);
    modes[count].mode = 42;
    if (grQueryResolutions(&q, modes) != bytes || modes[count].mode != 42) return FALSE;
    unsigned mask = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (modes[i].mode != ids[i] || modes[i].rate || modes[i].colors != q.colors || modes[i].aux != 1)
            return FALSE;
        mask |= 1u << ids[i];
    }
    if (triple_test) {
        Query any = {-1, -1, -1, -1};
        static Query all[57];
        all[4 * count].mode = 42;
        if (grQueryResolutions(&any, NULL) != 4 * bytes || grQueryResolutions(&any, all) != 4 * bytes ||
            all[4 * count].mode != 42) return FALSE;
        unsigned seen[4] = {0};
        for (unsigned i = 0; i < 4 * count; ++i) {
            Query m = all[i];
            if ((unsigned)m.mode > 15 || m.rate || (m.colors != 2 && m.colors != 3) || (unsigned)m.aux > 1)
                return FALSE;
            seen[(m.colors - 2)*2 + m.aux] |= 1u << m.mode;
        }
        for (unsigned i = 0; i < 4; ++i) if (seen[i] != mask) return FALSE;
        any.colors = 4;
        if (grQueryResolutions(&any, NULL)) return FALSE;
    }
    q.mode = 3;
    return grQueryResolutions(&q, NULL) == (count == 14 ? sizeof(Query) : 0);
}

static void vertex_layout3(void)
{
    grVertexLayout(1, offsetof(Vertex2, x), 1);
    grVertexLayout(2, offsetof(Vertex2, ooz), 1);
    grVertexLayout(4, offsetof(Vertex2, oow), 1);
    grVertexLayout(0x10, offsetof(Vertex2, a), 1);
    grVertexLayout(0x20, offsetof(Vertex2, r), 1);
    grVertexLayout(0x40, offsetof(Vertex2, uv), 1);
}

static BOOL setup3(unsigned context)
{
    if (!extensions3() || !devices3() || !settings3()) return FALSE;
    int v[4];
    if (!grSelectContext(context) || grSelectContext(0) || grSstWinClose(context+1) ||
        grGet(0x26, sizeof v, v) != sizeof v || v[0] || v[1] || (unsigned)v[2] != width ||
        (unsigned)v[3] != width * 3 / 4 || grGet(7, 4, v) != 4 || !v[0] ||
        (unsigned)v[0] >= sizeof layout_bytes || !grReset(0x29)) return FALSE;
    vertex_layout3();
    layout_bytes[v[0]] = 0x5a;
    grGlideGetVertexLayout(layout_bytes);
    return layout_bytes[v[0]] == 0x5a;
}

static void draw3(Vertex2 *p, unsigned at, DWORD rgba)
{
    const Vertex2 *fan[4] = {p, p+1, p+3, p+2};
    const Vertex2 *strip[4] = {p, p+1, p+2, p+3};
    const Vertex2 *list[6] = {p, p+1, p+2, p+2, p+1, p+3};
    if (at == 22 || at == 23) {
        // One oversized triangle clipped to a full tile. Clip-space
        // float colours are normalized, but PARGB remains byte-packed.
        struct Clip { DWORD packed; float w, xy[2], rgb[3], q; } v[3];
        grReset(0x29);
        grCoordinateSpace(1);
        grViewport((int)p[0].x, (int)p[0].y, SIDE, SIDE);
        grDepthRange(0, 1);
        grVertexLayout(1, offsetof(struct Clip, xy), 1);
        grVertexLayout(3, offsetof(struct Clip, w), 1);
        grVertexLayout(0x20, offsetof(struct Clip, rgb), 1);
        if (at == 22) grVertexLayout(0x30, offsetof(struct Clip, packed), 1);
        else grVertexLayout(4, offsetof(struct Clip, q), 1);
        // Scale one homogeneous corner past even x87's 64-bit significand.
        // X/W, Y/W and Q/W (fog) must survive both clip intersections.
        float w = 1.f / p[0].oow;
        for (unsigned i = 0; i < 3; ++i) {
            float q = at == 23 && i == 0 ? 0x1p72f : 1.f;
            float d = w*q;
            v[i] = (struct Clip){at == 22 ? rgba : 0xff00ff00, d,
                                 {i == 1 ? 3*d : -d, i == 2 ? 3*d : -d},
                                 {0, at == 22, at == 23}, q};
        }
        grDrawTriangle(v, v+1, v+2);
        grCoordinateSpace(0);
        grViewport(0, 0, width, width * 3 / 4);
        grReset(0x29);
        grGlideSetVertexLayout(layout_bytes);
        return;
    }
    switch (at % 7) {
    case 0: grDrawVertexArrayContiguous(4, 4, p, sizeof *p); break;
    case 1: grDrawVertexArray(5, 4, fan); break;
    case 2:
        grDrawVertexArray(4, 3, strip);
        // A continuation must use retained values, even after a flush.
        grFlush();
        p[1].x = p[2].x = 0;
        grDrawVertexArrayContiguous(7, 1, p+3, sizeof *p);
        break;
    case 3: grDrawVertexArray(6, 6, list); break;
    case 4:
        grDrawVertexArray(5, 3, fan);
        grDrawVertexArray(8, 1, fan+3);
        break;
    case 5: grDrawVertexArray(3, 4, fan); break;
    case 6:
        grDrawTriangle(p, p+1, p+2);
        grDrawTriangle(p+2, p+1, p+3);
        break;
    }
}
