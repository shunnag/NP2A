/* Glide 3 conformance cases using application-defined records.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef struct { int mode, rate, colors, aux; } Query;
API(BOOL, grSstWinClose, unsigned);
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

static BYTE layout_bytes[128];

static BOOL has_mirror(void)
{
    const char *list = grGetString(0xa0);
    const char name[] = "TEXMIRROR";
    while (list && *list) {
        while (*list == ' ') ++list;
        unsigned n = 0;
        while (name[n] && list[n] == name[n]) ++n;
        if (!name[n] && (!list[n] || list[n] == ' ')) return TRUE;
        while (*list && *list != ' ') ++list;
    }
    return FALSE;
}

static BOOL query3(void)
{
    if (mirror_test && !has_mirror()) return FALSE;
    int value = -1;
    if (grGet(0x0f, 3, &value) || value != -1 ||
        grGet(0x0f, 4, &value) != 4 || value != 1 ||
        grGet(6, 4, &value) != 4 || value <= 0 || (unsigned)value >= sizeof saved) return FALSE;
    state_bytes = (unsigned)value;
    if (!grGetString(0xa4) || !grGetProcAddress("grDrawVertexArray") ||
        !grGetProcAddress("guFogGenerateExp") || !grGetProcAddress("guFogGenerateExp2") ||
        grGetProcAddress("grMissing"))
        return FALSE;
    if (triple_test) {
        Query any = {-1, -1, -1, -1};
        static Query all[13];
        all[12].mode = 42;
        if (grQueryResolutions(&any, NULL) != 12 * sizeof(Query) ||
            grQueryResolutions(&any, all) != 12 * sizeof(Query) || all[12].mode != 42) return FALSE;
        unsigned seen = 0;
        for (unsigned i = 0; i < 12; ++i) {
            Query m = all[i];
            unsigned mode = m.mode == 7 ? 0 : m.mode == 8 ? 1 : m.mode == 12 ? 2 : 3;
            if (mode == 3 || m.rate || (m.colors != 2 && m.colors != 3) || (unsigned)m.aux > 1) return FALSE;
            seen |= 1u << (mode * 4 + (m.colors - 2) * 2 + m.aux);
        }
        if (seen != 0xfff) return FALSE;
        any.colors = 4;
        if (grQueryResolutions(&any, NULL)) return FALSE;
    }
    Query q = {-1, 0, triple_test ? 3 : 2, 1}, modes[4] = {0};
    modes[3].mode = 42;
    return grQueryResolutions(&q, NULL) == 3 * sizeof(Query) &&
           grQueryResolutions(&q, modes) == 3 * sizeof(Query) &&
           modes[0].mode == 7 && modes[1].mode == 8 && modes[2].mode == 12 && modes[3].mode == 42 &&
           modes[0].colors == q.colors && modes[1].colors == q.colors && modes[2].colors == q.colors;
}

static BOOL setup3(unsigned context)
{
    if (mirror_test && !has_mirror()) return FALSE;
    int v[4];
    if (!grSelectContext(context) || grSelectContext(0) || grSstWinClose(context+1) ||
        grGet(0x26, sizeof v, v) != sizeof v || v[0] || v[1] || (unsigned)v[2] != width ||
        (unsigned)v[3] != width * 3 / 4 || grGet(7, 4, v) != 4 || !v[0] ||
        (unsigned)v[0] >= sizeof layout_bytes || !grReset(0x29)) return FALSE;
    grVertexLayout(1, offsetof(Vertex2, x), 1);
    grVertexLayout(2, offsetof(Vertex2, ooz), 1);
    grVertexLayout(4, offsetof(Vertex2, oow), 1);
    grVertexLayout(0x10, offsetof(Vertex2, a), 1);
    grVertexLayout(0x20, offsetof(Vertex2, r), 1);
    grVertexLayout(0x40, offsetof(Vertex2, uv), 1);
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
        struct Clip { DWORD packed; float w, xy[2], rgb[3]; } v[3];
        grReset(0x29);
        grCoordinateSpace(1);
        grViewport((int)p[0].x, (int)p[0].y, SIDE, SIDE);
        grDepthRange(0, 1);
        grVertexLayout(1, offsetof(struct Clip, xy), 1);
        grVertexLayout(3, offsetof(struct Clip, w), 1);
        grVertexLayout(0x20, offsetof(struct Clip, rgb), 1);
        if (at == 22) grVertexLayout(0x30, offsetof(struct Clip, packed), 1);
        // Preserve the requested eye distance through clipping. Give
        // the unused color field a different value in both layouts.
        float w = 1.f / p[0].oow;
        for (unsigned i = 0; i < 3; ++i)
            v[i] = (struct Clip){at == 22 ? rgba : 0xff00ff00, w,
                                 {i == 1 ? 3*w : -w, i == 2 ? 3*w : -w},
                                 {0, at == 22, at == 23}};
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
