/* Batch consecutive triangles only while the state and all sampled
 * texels are unchanged. Copyright (c) 2026 shunnag. MIT licence. */
static BOOL available(void);

typedef struct { DWORD op, first, second; } Layer;

static DWORD fixed_arg(unsigned s, BOOL alpha)
{
    DWORD m = s & COMPLEMENT ? D3DTA_COMPLEMENT : 0;
    DWORD a = alpha ? 0 : D3DTA_ALPHAREPLICATE;
    switch (s & ~COMPLEMENT) {
    case SRC_ALPHA: return D3DTA_DIFFUSE | a | m;
    case SRC_CONSTANT: return D3DTA_TFACTOR | m;
    case SRC_CONSTANT_A: return D3DTA_TFACTOR | a | m;
    case SRC_TEXTURE: return D3DTA_TEXTURE | m;
    case SRC_TEXTURE_A: return D3DTA_TEXTURE | a | m;
    default: return D3DTA_DIFFUSE | m;
    }
}

static Layer combine_layer(FixedCombine c, BOOL alpha)
{
    static const DWORD op[] = {D3DTOP_SELECTARG1, D3DTOP_SELECTARG1, D3DTOP_MODULATE,
                               D3DTOP_ADD, D3DTOP_SUBTRACT};
    if (c.op == SELECT_ARG && c.a == SRC_ZERO)
        return (Layer){D3DTOP_SUBTRACT, D3DTA_DIFFUSE, D3DTA_DIFFUSE};
    if (c.op == SELECT_ARG && c.a == SRC_ONE)
        return (Layer){D3DTOP_ADD, D3DTA_DIFFUSE, D3DTA_DIFFUSE | D3DTA_COMPLEMENT};
    return (Layer){op[c.op], fixed_arg(c.a, alpha), fixed_arg(c.b, alpha)};
}

static DWORD blend_factor(unsigned value, BOOL source)
{
    switch (value) {
    case 1: return D3DBLEND_SRCALPHA;
    case 2: return source ? D3DBLEND_DESTCOLOR : D3DBLEND_SRCCOLOR;
    case 3: case 4: return D3DBLEND_ONE;
    case 5: return D3DBLEND_INVSRCALPHA;
    case 6: return source ? D3DBLEND_INVDESTCOLOR : D3DBLEND_INVSRCCOLOR;
    default: return D3DBLEND_ZERO;
    }
}

static BOOL needs_alpha(const State *s)
{
    return s->test != 7 || s->src == 1 || s->src == 5 || s->dst == 1 || s->dst == 5;
}

static unsigned required_inputs(void)
{
    if (!g.combine.inputs) {
        const State *s = &g.state;
        g.combine = combiner(&s->rgb, &s->alpha, s->invert_rgb, s->invert_alpha, needs_alpha(s));
        if (s->chroma) key_combine(&g.combine, s->rgb.other, s->constant, s->key, s->invert_rgb, g.ps14);
        if (s->fog == 1) g.combine.inputs |= USE_ALPHA;
    }
    return g.combine.inputs;
}

static void free_programs(void)
{
    if (g.active) IDirect3DDevice8_SetPixelShader(g.dev, 0);
    g.active = 0;
    for (unsigned j = 0; j < MAX_PROGRAMS; ++j) {
        CachedProgram *entry = &g.programs[j];
        if (entry->handle) IDirect3DDevice8_DeletePixelShader(g.dev, entry->handle);
        entry->handle = 0;
    }
}

static BOOL select_program(DWORD handle)
{
    if (g.active == handle) return TRUE;
    if (!success(IDirect3DDevice8_SetPixelShader(g.dev, handle))) return FALSE;
    g.active = handle;
    return TRUE;
}

static BOOL apply_program(const Combiner *c)
{
    GlideProgram p;
    compile_combine(&p, c);
    DWORD handle = 0;
    for (unsigned i = 0; i < MAX_PROGRAMS; ++i) {
        const CachedProgram *entry = &g.programs[i];
        if (!entry->handle || entry->program.count != p.count) continue;
        unsigned j = 0;
        while (j < p.count && entry->program.code[j] == p.code[j]) ++j;
        if (j == p.count) { handle = entry->handle; break; }
    }
    if (!handle) {
        CachedProgram *entry = &g.programs[g.replace++ % MAX_PROGRAMS];
        if (entry->handle) {
            if (entry->handle == g.active && !select_program(0)) return FALSE;
            if (!success(IDirect3DDevice8_DeletePixelShader(g.dev, entry->handle))) return FALSE;
            entry->handle = 0;
        }
        if (!success(IDirect3DDevice8_CreatePixelShader(g.dev, (const DWORD *)p.code, &handle))) return FALSE;
        entry->program.count = p.count;
        memcpy(entry->program.code, p.code, p.count * sizeof *p.code);
        entry->handle = handle;
    }
    float constants[8][4];
    combine_constants(constants, g.state.constant, g.state.key);
    return select_program(handle) &&
           success(IDirect3DDevice8_SetPixelShaderConstant(g.dev, 0, constants, c->key_source ? 8 : 5));
}

