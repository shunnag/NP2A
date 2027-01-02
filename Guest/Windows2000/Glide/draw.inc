/* Batch consecutive triangles only while the state and all sampled
 * texels are unchanged. Copyright (c) 2026 shunnag. MIT licence. */
static BOOL available(void);

static DWORD texture_address(unsigned mode)
{
#ifdef RS_GLIDE3
    if (mode == 2 && g.mirror) return D3DTADDRESS_MIRROR; // GR_TEXTURECLAMP_MIRROR_EXT
#endif
    return mode ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP;
}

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
#ifdef RS_GLIDE3
    case 3: return g.wide_pixel ? D3DBLEND_DESTALPHA : D3DBLEND_ONE;
    case 7: return g.wide_pixel ? D3DBLEND_INVDESTALPHA : D3DBLEND_ZERO;
    case 8: return !g.wide_pixel ? D3DBLEND_ZERO : source ? D3DBLEND_SRCCOLOR : D3DBLEND_DESTCOLOR;
    case 9: return !g.wide_pixel ? D3DBLEND_ZERO : source ? D3DBLEND_INVSRCCOLOR : D3DBLEND_INVDESTCOLOR;
    case 15: return !g.wide_pixel ? D3DBLEND_ZERO : source ? D3DBLEND_SRCALPHASAT : D3DBLEND_SRCCOLOR;
#else
    case 3:
#endif
    case 4: return D3DBLEND_ONE;
    case 5: return D3DBLEND_INVSRCALPHA;
    case 6: return source ? D3DBLEND_INVDESTCOLOR : D3DBLEND_INVSRCCOLOR;
    default: return D3DBLEND_ZERO;
    }
}

#ifdef RS_GLIDE3
// Reserve the extended packet for equations and factors not available
// in the original narrow path. RGB565 may also use it without aux.
static BOOL narrow_equation(const State *s)
{
    return g.narrow_eq && (s->pixel.rgb_op || s->pixel.alpha_op || s->src >= 8 || s->dst >= 8);
}
#endif

static BOOL narrow_factors(const State *s)
{
#ifdef RS_GLIDE3
    if (g.narrow_eq) return nd2_lfb_rgb_factor(s->src) && nd2_lfb_rgb_factor(s->dst);
#endif
    return nd2_lfb_blend(s->src) && nd2_lfb_blend(s->dst);
}

// The double-buffered auxiliary surface is either Z/W or alpha.
// A destination factor still reads it with alpha writes masked off.
static BOOL use_aux_alpha(const State *s)
{
    return g.glide_alpha && !s->depth && narrow_factors(s) &&
           ((s->aux_alpha & 4) || s->src == 3 || s->src == 7 || s->src == 15 ||
            s->dst == 3 || s->dst == 7);
}

#ifdef RS_GLIDE3
static inline BOOL use_eye_fog(const State *s)
{
    return s->eye_start != s->eye_end && s->fog == 2 && s->depth <= 1 && !use_aux_alpha(s) &&
           !s->transform.clip && s->dst != 15 &&
           (s->transform.layout.enabled & ((1u << P_Q) | (1u << P_TEXQ))) == (1u << P_Q);
}
#else
#define use_eye_fog(s) FALSE
#endif

static BOOL needs_alpha(const State *s)
{
#ifdef RS_GLIDE3
    if (g.argb1555 && s->mask) return TRUE;
    if (g.rgba && ((s->mask & 8) || s->src == 15)) return TRUE;
    if (g.narrow_eq && s->src == 15) return TRUE;
#endif
    if (use_aux_alpha(s) && ((s->aux_alpha & 4) || s->src == 15)) return TRUE;
    return s->test != 7 || s->src == 1 || s->src == 5 || s->dst == 1 || s->dst == 5;
}

