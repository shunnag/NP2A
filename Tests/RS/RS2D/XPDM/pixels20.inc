// Models 2 and 3 have a different register file and explicit instruction
// lengths. Only allocate the payload for that model. The host validates
// the normalized stream again, before reading any texture descriptions.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL pixel_code20(PixelFunction20 *s, const BYTE *p, unsigned bytes, BOOL mrt, BOOL volume,
                         unsigned extended)
{
    RS8PS20Code *page = &s->page;
    unsigned *code = extended ? ((PixelFunction2X *)s)->words : page->code;
    PixelFunction30 *three = extended == 5 ? (PixelFunction30 *)s : NULL;
    unsigned size = 0, limit = three ? RS8_PS30_WORDS : extended ? RS8_PS2X_WORDS : RS8_PS20_WORDS;
    while (bytes >= 4) {
        DWORD token = wide(p);
        if (token == 0xffff) {
            RS8PS20Info info;
            if (bytes != 4) return FALSE;
            if (extended >= 3) {
                // The linker uses the decoded stream as scratch. Keep
                // it off the NT kernel stack and out of the saved shader.
                RS8PSInstruction *ins = EngAllocMem(0, RS8_PS2X_SLOTS * sizeof(*ins), 0x38505352);
                if (!ins) return FALSE;
                BOOL ok = rs8_ps_parse_mode(&info, ins, code, size, three ? 3 : extended - 1,
                                            &((PixelFunction2X *)s)->local, three ? &three->loop : NULL);
                EngFreeMem(ins);
                if (!ok) return FALSE;
            } else if (!rs8_ps20_stream(&info, NULL, code, size, extended)) return FALSE;
            if (!mrt && info.outputs > 1) return FALSE;
            if (!volume && (info.cubes >> 16)) return FALSE;
            if (three) {
                three->input = info.input;
                page->size = RS8_PS30;
                RS8PS30Header h = {.base.program.words = size};
                for (unsigned k = 0; k < size; k += RS8_PS2X_PAGE) {
                    unsigned i = k / RS8_PS2X_PAGE;
                    if (i < 3) h.base.program.address[i] = address8(code + k);
                    else h.more[i-3] = address8(code + k);
                }
                vertex_copy8(page->code, &h, sizeof h);
            } else if (extended) {
                RS8PS2XHeader h = {.words = size};
                for (unsigned k = 0; k < size; k += RS8_PS2X_PAGE)
                    h.address[k / RS8_PS2X_PAGE] = address8(code + k);
                vertex_copy8(page->code, &h, sizeof h);
                page->size = extended == 4 ? RS8_PS2D_BLOCK : extended == 3 ? RS8_PS2F_BLOCK :
                             extended == 2 ? RS8_PS2A_BLOCK : RS8_PS2X;
            } else page->size = size;
            s->shader.samples = info.samples;
            s->shader.ps20 = TRUE;
            return TRUE;
        }
        unsigned words;
        if ((token & 0x8000ffffu) == 0xfffe) {
            words = (token >> 16) + 1;
            if (words > bytes / 4) return FALSE;
        } else if (token == 0x05000051) {
            if (bytes < 24) return FALSE;
            unsigned d = wide(p + 4), i = d & 0x7ff;
            if ((d & ~0x7ffu) != 0xa00f0000u || i >= (three ? RS8_PS30_CONSTANTS : RS8_PS20_CONSTANTS))
                return FALSE;
            if (i >= RS8_PS20_CONSTANTS) {
                i -= RS8_PS20_CONSTANTS;
                three->defined[i/32] |= 1u << (i%32);
                vertex_copy8(three->initial[i], p + 8, 16);
            } else {
                s->shader.defined |= 1u << i;
                vertex_copy8(s->initial[i], p + 8, 16);
            }
            words = 6;
        } else if (token == 0x05000030 || token == 0x0200002f) {
            if (extended < 3) return FALSE;
            PixelFunction2X *x = (PixelFunction2X *)s;
            words = token == 0x05000030 ? 6 : 3;
            if (words > bytes / 4) return FALSE;
            unsigned dst = wide(p + 4), k = dst & 15, mask = 1u << k;
            if (words == 6) { // defi
                if ((dst & ~15u) != 0xf00f0000u) return FALSE;
                x->local.count[k] = wide(p + 8);
                if (three) {
                    three->loop.first[k] = wide(p + 12);
                    three->loop.step[k] = wide(p + 16);
                }
                x->defined_i |= mask;
            } else { // defb
                if ((dst & ~15u) != 0xe00f0800u) return FALSE;
                x->local.booleans = (x->local.booleans & ~mask) | (wide(p + 8) ? mask : 0);
                x->defined_b |= mask;
            }
        } else {
            words = 1 + ((token >> 24) & 15);
            if (words > bytes / 4 || words > limit - size) return FALSE;
            vertex_copy8(code + size, p, words * 4);
            size += words;
        }
        p += words * 4;
        bytes -= words * 4;
    }
    return FALSE;
}

