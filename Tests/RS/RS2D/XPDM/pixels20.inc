// ps_2_0 has a different register file and explicit instruction lengths.
// Only allocate this payload for a version 2 program. The host validates
// the normalized stream again, before reading any texture descriptions.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL pixel_code20(PixelFunction20 *s, const BYTE *p, unsigned bytes, BOOL mrt, BOOL volume,
                         unsigned extended)
{
    RS8PS20Code *page = &s->page;
    unsigned *code = extended ? ((PixelFunction2X *)s)->words : page->code;
    unsigned size = 0, limit = extended ? RS8_PS2X_WORDS : RS8_PS20_WORDS;
    while (bytes >= 4) {
        DWORD token = wide(p);
        if (token == 0xffff) {
            RS8PS20Info info;
            if (bytes != 4 || !rs8_ps20_stream(&info, NULL, code, size, extended)) return FALSE;
            if (!mrt && info.outputs > 1) return FALSE;
            if (!volume && (info.cubes >> 16)) return FALSE;
            if (extended) {
                RS8PS2XHeader h = {.words = size};
                for (unsigned k = 0; k < size; k += RS8_PS2X_PAGE)
                    h.address[k / RS8_PS2X_PAGE] = address8(code + k);
                vertex_copy8(page->code, &h, sizeof h);
                page->size = extended == 2 ? RS8_PS2A_BLOCK : RS8_PS2X;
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
            if ((d & ~0x7ffu) != 0xa00f0000u || i >= RS8_PS20_CONSTANTS) return FALSE;
            s->shader.defined |= 1u << i;
            vertex_copy8(s->initial[i], p + 8, 16);
            words = 6;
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
static PixelFunction8 *create_pixel20(Frame *f, const BYTE *p, unsigned bytes, BOOL extended)
{
    if (!f->ps20 || (extended && !f->ps2b)) return NULL;
    for (;;) {
        unsigned size = extended ? sizeof(PixelFunction2X) : sizeof(PixelFunction20);
        PixelFunction20 *s = EngAllocMem(FL_ZERO_MEMORY, size, 0x38505352);
        if (!s) return NULL;
        unsigned profile = !extended ? 0 : f->ps2a ? 2 : 1;
        if (pixel_code20(s, p, bytes, f->mrt, f->volume, profile)) {
            if (!f->split_constants) {
                vertex_copy8(f->global_ps, f->pixel.constants, sizeof f->pixel.constants);
                f->split_constants = TRUE;
            }
            return &s->shader;
        }
        EngFreeMem(s);
        if (extended || !f->ps2b) return NULL;
        extended = TRUE;
    }
}

static BOOL pixel_images20(Frame *f, const DWORD *tex, const RS8Stage *const *stages)
{
    PixelFunction20 *s = (PixelFunction20 *)f->active_ps;
    RS8PS20Code *page = &s->page;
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
        page->maps[j] = pixel_map8(f, slot - 1, j);
    }
    f->pixel.program = address8(page);
    f->extended = TRUE;
    f->layers = RS8_PS20_COORDS;
    return TRUE;
}