static unsigned required_inputs(void)
{
    if (!g.combine.inputs) {
        const State *s = &g.state;
        unsigned split = 0;
        if (g.glide_tmu) for (unsigned i = 0; i < 2; ++i) {
            unsigned mask = s->image[i].layout.mask;
            if (mask == 1 || mask == 2) split |= 1u << i;
        }
#ifdef RS_GLIDE3
        g.h5_active = g.glide_combine && h5_active(&s->h5);
        if (g.h5_active) {
            g.combine = (Combiner){.rgb={.add=SRC_RGB}, .alpha={.add=SRC_ALPHA}};
            g.combine.inputs = h5_prepare(&g.h5, &g.pipe, &s->h5, s->op, &s->rgb, &s->alpha,
                                          s->constant, s->texture_lighting, needs_alpha(s), s->key, s->chroma);
            if (split) split_filters(&g.pipe, split);
            if ((s->fog & 255) == 1) g.combine.inputs |= USE_ALPHA;
            return g.combine.inputs;
        }
#endif
        const TexOp *op = s->op;
        g.combine = combiner(&s->rgb, &s->alpha, op->inverse_rgb, op->inverse_alpha, needs_alpha(s),
                             g.ps14 && s->texture_lighting);
        if (s->chroma & CHROMA_ON)
            key_combine(&g.combine, s->rgb.other, s->constant, key_interval(s->key, s->chroma),
                        op->inverse_rgb, g.ps14);
        texture_pipe(&g.pipe, op, &g.combine, g.ps14, g.glide_tmu, split);
        if ((s->fog & 255) == 1) g.combine.inputs |= USE_ALPHA;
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
#ifdef RS_GLIDE3
    if (g.h5_active) {
        unsigned mask = !!(c->inputs & USE_IMAGE) | ((unsigned)!!(c->inputs & USE_SECOND) << 1);
        p.count = rs8_h5_shader(p.code, mask);
        p.code[p.count++] = 0xffff;
    } else
#endif
        compile_textures(&p, c, &g.pipe);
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
#ifdef RS_GLIDE3
    if (g.h5_active) {
        unsigned data[8][4];
        rs8_h5_encode(&g.h5, data);
        return select_program(handle) &&
               success(IDirect3DDevice8_SetPixelShaderConstant(g.dev, 0, data, 8));
    }
#endif
    float constants[8][4];
    combine_constants(constants, g.state.constant, key_interval(g.state.key, g.state.chroma));
    return select_program(handle) &&
           success(IDirect3DDevice8_SetPixelShaderConstant(g.dev, 0, constants, c->key_source ? 8 : 5));
}

// The public two-pass trilinear mode supplies a full chain and changes
// only the combine factor. Its first pass selects even levels and its
// complementary pass odd ones. Explicit split chains take precedence.
static unsigned tmu_word(const State *s, unsigned j)
{
    const Layout *l = &s->image[j].layout;
    const TexOp *op = s->op + j;
    unsigned mip = s->sampler[j].mip, mask = l->mask;
#ifdef RS_GLIDE3
    mask = mip_parity3(l);
#endif
    int blend = (mip & 3) == MIP_BLEND;
    if (blend && mask == 3) {
        unsigned factor = (op->rf & 7) == 5 ? op->rf : op->af;
        unsigned low = (s->op->rf & 7) == 5 ? s->op->rf : s->op->af;
#ifdef RS_GLIDE3
        if (g.h5_active) {
            factor = h5_fraction(&g.h5, j);
            low = h5_fraction(&g.h5, 0);
        }
#endif
        int other = j && (factor & 7) != 5;
        if (other) factor = low;
        if ((factor & 7) == 5) mask = (!!(factor & 8) ^ other) ? 2 : 1;
    }
#ifdef RS_GLIDE3
    return rs8_tmu_word(mip >> 8, l->large & (BIG_MIP - 1), mask, blend);
#else
    return rs8_tmu_word(mip >> 8, l->large, mask, blend);
#endif
}

static BOOL apply_texture(void)
{
    unsigned used = required_inputs();
    for (unsigned i = 0; i < 2; ++i) {
        BOOL needed = !!(used & (i ? USE_SECOND : USE_IMAGE));
        if (i && !needed && !g.second_bound) break;
        IDirect3DTexture8 *image = NULL;
        if (needed && (!g.state.image[i].bound || !(image = get_image(i)))) return FALSE;
        if (!success(IDirect3DDevice8_SetTexture(g.dev, i, (IDirect3DBaseTexture8 *)image))) return FALSE;
        // grTexSource can invalidate only the bindings. Send the
        // descriptor here even if the combiner and filter didn't change.
        if (g.pipe.factors) {
            DWORD word = needed ? tmu_word(&g.state, i) : 0;
            if (!success(IDirect3DDevice8_SetTextureStageState(g.dev, i, D3DTSS_BORDERCOLOR, word))) return FALSE;
        }
        if (i) g.second_bound = needed;
    }
    g.texture_dirty = FALSE;
    return TRUE;
}

static BOOL apply_state(void)
{
    State *s = &g.state;
    if (!apply_texture()) return FALSE;
    FixedCombine r = fixed_combine(g.combine.rgb), a = fixed_combine(g.combine.alpha);
    BOOL program = g.pipe.needs_low || g.combine.key_source || !r.op || !a.op;
    unsigned factor = s->constant;
#ifdef RS_GLIDE3
    if (g.h5_active) {
        program = TRUE;
        factor = RS8_H5_FACTOR;
    }
#endif
    if (program) {
        if (!apply_program(&g.combine)) return FALSE;
    } else if (!select_program(0)) return FALSE;
    Layer rgb = combine_layer(r, FALSE);
    Layer alpha = needs_alpha(s) ? combine_layer(a, TRUE) :
                  (Layer){D3DTOP_SELECTARG1, D3DTA_DIFFUSE, D3DTA_DIFFUSE};
    IDirect3DDevice8 *d = g.dev;
#define CHECK(expr) do { if (!success(expr)) return FALSE; } while (0)
#define R(key, v) CHECK(IDirect3DDevice8_SetRenderState(d, D3DRS_##key, (v)))
#define T(key, v) CHECK(IDirect3DDevice8_SetTextureStageState(d, 0, D3DTSS_##key, (v)))
    BOOL keyed = g.combine.key_source == SRC_RGB;
    DWORD coords = keyed ? D3DFVF_TEX3 | D3DFVF_TEXCOORDSIZE3(1) | D3DFVF_TEXCOORDSIZE3(2) : D3DFVF_TEX1;
    if (g.second_bound) {
        coords = D3DFVF_TEXCOORDSIZE4(0) | D3DFVF_TEXCOORDSIZE4(1);
        coords |= keyed ? D3DFVF_TEX4 | D3DFVF_TEXCOORDSIZE3(2) | D3DFVF_TEXCOORDSIZE3(3) : D3DFVF_TEX2;
    }
    unsigned fog = g.glide_fog && !use_eye_fog(s) ? s->fog : 0;
    if (fog) coords |= D3DFVF_PSIZE;
    CHECK(IDirect3DDevice8_SetVertexShader(d, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | coords));
#ifdef RS_GLIDE3
    if (g.samples >= 4) R(MULTISAMPLEMASK, s->tbuffer);
#endif
    R(LIGHTING, FALSE);
    R(CULLMODE, D3DCULL_NONE);
    // Even with ZERO/ONE blending, re-quantizing a protected pixel
    // can change it. Older devices without a write mask must truncate.
#ifdef RS_GLIDE3
    if (g.rgba) {
        R(COLORWRITEENABLE, s->mask);
        R(DITHERENABLE, FALSE);
    } else
#endif
    {
        if (g.color_mask) R(COLORWRITEENABLE, s->mask ? 15 : 0);
        R(DITHERENABLE, s->mask && s->dither);
    }
    BOOL aux = use_aux_alpha(s);
    R(ZENABLE, aux || (g.pp.EnableAutoDepthStencil && s->depth));
    if (g.glide_mips) {
        unsigned modes = glide_selector(s->sampler[0].mip);
        if (g.second_bound) modes |= glide_selector(s->sampler[1].mip) << 2;
        unsigned depth = aux ? 1 : g.glide_depth ? s->depth : 0;
        if ((fog & 255) == 4) fog = (fog & ~255u) | 2;
        if ((fog & 255) == 2) {
            // Carry two bytes per normal finite float. A runtime can
            // canonicalise NaNs or flush denormals in raw byte tables.
            DWORD bits[32];
            for (unsigned i = 0; i < 32; ++i)
                bits[i] = 0x3f800000u | (s->fog_table[2*i+1] << 8) | s->fog_table[2*i];
            CHECK(IDirect3DDevice8_SetVertexShaderConstant(d, RS8_GLIDE_FOG_REG, bits, 8));
        }
        DWORD tag = fog ? rs8_glide_fog_tag(depth, s->bias, modes, g.pipe.factors, fog) :
                 g.pipe.factors ? rs8_glide_tmu_tag(depth, s->bias, modes) :
                                  rs8_glide_mip_tag(depth, s->bias, modes);
        if (g.glide_dither && s->mask) tag = rs8_glide_dither_tag(tag, s->dither);
        if (aux) {
            unsigned rgb = s->mask ? (s->src << 2) | (s->dst << 6) : 4u << 6;
#ifdef RS_GLIDE3
            // The full selectors travel with the equations. Keep the
            // legacy auxiliary tag valid even for SAME_COLOR.
            if (narrow_equation(s)) rgb = 4u << 2;
#endif
            tag = rs8_glide_alpha_tag(tag, rgb | (s->aux_alpha & 3));
        }
        R(ZBIAS, tag);
    } else if (g.glide_depth) R(ZBIAS, rs8_glide_tag(s->depth, s->bias));
    R(ZWRITEENABLE, aux ? !!(s->aux_alpha & 4) : s->write_z);
    R(ZFUNC, aux ? D3DCMP_ALWAYS : s->compare + 1);
    R(ALPHATESTENABLE, s->test != 7);
    R(ALPHAFUNC, s->test + 1);
    R(ALPHAREF, s->reference);
    BOOL blend = !s->mask || s->src != 4 || s->dst != 0;
#ifdef RS_GLIDE3
    if (g.argb1555 || narrow_equation(s)) {
        if (!narrow_factors(s)) return FALSE;
        DWORD tag = g.argb1555 ? RS8_GLIDE_1555 : RS8_GLIDE_EQ565;
        blend |= (s->aux_alpha & 3) != 0 || s->pixel.rgb_op || s->pixel.alpha_op;
        R(STENCILREF, tag | (s->src << 2) | (s->dst << 6) | (s->aux_alpha & 3) |
                      (s->pixel.rgb_op << 12) | (s->pixel.alpha_op << 14));
    } else if (g.narrow_eq) R(STENCILREF, 0);
    if (g.wide_pixel) {
        const Pixel3 *p = &s->pixel;
        blend |= p->rgb_op || ((s->mask & 8) && (p->src != 4 || p->dst != 0 || p->alpha_op));
        R(BLENDOP, p->rgb_op + 1);
        DWORD control = rs8_glide_control(p->ref, s->bias, p->alpha_op + 1,
                                          blend_factor(p->src, TRUE), blend_factor(p->dst, FALSE));
        // Without fog, PREFOG_COLOR and SRCCOLOR are identical.
        if (g.prefog && fog && s->mask && s->dst == 15) control |= RS8_GLIDE_PREFOG_BIT;
        R(STENCILREF, control);
        R(STENCILENABLE, p->stencil);
        if (p->stencil) {
            R(STENCILFUNC, p->func + 1);
            R(STENCILMASK, p->read);
            R(STENCILWRITEMASK, p->write);
            R(STENCILFAIL, p->fail + 1);
            R(STENCILZFAIL, p->zfail + 1);
            R(STENCILPASS, p->pass + 1);
        }
    }
#endif
    R(ALPHABLENDENABLE, blend);
    R(SRCBLEND, s->mask ? blend_factor(s->src, TRUE) : D3DBLEND_ZERO);
    R(DESTBLEND, s->mask ? blend_factor(s->dst, FALSE) : D3DBLEND_ONE);
    R(TEXTUREFACTOR, factor);
#ifdef RS_GLIDE3
    BOOL eye = use_eye_fog(s);
    if (eye) {
        // XYZRHW vertices already carry 1/W. A valid perspective
        // transform selects W-based table fog in the D3D8 runtime.
        D3DMATRIX m = {0};
        m._11 = m._22 = m._34 = 1;
        m._33 = 2;
        m._43 = -2;
        CHECK(IDirect3DDevice8_SetTransform(d, D3DTS_PROJECTION, &m));
        R(FOGSTART, s->eye_start);
        R(FOGEND, s->eye_end);
    }
    if (eye || g.eye_active) {
        R(FOGTABLEMODE, eye ? D3DFOG_LINEAR : D3DFOG_NONE);
        g.eye_active = eye;
    }
#endif
    R(FOGENABLE, !!s->fog);
    if (s->fog) R(FOGCOLOR, s->fog & RS8_GLIDE_ADD2 ? 0 : s->fog_color);
    for (unsigned j = 0; j <= (unsigned)g.second_bound; ++j) {
        const Sampler *t = &s->sampler[j];
#define S(key, v) CHECK(IDirect3DDevice8_SetTextureStageState(d, j, D3DTSS_##key, (v)))
        S(ADDRESSU, texture_address(t->clamp_u));
        S(ADDRESSV, texture_address(t->clamp_v));
        S(MAGFILTER, t->mag ? D3DTEXF_LINEAR : D3DTEXF_POINT);
        S(MINFILTER, t->min ? D3DTEXF_LINEAR : D3DTEXF_POINT);
        unsigned mode = t->mip & 3;
        S(MIPFILTER, !mode ? D3DTEXF_NONE : mode == MIP_BLEND ? D3DTEXF_LINEAR : D3DTEXF_POINT);
        if (g.lod_supported) {
            union { float f; DWORD u; } bias = {glide_lod(t->mip)};
            // On a standard D3D8 device point mip filtering rounds to
            // nearest. Compensate there when TMU truncation is absent.
            if (!g.glide_mips && glide_selector(t->mip)) bias.f -= .5f;
            S(MIPMAPLODBIAS, bias.u);
        }
#undef S
    }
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

static BOOL draw_list(unsigned count, const void *vertices, unsigned stride)
{
    if (g.glide_fog && g.state.fog && !use_eye_fog(&g.state)) {
        // Keep the normal TL paths and their original stride for games
        // without fog. Even a keyed, two-TMU vertex fits in 21 words.
        static DWORD list[MAX_BATCH * 21];
        if (stride > 80) return FALSE;
        BYTE *out = (BYTE *)list;
        const BYTE *src = vertices;
        for (unsigned i = 0; i < count; ++i, src += stride, out += stride + 4) {
            memcpy(out, src, 16);
            memcpy(out + 16, g.fog + i, 4);
            memcpy(out + 20, src + 16, stride - 16);
        }
        vertices = list;
        stride += 4;
    }
    return success(IDirect3DDevice8_DrawPrimitiveUP(g.dev, D3DPT_TRIANGLELIST, count / 3, vertices, stride));
}

static BOOL draw_keyed_vertices(unsigned count)
{
    typedef struct { TL v; float lo[3], hi[3]; } KeyVertex;
    static KeyVertex list[MAX_BATCH];
    KeyRange range = key_interval(g.state.key, g.state.chroma);
    for (unsigned i = 0; i < count; i += 3) {
        // One common positive scale per triangle keeps each signed
        // distance inside [-1,1] even for very different reciprocal W.
        float q = g.list[i].rhw;
        for (unsigned j = i+1; j < i+3; ++j)
            if (g.list[j].rhw < q) q = g.list[j].rhw;
        for (unsigned j = i; j < i+3; ++j) {
            list[j].v = g.list[j];
            key_bounds(list[j].lo, list[j].hi, list[j].v.color, range,
                       (q / list[j].v.rhw) * (1.f / 256.f));
        }
    }
    return draw_list(count, list, sizeof *list);
}

static BOOL draw_pair(unsigned count)
{
    typedef struct { float x,y,z,w; DWORD color, specular; float st[2][4]; } Pair;
    typedef struct { Pair v; float lo[3], hi[3]; } KeyPair;
    static union { Pair plain[MAX_BATCH]; KeyPair keyed[MAX_BATCH]; } data;
    KeyRange range = key_interval(g.state.key, g.state.chroma);
    BOOL keyed = g.combine.key_source == SRC_RGB;
    for (unsigned i = 0; i < count; ++i) {
        Pair *out = keyed ? &data.keyed[i].v : &data.plain[i];
        const TL *v = g.list + i;
        Projected uv = g.second[i];
        *out = (Pair){v->x,v->y,v->z,1.f, v->color,v->specular,
                      {{v->u * v->rhw, v->v * v->rhw, 0.f, v->rhw}, {uv.s, uv.t, 0.f, uv.q}}};
        if (keyed) key_bounds(data.keyed[i].lo, data.keyed[i].hi, v->color, range, 1.f / 256.f);
    }
    return draw_list(count, &data, keyed ? sizeof(KeyPair) : sizeof(Pair));
}

static BOOL flush(void)
{
    unsigned count = g.used;
    g.used = 0;
    if (!count) return TRUE;
    if (!available() || !select_page(g.state.front)) return FALSE;
    required_inputs();
    if (g.combine.key_source == SRC_CONSTANT && (!g.pixel_stats || !g.ps14)) return TRUE;
    if (g.dirty && !apply_state()) return FALSE;
    if (g.texture_dirty && !apply_texture()) return FALSE;
    if (!g.scene) {
        if (!success(IDirect3DDevice8_BeginScene(g.dev))) return FALSE;
        g.scene = TRUE;
    }
    if (g.second_bound) return draw_pair(count);
    if (g.combine.key_source == SRC_RGB) return draw_keyed_vertices(count);
    return draw_list(count, g.list, sizeof(TL));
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

static GlideVertex project(const Vertex2 *v)
{
    const State *s = &g.state;
    unsigned used = required_inputs();
    BOOL textured = (used & USE_IMAGE) && s->image[0].bound;
    BOOL w_buffer = (s->depth == 2 || s->depth == 4) && g.pp.EnableAutoDepthStencil;
    // Unused vertex fields in old applications need not be initialized.
    // TMU0 shares the FBI's reciprocal W unless STWHINT says otherwise.
    float q = use_eye_fog(s) ? v->oow :
              !textured ? 1.f : (s->hints & 2) ? v->uv[0].q : v->oow;
    if (!(q > 0.f && q < 65536.f)) q = 1.f;
    float depth = 0.f;
    if (s->depth && g.pp.EnableAutoDepthStencil) {
        if (g.glide_depth) {
            // Keep the FBI plane linear across clipping and rasterization.
            // A power-of-two scale preserves integral Z exactly.
            float raw = w_buffer ? v->oow : v->ooz;
            float range = 65536.f;
#ifdef RS_GLIDE3
            if (g.rgba) range = 16777216.f;
#endif
            depth = !(raw >= -range) ? (raw < 0.f ? -1.f : 0.f) :
                    raw > range ? 1.f : raw / range;
        } else {
            float raw = (w_buffer ? depth_w(v->oow) : v->ooz) + s->bias;
            depth = !(raw > 0) ? 0 : raw >= 65535 ? 1 : raw * (1.f / 65535.f);
        }
    }
    float u = 0, t = 0;
    if (textured) {
        unsigned a = s->image[0].layout.aspect;
        float scale = (1.f / 256.f) / q;
        u = v->uv[0].s * scale * (1u << (a > 3 ? a - 3 : 0));
        t = v->uv[0].t * scale * (1u << (a < 3 ? 3 - a : 0));
    }
    if (!(u > -65536 && u < 65536)) u = 0;
    if (!(t > -65536 && t < 65536)) t = 0;
    unsigned alpha = used & USE_ALPHA ? component(v->a) : 255;
    DWORD rgb = 0xffffff;
    if (used & USE_RGB) {
#ifndef RS_GLIDE3
        if (s->delta_rgb & DELTA0) rgb = s->delta_rgb & 0xffffff;
        else
#endif
            rgb = (component(v->r) << 16) | (component(v->g) << 8) | component(v->b);
    }
    // Fog and the local-alpha selector use the high byte of the
    // iterated Z integer. Keep the unscaled Z for the depth plane.
    float local_z = v->ooz;
#ifdef RS_GLIDE3
    if (g.rgba) local_z *= 1.f / 256.f;
#endif
    unsigned kind = s->fog & 255, fog = 0;
    float plane = 0;
    if (kind && g.glide_fog) {
        float raw = kind == 1 ? v->a : kind == 2 ? v->oow : kind == 3 ? local_z : v->z;
        plane = !(raw >= -65536.f) ? 0.f : raw > 65536.f ? 65536.f : raw;
    } else if (kind) {
        fog = kind == 1 ? alpha : kind == 2 ? table_fog(s->fog_table, v->oow) :
              kind == 3 ? component(local_z * (1.f / 257.f)) : table_fog(s->fog_table, v->z);
    }
    unsigned z = 0;
    if ((used & USE_DEPTH) && local_z > 0.f)
        z = local_z >= 65535.f ? 255 : (unsigned)local_z >> 8;
    // Glide samples at half-integers. D3D8's first pixel is (0,0).
    float x = v->x - .5f;
    float y = (s->origin ? s->height - v->y : v->y) - .5f;
    GlideVertex out = {.v = {x, y, depth,
                             q, (alpha << 24) | rgb, ((255 - fog) << 24) | (z << 16), u, t}, .fog = plane};
    if ((used & USE_SECOND) && s->image[1].bound) {
        const Projected *st = v->uv + (!textured || (s->hints & 16));
        float q1 = (s->hints & 8) ? v->uv[1].q : textured ? q : v->oow;
        if (!(q1 > 0.f && q1 < 65536.f)) q1 = 1.f;
        unsigned a = s->image[1].layout.aspect;
        float x1 = st->s * (1.f / 256.f) * (1u << (a > 3 ? a - 3 : 0));
        float y1 = st->t * (1.f / 256.f) * (1u << (a < 3 ? 3 - a : 0));
        out.second = (Projected){x1 > -0x1p27f && x1 < 0x1p27f ? x1 : 0.f,
                                 y1 > -0x1p27f && y1 < 0x1p27f ? y1 : 0.f, q1};
    }
    return out;
}

static void emit(const GlideVertex *a, const GlideVertex *b, const GlideVertex *c)
{
    if (g.used == MAX_BATCH && !flush()) return;
    if (g.glide_fog && g.state.fog) {
        g.fog[g.used] = a->fog;
        g.fog[g.used+1] = b->fog;
        g.fog[g.used+2] = c->fog;
    }
    if (g.combine.inputs & USE_SECOND) {
        g.second[g.used] = a->second;
        g.second[g.used+1] = b->second;
        g.second[g.used+2] = c->second;
    }
    g.list[g.used++] = a->v;
    g.list[g.used++] = b->v;
    g.list[g.used++] = c->v;
}

static unsigned clip_window(GlideVertex **result, GlideVertex *scratch, unsigned n, unsigned capacity)
{
    const State *s = &g.state;
    const GlideWindow window = {{s->right - .5f, s->bottom - .5f, s->left - .5f, s->top - .5f},
                                g.combine.inputs & USE_SECOND, g.glide_fog && s->fog};
    return clip_convex(result,scratch,n,capacity,&window);
}

static void clipped(GlideVertex a, GlideVertex b, GlideVertex c)
{
    GlideVertex input[7], scratch[7], *p = input;
    p[0] = a;
    p[1] = b;
    p[2] = c;
    unsigned n = clip_window(&p,scratch,3,7);
    for (unsigned i = 2; i < n; ++i) emit(p,p+i-1,p+i);
}

#include "ordered.inc"

static BOOL drawing_enabled(void)
{
    const State *s = &g.state;
    return g.dev && !g.locked && s->left < s->right && s->top < s->bottom;
}

static float setup_area(const GlideVertex *a, const GlideVertex *b, const GlideVertex *c)
{
    float area = visible_area(a, b, c, g.state.origin, g.state.cull);
#ifndef RS_GLIDE3
    // Count Glide triangle setup, before scissoring and AA expansion.
    // guDraw*WithClip has already clipped its polygon at this point.
    ++tris_processed;
    if (area) ++tris_drawn;
#endif
    return area;
}

static BOOL triangle_edges(const Vertex2 *v0, const Vertex2 *v1, const Vertex2 *v2, unsigned edges)
{
    State *s = &g.state;
    if (!v0 || !v1 || !v2 || !drawing_enabled()) return FALSE;
    GlideVertex a = project(v0), b = project(v1), c = project(v2);
    float area = setup_area(&a,&b,&c);
    if (!area) return FALSE;
    if (s->left || s->top || s->right != s->width || s->bottom != s->height)
        clipped(a, b, c);
    else emit(&a, &b, &c);
    if (edges) aa_outline(a,b,c,area > 0,edges);
    return TRUE;
}

static void draw_line(const Vertex2 *v0, const Vertex2 *v1)
{
    if (!g.dev || !v0 || !v1 || g.locked) return;
    GlideVertex a = project(v0), b = project(v1);
    float dx = b.v.x - a.v.x, dy = b.v.y - a.v.y;
    if (!dx && !dy) return;
    BOOL horizontal = __builtin_fabsf(dx) >= __builtin_fabsf(dy);
    float x = horizontal ? 0 : .5f, y = horizontal ? .5f : 0;
    a.v.x -= x;
    b.v.x -= x;
    a.v.y -= y;
    b.v.y -= y;
    GlideVertex c = a, d = b;
    c.v.x += 2*x;
    c.v.y += 2*y;
    d.v.x += 2*x;
    d.v.y += 2*y;
    clipped(a, b, c);
    clipped(c, b, d);
}

static void draw_point(const Vertex2 *v)
{
    if (!v || !g.dev || g.locked) return;
    GlideVertex a = project(v);
    if (!(a.v.x >= g.state.left - .5f && a.v.y >= g.state.top - .5f &&
          a.v.x < g.state.right - .5f && a.v.y < g.state.bottom - .5f)) return;
    a.v.x = (float)(int)(a.v.x + .5f) - .5f;
    a.v.y = (float)(int)(a.v.y + .5f) - .5f;
    GlideVertex b = a, c = a, d = a;
    b.v.x += 1;
    c.v.y += 1;
    d.v.x += 1;
    d.v.y += 1;
    emit(&a, &b, &c);
    emit(&c, &b, &d);
}

#ifndef RS_GLIDE3
// The utility API clips the entire convex vertex list. Fanning first
// preserves the old diagonals and changes interpolation after clipping.
static void utility_fan(GlideVertex *p, unsigned n, unsigned capacity, BOOL ordered)
{
    n = clip_window(&p,p+capacity,n,capacity);
    if (n < 3) return;
    for (unsigned i = 0; i < n; ++i) {
        p[i].v.x = snap_window(p[i].v.x);
        p[i].v.y = snap_window(p[i].v.y);
    }
    for (unsigned i = 2; i < n; ++i) {
        float area = setup_area(p,p+i-1,p+i);
        if (!area) continue;
        emit(p,p+i-1,p+i);
        if (ordered) aa_outline(p[0],p[i-1],p[i],area > 0,aa_edges(i==2,TRUE,i+1==n));
    }
}

static void utility_triangle(const Vertex2 *a, const Vertex2 *b, const Vertex2 *c, BOOL ordered)
{
    if (!a || !b || !c || !drawing_enabled()) return;
    const State *s = &g.state;
    // Glide hands a fully visible triangle straight to grDrawTriangle
    // (or grAADrawTriangle). Only the clipping branch snaps to 12.4.
    // Test in the original window before the half-pixel shift.
    float left = s->left, right = s->right;
    float top = s->origin ? s->height - s->bottom : s->top;
    float bottom = s->origin ? s->height - s->top : s->bottom;
    if ((a->x < left && b->x < left && c->x < left) ||
        (a->x >= right && b->x >= right && c->x >= right) ||
        (a->y < top && b->y < top && c->y < top) ||
        (a->y >= bottom && b->y >= bottom && c->y >= bottom)) return;
    if (a->x >= left && a->x < right && a->y >= top && a->y < bottom &&
        b->x >= left && b->x < right && b->y >= top && b->y < bottom &&
        c->x >= left && c->x < right && c->y >= top && c->y < bottom) {
        triangle_edges(a,b,c,ordered ? aa_edges(TRUE,TRUE,TRUE) : 0);
        return;
    }
    GlideVertex p[14];
    p[0] = project(a);
    p[1] = project(b);
    p[2] = project(c);
    utility_fan(p,3,7,ordered);
}

void WINAPI guDrawPolygonVertexListWithClip(int count, const Vertex2 *v)
{
    if (!v || count < 3 || !drawing_enabled()) return;
    if ((unsigned)count > 0x7fffffffu / (2 * sizeof(GlideVertex)) - 4) return;
    unsigned capacity = (unsigned)count + 4;
    // Reserve two buffers for the original 100-vertex limit.
    static GlideVertex local[2 * (100+4)];
    GlideVertex *p = count <= 100 ? local : HeapAlloc(GetProcessHeap(),0,2*capacity*sizeof *p);
    if (!p) return;
    for (int i = 0; i < count; ++i) p[i] = project(v+i);
    utility_fan(p,count,capacity,FALSE);
    if (p != local) HeapFree(GetProcessHeap(),0,p);
}

void WINAPI grDrawTriangle(const Vertex2 *a, const Vertex2 *b, const Vertex2 *c)
{
    triangle_edges(a,b,c,0);
}

void WINAPI guDrawTriangleWithClip(const Vertex2 *a, const Vertex2 *b, const Vertex2 *c)
{
    utility_triangle(a,b,c,FALSE);
}

void WINAPI grDrawPoint(const Vertex2 *v) { draw_point(v); }
void WINAPI grDrawLine(const Vertex2 *a, const Vertex2 *b) { draw_line(a, b); }

void WINAPI grAADrawPoint(const Vertex2 *v) { aa_point(v); }
void WINAPI grAADrawLine(const Vertex2 *a, const Vertex2 *b) { aa_line(a,b); }

void WINAPI grAADrawTriangle(const Vertex2 *a, const Vertex2 *b, const Vertex2 *c,
                             BOOL ab, BOOL bc, BOOL ca)
{
    triangle_edges(a,b,c,aa_edges(ab,bc,ca));
}

void WINAPI guAADrawTriangleWithClip(const Vertex2 *a, const Vertex2 *b, const Vertex2 *c)
{
    utility_triangle(a,b,c,TRUE);
}

static void polygon2(int count, const int *indices, const Vertex2 *list, BOOL ordered)
{
    if (!list || count < 3 || (unsigned)count > 0x7fffffffu / (indices ? sizeof *indices : sizeof *list)) return;
    const Vertex2 *first = NULL, *prev = NULL;
    for (int i = 0; i < count; ++i) {
        unsigned index = indices ? (unsigned)indices[i] : (unsigned)i;
        if (index >= 0x7fffffffu / sizeof *list) return;
        const Vertex2 *v = list + index;
        if (i == 0) first = v;
        if (i >= 2) {
            unsigned edges = ordered ? aa_edges(i==2,TRUE,i+1==count) : 0;
            triangle_edges(first,prev,v,edges);
        }
        prev = v;
    }
}

void WINAPI grDrawPolygonVertexList(int count, const Vertex2 *list)
{
    polygon2(count,NULL,list,FALSE);
}

void WINAPI grDrawPolygon(int count, const int *indices, const Vertex2 *list)
{
    if (indices) polygon2(count,indices,list,FALSE);
}

void WINAPI grAADrawPolygonVertexList(int count, const Vertex2 *list)
{
    polygon2(count,NULL,list,TRUE);
}

void WINAPI grAADrawPolygon(int count, const int *indices, const Vertex2 *list)
{
    if (indices) polygon2(count,indices,list,TRUE);
}
#endif