// The NT5 Direct3D 9 runtime accepts ps_2_x at CreatePixelShader,
// then rewrites the DP2 version to 2.0, even for 512-slot programs.
// Prefer the compact encoding when possible. Only a negotiated host
// can receive a program that requires the extended register file or
// instruction budget. Don't publish any state from a failed decode.
static PixelFunction8 *create_pixel20(Frame *f, const BYTE *p, unsigned bytes, DWORD version)
{
    if (!f->ps20 || (version == RS8_PS2X && !f->ps2b) || (version == RS8_PS30 && !f->sm3))
        return NULL;
    unsigned profile = version == RS8_PS30 ? 5 : version == RS8_PS20 ? 0 : f->ps2a ? 2 : 1;
    for (;;) {
        unsigned size = profile == 5 ? sizeof(PixelFunction30) :
                        profile ? sizeof(PixelFunction2X) : sizeof(PixelFunction20);
        unsigned words = profile == 5 ? RS8_PS30_WORDS : profile ? RS8_PS2X_WORDS : 0;
        PixelFunction20 *s = EngAllocMem(FL_ZERO_MEMORY, size + 4 * words, 0x38505352);
        if (!s) return NULL;
        if (profile) ((PixelFunction2X *)s)->words = (unsigned *)((BYTE *)s + size);
        if (pixel_code20(s, p, bytes, f->mrt, f->volume, profile)) {
            if (!f->split_constants) {
                vertex_copy8(f->global_ps, f->pixel.constants, sizeof f->pixel.constants);
                f->split_constants = TRUE;
            }
            return &s->shader;
        }
        EngFreeMem(s);
        if (!profile && f->ps2b) profile = f->ps2a ? 2 : 1;
        else if (profile == 2 && f->ps_static) profile = f->ps_dynamic ? 4 : 3;
        else return NULL;
    }
}

static void pixel_flow20(Frame *f, PixelFunction2X *x)
{
    RS8PS2FlowHeader h;
    vertex_copy8(&h.program, x->fn.page.code, sizeof h.program);
    h.constants.booleans = x->local.booleans;
    for (unsigned k = 0; k < 16; ++k) {
        unsigned mask = 1u << k;
        if (!(x->defined_b & mask) && f->ps_bool[k]) h.constants.booleans |= mask;
        h.constants.count[k] = x->defined_i & mask ? x->local.count[k] : f->ps_int[k][0];
    }
    vertex_copy8(x->fn.page.code, &h, sizeof h);
    if (x->fn.page.size == RS8_PS30) {
        RS8PS30Header data;
        vertex_copy8(&data, x->fn.page.code, sizeof data);
        PixelFunction30 *s = (PixelFunction30 *)x;
        for (unsigned j = 0; j < 16; ++j) {
            BOOL local = !!(x->defined_i & (1u << j));
            data.loop.first[j] = local ? s->loop.first[j] : f->ps_int[j][1];
            data.loop.step[j] = local ? s->loop.step[j] : f->ps_int[j][2];
        }
        unsigned (*high)[4] = f->global_ps + RS8_PS20_CONSTANTS;
        for (unsigned j = 0; j < RS8_PS30_EXTRA / 32; ++j) {
            if (!s->defined[j]) continue;
            if (high != f->local_ps30) {
                vertex_copy8(f->local_ps30, high, sizeof f->local_ps30);
                high = f->local_ps30;
            }
            for (unsigned bits = s->defined[j]; bits; bits &= bits - 1) {
                unsigned i = j*32 + __builtin_ctz(bits);
                vertex_copy8(high[i], s->initial[i], 16);
            }
        }
        data.high = address8(high);
        vertex_copy8(x->fn.page.code, &data, sizeof data);
    }
}