static BOOL apply_texture(void)
{
    State *s = &g.state;
    IDirect3DTexture8 *image = NULL;
    if ((required_inputs() & USE_IMAGE) && (!s->bound || !(image = get_image(s)))) return FALSE;
    if (!success(IDirect3DDevice8_SetTexture(g.dev, 0, (IDirect3DBaseTexture8 *)image))) return FALSE;
    g.texture_dirty = FALSE;
    return TRUE;
}

static BOOL apply_state(void)
{
    State *s = &g.state;
    if (!apply_texture()) return FALSE;
    FixedCombine r = fixed_combine(g.combine.rgb), a = fixed_combine(g.combine.alpha);
    if (g.combine.key_source || !r.op || !a.op) {
        if (!apply_program(&g.combine)) return FALSE;
    } else if (!select_program(0)) return FALSE;
    Layer rgb = combine_layer(r, FALSE);
    Layer alpha = needs_alpha(s) ? combine_layer(a, TRUE) :
                  (Layer){D3DTOP_SELECTARG1, D3DTA_DIFFUSE, D3DTA_DIFFUSE};
    IDirect3DDevice8 *d = g.dev;
#define CHECK(expr) do { if (!success(expr)) return FALSE; } while (0)
#define R(key, v) CHECK(IDirect3DDevice8_SetRenderState(d, D3DRS_##key, (v)))
#define T(key, v) CHECK(IDirect3DDevice8_SetTextureStageState(d, 0, D3DTSS_##key, (v)))
    DWORD coords = g.combine.key_source == SRC_RGB ?
                   D3DFVF_TEX3 | D3DFVF_TEXCOORDSIZE3(1) | D3DFVF_TEXCOORDSIZE3(2) : D3DFVF_TEX1;
    CHECK(IDirect3DDevice8_SetVertexShader(d, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | coords));
    R(LIGHTING, FALSE);
    R(CULLMODE, D3DCULL_NONE);
    R(DITHERENABLE, !!s->dither);
    R(ZENABLE, g.pp.EnableAutoDepthStencil && s->depth);
    R(ZWRITEENABLE, s->write_z);
    R(ZFUNC, s->compare + 1);
    R(ALPHATESTENABLE, s->test != 7);
    R(ALPHAFUNC, s->test + 1);
    R(ALPHAREF, s->reference);
    R(ALPHABLENDENABLE, !s->mask || s->src != 4 || s->dst != 0);
    R(SRCBLEND, s->mask ? blend_factor(s->src, TRUE) : D3DBLEND_ZERO);
    R(DESTBLEND, s->mask ? blend_factor(s->dst, FALSE) : D3DBLEND_ONE);
    R(TEXTUREFACTOR, s->constant);
    R(FOGENABLE, !!s->fog);
    if (s->fog) R(FOGCOLOR, s->fog_color);
    T(ADDRESSU, s->clamp_u ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
    T(ADDRESSV, s->clamp_v ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
    T(MAGFILTER, s->mag ? D3DTEXF_LINEAR : D3DTEXF_POINT);
    T(MINFILTER, s->min ? D3DTEXF_LINEAR : D3DTEXF_POINT);
    T(MIPFILTER, !s->mip ? D3DTEXF_NONE : s->mip == 1 ? D3DTEXF_POINT : D3DTEXF_LINEAR);
    T(COLOROP, rgb.op);
    T(COLORARG1, rgb.first);
    T(COLORARG2, rgb.second);
    T(ALPHAOP, alpha.op);
    T(ALPHAARG1, alpha.first);
    T(ALPHAARG2, alpha.second);
#undef T
#undef R
#undef CHECK
    g.dirty = FALSE;
    return TRUE;
}

static BOOL draw_keyed_vertices(unsigned count)
{
    typedef struct { TL v; float lo[3], hi[3]; } KeyVertex;
    static KeyVertex list[MAX_BATCH];
    for (unsigned i = 0; i < count; i += 3) {
        // One common positive scale per triangle keeps each signed
        // distance inside [-1,1] even for very different reciprocal W.
        float q = g.list[i].rhw;
        for (unsigned j = i+1; j < i+3; ++j)
            if (g.list[j].rhw < q) q = g.list[j].rhw;
        for (unsigned j = i; j < i+3; ++j) {
            list[j].v = g.list[j];
            key_bounds(list[j].lo, list[j].hi, list[j].v.color, g.state.key,
                       (q / list[j].v.rhw) * (1.f / 256.f));
        }
    }
    return success(IDirect3DDevice8_DrawPrimitiveUP(g.dev, D3DPT_TRIANGLELIST, count / 3, list, sizeof *list));
}

static BOOL flush(void)
{
    unsigned count = g.used;
    g.used = 0;
    if (!count) return TRUE;
    if (!available()) return FALSE;
    required_inputs();
    if (g.combine.key_source == SRC_CONSTANT) return TRUE;
    if (g.dirty && !apply_state()) return FALSE;
    if (g.texture_dirty && !apply_texture()) return FALSE;
    if (!g.scene) {
        if (!success(IDirect3DDevice8_BeginScene(g.dev))) return FALSE;
        g.scene = TRUE;
    }
    if (g.combine.key_source == SRC_RGB) return draw_keyed_vertices(count);
    return success(IDirect3DDevice8_DrawPrimitiveUP(g.dev, D3DPT_TRIANGLELIST, count / 3, g.list, sizeof(TL)));
}

static BOOL end_scene(void)
{
    BOOL ok = flush();
    if (g.scene) {
        g.scene = FALSE;
        if (!success(IDirect3DDevice8_EndScene(g.dev))) ok = FALSE;
    }
    return ok;
}

static TL project(const Vertex2 *v)
{
    const State *s = &g.state;
    unsigned used = required_inputs();
    BOOL textured = (used & USE_IMAGE) && s->bound;
    BOOL w_buffer = (s->depth == 2 || s->depth == 4) && g.pp.EnableAutoDepthStencil;
    // Unused vertex fields in old applications need not be initialized.
    // TMU0 shares the FBI's reciprocal W unless STWHINT says otherwise.
    float q = !textured ? 1.f : (s->hints & 2) ? v->uv[0].q : v->oow;
    if (!(q > 0.f && q < 65536.f)) q = 1.f;
    float depth = w_buffer ? depth_w(v->oow) :
                  s->depth && g.pp.EnableAutoDepthStencil ? v->ooz : 0.f;
    if (s->depth) depth += s->bias;
    float u = 0, t = 0;
    if (textured) {
        unsigned a = s->layout.aspect;
        float scale = (1.f / 256.f) / q;
        u = v->uv[0].s * scale * (1u << (a > 3 ? a - 3 : 0));
        t = v->uv[0].t * scale * (1u << (a < 3 ? 3 - a : 0));
    }
    if (!(u > -65536 && u < 65536)) u = 0;
    if (!(t > -65536 && t < 65536)) t = 0;
    unsigned alpha = used & USE_ALPHA ? component(v->a) : 255;
    DWORD rgb = used & USE_RGB ? (component(v->r) << 16) | (component(v->g) << 8) | component(v->b) : 0xffffff;
    unsigned fog = s->fog == 1 ? alpha : s->fog == 2 ? table_fog(s->fog_table, v->oow) :
                   s->fog == 3 ? component(v->ooz * (1.f / 257.f)) :
                   s->fog == 4 ? table_fog(s->fog_table, v->z) : 0;
    unsigned z = 0;
    if ((used & USE_DEPTH) && v->ooz > 0.f)
        z = v->ooz >= 65535.f ? 255 : (unsigned)v->ooz >> 8;
    // Glide samples at half-integers. D3D8's first pixel is (0,0).
    float x = v->x - .5f;
    float y = (s->origin ? s->height - v->y : v->y) - .5f;
    return (TL){x, y, !(depth > 0) ? 0 : depth >= 65535 ? 1 : depth * (1.f / 65535.f),
                q, (alpha << 24) | rgb, ((255 - fog) << 24) | (z << 16), u, t};
}

static void emit(const TL *a, const TL *b, const TL *c)
{
    if (g.used == MAX_BATCH && !flush()) return;
    g.list[g.used++] = *a;
    g.list[g.used++] = *b;
    g.list[g.used++] = *c;
}

static TL crossing(TL a, TL b, float t)
{
    float q = a.rhw + (b.rhw - a.rhw) * t;
    float w = q > 0 ? t * b.rhw / q : t;
    DWORD rgba = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        float x = (a.color >> shift) & 255, y = (b.color >> shift) & 255;
        rgba |= component(x + (y - x) * t) << shift;
    }
    float start = a.specular >> 24, end = b.specular >> 24;
    float za = (a.specular >> 16) & 255, zb = (b.specular >> 16) & 255;
    return (TL){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                q, rgba, (component(start + (end - start) * t) << 24) |
                         (component(za + (zb - za) * t) << 16),
                a.u + (b.u - a.u) * w, a.v + (b.v - a.v) * w};
}

static void clipped(TL a, TL b, TL c)
{
    const State *s = &g.state;
    float edge[4] = {s->left - .5f, s->right - .5f, s->top - .5f, s->bottom - .5f};
    TL polygon[2][8] = {{a, b, c}};
    unsigned n = 3;
    for (unsigned k = 0; k < 4 && n >= 3; ++k) {
        TL *p = polygon[k & 1], *out = polygon[1 - (k & 1)];
        TL prev = p[n-1];
        float last = (k < 2 ? prev.x : prev.y) - edge[k];
        unsigned m = 0;
        for (unsigned i = 0; i < n; ++i) {
            float d = (k < 2 ? p[i].x : p[i].y) - edge[k];
            if ((last < 0 && d > 0) || (last > 0 && d < 0)) {
                if (m == 8) return;
                out[m++] = crossing(prev, p[i], last / (last - d));
            }
            if (k & 1 ? d <= 0 : d >= 0) {
                if (m == 8) return;
                out[m++] = p[i];
            }
            prev = p[i];
            last = d;
        }
        n = m;
    }
    for (unsigned i = 2; i < n; ++i) emit(polygon[0], polygon[0] + i-1, polygon[0] + i);
}

static BOOL draw_triangle(const Vertex2 *v0, const Vertex2 *v1, const Vertex2 *v2)
{
    State *s = &g.state;
    if (!g.dev || !v0 || !v1 || !v2 || s->left >= s->right || s->top >= s->bottom || g.locked) return FALSE;
    TL a = project(v0), b = project(v1), c = project(v2);
    float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (!area || (s->cull == 1 && area < 0) || (s->cull == 2 && area > 0)) return FALSE;
    if (s->left || s->top || s->right != s->width || s->bottom != s->height)
        clipped(a, b, c);
    else emit(&a, &b, &c);
    return TRUE;
}

static void draw_line(const Vertex2 *v0, const Vertex2 *v1)
{
    if (!g.dev || !v0 || !v1 || g.locked) return;
    TL a = project(v0), b = project(v1);
    float dx = b.x - a.x, dy = b.y - a.y;
    if (!dx && !dy) return;
    BOOL horizontal = __builtin_fabsf(dx) >= __builtin_fabsf(dy);
    float x = horizontal ? 0 : .5f, y = horizontal ? .5f : 0;
    a.x -= x;
    b.x -= x;
    a.y -= y;
    b.y -= y;
    TL c = a, d = b;
    c.x += 2*x;
    c.y += 2*y;
    d.x += 2*x;
    d.y += 2*y;
    clipped(a, b, c);
    clipped(c, b, d);
}

static void draw_point(const Vertex2 *v)
{
    if (!v || !g.dev || g.locked) return;
    TL a = project(v);
    if (!(a.x >= g.state.left - .5f && a.y >= g.state.top - .5f &&
          a.x < g.state.right - .5f && a.y < g.state.bottom - .5f)) return;
    a.x = (float)(int)(a.x + .5f) - .5f;
    a.y = (float)(int)(a.y + .5f) - .5f;
    TL b = a, c = a, d = a;
    b.x += 1;
    c.y += 1;
    d.x += 1;
    d.y += 1;
    emit(&a, &b, &c);
    emit(&c, &b, &d);
}

#ifndef RS_GLIDE3
void WINAPI grDrawTriangle(const Vertex2 *a, const Vertex2 *b, const Vertex2 *c)
{
    draw_triangle(a, b, c);
}

void WINAPI guDrawTriangleWithClip(const Vertex2 *a, const Vertex2 *b, const Vertex2 *c)
{
    draw_triangle(a, b, c);
}

void WINAPI grDrawPoint(const Vertex2 *v) { draw_point(v); }
void WINAPI grDrawLine(const Vertex2 *a, const Vertex2 *b) { draw_line(a, b); }

void WINAPI grDrawPolygonVertexList(int count, const Vertex2 *list)
{
    if (!list || count < 3 || (unsigned)count > 0x7fffffffu / sizeof *list) return;
    for (int i = 2; i < count; ++i) draw_triangle(list, list+i-1, list+i);
}

void WINAPI grDrawPolygon(int count, const int *indices, const Vertex2 *list)
{
    if (!list || !indices || count < 3 || (unsigned)count > 0x7fffffffu / sizeof *indices) return;
    for (int i = 0; i < count; ++i) {
        if ((unsigned)indices[i] >= 0x7fffffffu / sizeof *list) return;
        if (i >= 2) draw_triangle(list+indices[0], list+indices[i-1], list+indices[i]);
    }
}
#endif