// Byte-addressed SWVP draws refer to the original POSITIONT record.
// They bypass the fixed-function gather that otherwise sorts fields.
static BOOL post_vertex30(Frame *f, RS8Packet *q)
{
    if (!f->sm3 || !(f->declaration & 1) || !f->active_ps || !f->active_ps->ps20 ||
        ((PixelFunction20 *)f->active_ps)->page.size != RS8_PS30) return q->fvf != RS8_PS30_SCREEN;
    unsigned n = 0;
    while (n < f->decl_count && f->decl[n]->handle != f->declaration) ++n;
    if (n == f->decl_count) return FALSE;
    const VertexDecl9 *d = f->decl[n];
    if (!d->count || d->element[0].semantic != 9 || d->element[0].field != 4 || d->multiple ||
        q->stride < 16 || q->stride > RS8_MAX_STRIDE) return FALSE;
    PixelFunction30 *s = (PixelFunction30 *)f->active_ps;
    RS8PS30Post post = {0};
    for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i) {
        for (unsigned j = 0; j < 4; ++j) {
            unsigned id = s->input.semantic[i][j];
            if (!id) continue;
            unsigned semantic = ((id - 1) & 15) | (((id - 1) >> 4) << 16);
            unsigned p = 1;
            while (p < d->count && d->element[p].semantic != semantic) ++p;
            if (p == d->count) return FALSE;
            DWORD field = d->element[p].field;
            unsigned size = rs8_vs_width9((field & 255) - 1);
            if (!size || (field >> 8) + size > q->stride) return FALSE;
            post.field[i][j] = (unsigned short)field;
        }
    }
    BYTE *data = (BYTE *)s->base.fn.page.code;
    vertex_copy8(data + __builtin_offsetof(RS8PS30Header, post), &post, sizeof post);
    q->fvf = RS8_PS30_SCREEN;
    return TRUE;
}

static BOOL pixel_images20(Frame *f, const DWORD *tex, const RS8Stage *const *stages)
{
    PixelFunction20 *s = (PixelFunction20 *)f->active_ps;
    RS8PS20Code *page = &s->page;
    if (page->size == RS8_PS2F_BLOCK || page->size == RS8_PS2D_BLOCK || page->size == RS8_PS30)
        pixel_flow20(f, (PixelFunction2X *)s);
    vertex_copy8(page->constants, f->global_ps, sizeof page->constants);
    for (unsigned mask = s->shader.defined; mask; mask &= mask - 1) {
        unsigned i = __builtin_ctz(mask);
        vertex_copy8(page->constants[i], s->initial[i], 16);
    }
    for (unsigned j = 0; j < 2; ++j) {
        page->transform[j] = f->high.extra[j].transform;
        vertex_copy8(page->texture[j], f->high.extra[j].texture, 64);
        page->transform[j+2] = f->transform20[j];
        vertex_copy8(page->texture[j+2], f->texture20[j], 64);
    }
    f->pixel.cubes = 0;
    for (unsigned j = 0; j < RS8_PS20_SAMPLERS; ++j) {
        page->stages[j] = j < RS8_PS14_SAMPLERS ? *stages[j] : f->sampler20[j-RS8_PS14_SAMPLERS];
#ifdef RS_XPDM_WRAP_SM3
        // Wrap is keyed by the TEXCOORD usage index, including inputs
        // with no sampler. Keep it local to the SM3 draw descriptor.
        if (j >= RS8_PS20_COORDS && page->size == RS8_PS30 && f->wrap_sm3)
            rs8_set_wrap(&page->stages[j], f->upper_wrap[j-RS8_PS20_COORDS]);
#endif
        if (j >= RS8_PS14_SAMPLERS && (f->has_border || f->has_srgb))
            rs8_set_sampler(&page->stages[j], f->border[j], f->linearize[j]);
        if (j >= RS8_PS14_SAMPLERS && f->has_lod) {
            rs8_set_levels(&page->stages[j], f->lod_bias[j], f->max_level[j]);
            rs8_set_anisotropy(&page->stages[j], f->max_aniso[j]);
        }
        page->maps[j] = 0;
        if (!(s->shader.samples & (1u << j))) continue;
        DWORD handle = j < RS8_PS14_SAMPLERS ? tex[j] : f->tex20[j-RS8_PS14_SAMPLERS];
        unsigned slot = handle ? *image_link8(f, handle) : 0;
        if (!slot || !f->images[slot-1].levels) return FALSE;
        if ((f->mip_filter[slot-1] & AUTO_DIRTY9) && !generate9(f, slot-1)) return FALSE;
#ifdef RS_XPDM_DEPTH_TEXTURES
        if (handle == f->zHandle && rs8_shadow_format(f->images[slot-1].format)) return FALSE;
#endif
        page->maps[j] = pixel_map8(f, slot - 1, j);
#ifdef RS_XPDM_VOLUME_ANISO9
        volume_min9(f,j,&page->stages[j]);
#endif
    }
    f->pixel.program = address8(page);
    f->extended = TRUE;
    f->layers = RS8_PS20_COORDS;
    return TRUE;
}
