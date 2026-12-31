// Pixel programs are independent of the current vertex program and FVF.
// Maps refer to validated descriptions. No DirectDraw pointer survives.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CREATE_PS = 54, DELETE_PS = 55, CONSTANTS_PS = 57, CONSTANTS_PSI = 93, CONSTANTS_PSB = 94 };

static unsigned pixel_map8(Frame *f, unsigned slot, unsigned sampler)
{
    Cube8 *cube = f->cube[slot];
    if (cube) {
        f->pixel.cubes |= 1u << sampler;
        return address8(&cube->map);
    }
#ifdef RS_XPDM_GPU
    if (f->volume_depth[slot]) {
        // Two samplers can use the same image with different W modes.
        RS8Volume *v = &f->volume_map[sampler];
        vertex_copy8(&v->image, f->images + slot, sizeof v->image);
        v->depth = f->volume_depth[slot];
        v->address_w = f->address_w[sampler] ? f->address_w[sampler] : 1;
        v->border = f->border[sampler];
        f->pixel.cubes |= rs8_volume_bit(sampler);
        return address8(v);
    }
#endif
    return address8(f->images + slot);
}

#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_VOLUME_ANISO9
// Older hosts can filter ordinary textures anisotropically but reject
// a volume with the same sampler state. Fall back only for this draw.
// ps_2_0 and later have their own submission page, including s6-s15.
static void volume_min9(const Frame *f, unsigned unit, RS8Stage *stage)
{
    if (!f->volume_anisotropy && (f->pixel.cubes & rs8_volume_bit(unit)) && stage->min > 2)
        stage->min = 2;
}

// The fixed function and ps_1_x packets share live DP2 state. The two
// upper stages of ps_1_4 have already been copied into the program.
static void volume_stages9(Frame *f, unsigned *saved, BOOL restore)
{
    RS8PSUpper *upper = f->active_ps && f->active_ps->ps14 ? &f->active_ps->full.upper : &f->high;
    BOOL eight = !f->active_ps && f->layers > RS8_PS14_SAMPLERS;
    if (eight) upper = f->fixed.pair;
    RS8Stage *stage[] = {&f->packet.style.stage, &f->second.layer.stage, &f->third.layer.stage,
                         &f->pixel.fourth.layer.stage, &upper->extra[0].layer.stage, &upper->extra[1].layer.stage,
                         &f->fixed.pair[1].extra[0].layer.stage, &f->fixed.pair[1].extra[1].layer.stage};
    for (unsigned j = 0; j < (eight ? RS8_PS20_COORDS : RS8_PS14_SAMPLERS); ++j) {
        if (restore) stage[j]->min = saved[j];
        else {
            saved[j] = stage[j]->min;
            volume_min9(f,j,stage[j]);
        }
    }
}
#endif
#include "pixels20.inc"
#endif

static void free_pixels8(Frame *f)
{
    f->active_ps = NULL;
    while (f->ps_count) {
        unsigned i = --f->ps_count;
        EngFreeMem(f->ps[i]);
        f->ps[i] = NULL;
    }
    for (unsigned i = 0; i < f->used; ++i) drop_shape8(f, i);
}

static PixelFunction8 **find_pixel8(Frame *f, DWORD handle, BOOL create)
{
    for (unsigned i = 0; i < f->ps_count; ++i)
        if (f->ps[i]->handle == handle) return &f->ps[i];
    return create && f->ps_count < PS_HANDLES ? &f->ps[f->ps_count] : NULL;
}

static BOOL ps_code8(PixelFunction8 *s, const BYTE *p, unsigned bytes, DWORD limit)
{
    if (bytes < 8) return FALSE;
    DWORD version = wide(p);
    if (version < 0xffff0100u || version > limit) return FALSE;
    s->ps14 = version == RS8_PS14;
    unsigned *words = s->ps14 ? s->full.code : s->code.code;
    unsigned capacity = s->ps14 ? RS8_PS14_WORDS : RS8_PS_WORDS;
    unsigned size = 0;
    if (version >= RS8_PS12) words[size++] = version;
    p += 4;
    bytes -= 4;
    while (bytes >= 4) {
        DWORD op = wide(p);
        if (op == 0xffff) {
            RS8PSProgram decoded;
            if (bytes != 4) return FALSE;
            if (s->ps14) {
                s->full.size = size;
                if (!rs8_ps14_decode(&decoded, &s->full)) return FALSE;
            } else {
                s->code.size = size;
                if (!rs8_ps_decode(&decoded, &s->code)) return FALSE;
            }
            s->samples = decoded.samples;
            return TRUE;
        }
        unsigned length;
        if ((op & 0x8000ffffu) == 0xfffe) {
            length = ((op >> 16) + 1) * 4;
            if (length > bytes) return FALSE;
        } else if (op == 81) {
            if (bytes < 24) return FALSE;
            unsigned d = wide(p + 4), i = d & 0x7ff;
            if ((d & ~0x7ffu) != 0xa00f0000u || i >= RS8_PS_CONSTANTS) return FALSE;
            s->defined |= 1u << i;
            vertex_copy8(s->initial[i], p + 8, 16);
            length = 24;
        } else if (!op) length = 4;
        else {
            unsigned n = s->ps14 ? rs8_ps14_length(op) : rs8_ps_length(op);
            length = n * 4;
            if (!n || length > bytes || n + size > capacity) return FALSE;
            vertex_copy8(words + size, p, length);
            size += n;
        }
        p += length;
        bytes -= length;
    }
    return FALSE;
}

static void pixel_def8(Frame *f, const PixelFunction8 *s)
{
    for (unsigned mask = s->defined; mask; mask &= mask - 1) {
        unsigned i = __builtin_ctz(mask);
        vertex_copy8(f->pixel.constants[i], s->initial[i], 16);
    }
}

static BOOL set_pixel8(Frame *f, DWORD handle)
{
    PixelFunction8 *s = f->active_ps;
    if (!s || s->handle != handle) {
        PixelFunction8 **slot = handle ? find_pixel8(f, handle, FALSE) : NULL;
        if (handle && !slot) return FALSE;
        f->active_ps = s = slot ? *slot : NULL;
    }
#ifdef RS_XPDM_GPU
    if (f->split_constants) return TRUE;
#endif
    if (s && !s->ps20) pixel_def8(f, s);
    return TRUE;
}

static BOOL pixel_state8(Frame *f, DWORD code, DWORD n, const BYTE *data, DWORD *off, DWORD length)
{
    if (!n || n > 65535) return FALSE;
    unsigned header = code == DELETE_PS ? 4 : 8;
    for (unsigned j = 0; j < n; ++j) {
        if (!allow(*off, header, length)) return FALSE;
        const BYTE *p = data + *off;
        DWORD key = wide(p);
        *off += header;
#ifdef RS_XPDM_GPU
        if (code == CONSTANTS_PSI || code == CONSTANTS_PSB) {
            if (!f->ps_static) return FALSE;
            unsigned step = code == CONSTANTS_PSI ? 16 : 4;
            unsigned count = wide(p + 4);
            if (!allow(key, count, 16) || !allow(*off, count * step, length)) return FALSE;
            if (!count) continue;
            void *dst = code == CONSTANTS_PSI ? f->ps_int[key] : f->ps_bool + key;
            if (f->recording) {
                if (!block_field8(f, dst, p + 8, count * step)) return FALSE;
            } else vertex_copy8(dst, p + 8, count * step);
            *off += count * step;
            continue;
        }
#endif
        if (code == CONSTANTS_PS) {
            DWORD count = wide(p + 4);
            unsigned limit = RS8_PS_CONSTANTS;
            unsigned (*constants)[4] = f->pixel.constants;
#ifdef RS_XPDM_GPU
            if (f->split_constants) constants = f->global_ps;
            if (f->split_constants && f->ps20) limit = f->sm3 ? RS8_PS30_CONSTANTS : RS8_PS20_CONSTANTS;
            // NT5 / DX8.1b emits 16 vectors from c0 when recording the
            // pixel group, but only eight for ALL. Consume the complete
            // record and retain only the eight registers visible to ps_1_x.
            if (f->recording && limit == RS8_PS_CONSTANTS && !key && count == 16) {
                if (!allow(*off, count * 16, length) ||
                    !block_field8(f, constants, p + 8, sizeof(f->pixel.constants))) return FALSE;
                *off += count * 16;
                continue;
            }
#endif
            if (!allow(key, count, limit) || !allow(*off, count * 16, length))
                return FALSE;
            // NT5 also emits an empty constant range when rebinding a shader.
            // The header was consumed. Do not evaluate a one-past-end register.
            if (!count) continue;
#ifdef RS_XPDM_GPU
            if (f->recording) {
                if (!block_field8(f, constants[key], p + 8, count * 16)) return FALSE;
            } else
#endif
            vertex_copy8(constants[key], p + 8, count * 16);
            *off += count * 16;
            continue;
        }
        if (!key) return FALSE;
        PixelFunction8 **slot = find_pixel8(f, key, code == CREATE_PS);
        if (!slot) return FALSE;
        PixelFunction8 *s = NULL;
        if (code == CREATE_PS) {
            DWORD bytes = wide(p + 4);
            if ((bytes & 3) || !allow(*off, bytes, length)) return FALSE;
            DWORD limit = 0xffff0101u;
#ifdef RS_XPDM_GPU
            if (f->ps13) limit = f->ps14 ? RS8_PS14 : RS8_PS13;
            DWORD version = bytes >= 8 ? wide(p + 8) : 0;
            if (version == RS8_PS20 || version == RS8_PS2X || version == RS8_PS30) {
                s = create_pixel20(f, p + 12, bytes - 4, version);
                if (!s) return FALSE;
            } else
#endif
            {
                s = EngAllocMem(FL_ZERO_MEMORY, sizeof(*s), 0x38505352);
                if (!s) return FALSE;
                if (!ps_code8(s, p + 8, bytes, limit)) {
                    EngFreeMem(s);
                    return FALSE;
                }
            }
            s->handle = key;
            *off += bytes;
        }
        if (*slot) {
            if (f->active_ps == *slot) f->active_ps = NULL;
            EngFreeMem(*slot);
        } else ++f->ps_count;
        if (s) *slot = s;
        else {
            unsigned tail = --f->ps_count;
            if (slot != &f->ps[tail]) *slot = f->ps[tail];
            f->ps[tail] = NULL;
        }
    }
    return TRUE;
}

#ifdef RS_XPDM_GPU
static BOOL projection8(const Frame *f)
{
#ifdef RS_XPDM_FIXED8
    if (f->projected && f->fixed8 && !f->active_ps && ((f->transform20[0] | f->transform20[1]) & 0x100))
        return TRUE;
#endif
    return f->projected && ((f->transform | f->second.transform | f->third.transform |
        f->pixel.fourth.transform | f->high.extra[0].transform | f->high.extra[1].transform) & 0x100);
}
#endif

// Unused samplers may be null or contain a stale binding. Only sampled
// stages must resolve. Four or more fixed stages or a cube or volume use
// the extended coordinate path; ordinary draws keep the small packet.
static BOOL pixel_images8(Frame *f)
{
    const DWORD tex[] = {f->tex, f->tex1, f->tex2, f->tex3, f->tex_upper[0], f->tex_upper[1],
#ifdef RS_XPDM_FIXED8
                         f->tex20[0], f->tex20[1],
#endif
    };
    const RS8Stage *stage[] = {&f->packet.style.stage, &f->second.layer.stage,
                               &f->third.layer.stage, &f->pixel.fourth.layer.stage,
                               &f->high.extra[0].layer.stage, &f->high.extra[1].layer.stage,
#ifdef RS_XPDM_FIXED8
                               &f->sampler20[0], &f->sampler20[1],
#endif
    };
    RS8PSBinding *p = &f->pixel;
#ifdef RS_XPDM_GPU
    if (f->active_ps && f->active_ps->ps20) return pixel_images20(f, tex, stage);
    // DEF in a DDI 9 program overrides the global value just for its
    // execution. Captured state blocks must still refer to global_ps.
    if (f->active_ps && f->split_constants) {
        vertex_copy8(p->constants, f->global_ps, sizeof p->constants);
        pixel_def8(f, f->active_ps);
    }
#endif
    p->cubes = 0;
    RS8PS14Code *full = f->active_ps && f->active_ps->ps14 ? &f->active_ps->full : NULL;
    unsigned layers = 0;
#ifdef RS_XPDM_DEPTH_TEXTURES
    BOOL compare = FALSE;
#endif
    unsigned units = full ? RS8_PS14_SAMPLERS : RS8_PS_SAMPLERS;
#ifdef RS_XPDM_GPU
    if (!f->active_ps && f->ps14) units = RS8_PS14_SAMPLERS;
#endif
#ifdef RS_XPDM_FIXED8
    if (!f->active_ps && f->fixed8) units = RS8_PS20_COORDS;
#endif
    for (unsigned j = 0; j < units; ++j) {
        unsigned *map;
#ifdef RS_XPDM_FIXED8
        if (j >= 6) map = f->fixed.pair[1].maps + (j-6);
        else
#endif
        map = j < 4 ? p->maps + j : f->high.maps + (j-4);
        *map = 0;
        if (f->active_ps) {
            if (!(f->active_ps->samples & (1u << j))) continue;
        } else {
            if (layers != j || stage[j]->color <= 1 || (!tex[j] && !rs8_untextured(stage[j]))) continue;
            ++layers;
            if (!tex[j]) continue;
        }
        unsigned slot = tex[j] ? *image_link8(f, tex[j]) : 0;
        if (!slot || !f->images[slot - 1].levels) return FALSE;
#ifdef RS_XPDM_GPU
        if ((f->mip_filter[slot-1] & AUTO_DIRTY9) && !generate9(f, slot-1)) return FALSE;
#endif
#ifdef RS_XPDM_DEPTH_TEXTURES
        if (rs8_shadow_format(f->images[slot-1].format)) {
            if (f->zHandle == tex[j]) return FALSE;
            compare = TRUE;
        }
#endif
        *map = pixel_map8(f, slot - 1, j);
    }
    if (full) vertex_copy8(&full->upper, &f->high, sizeof f->high);
#ifdef RS_XPDM_GPU
    // Verify all three markers before assigning a private interpretation
    // to a legal ps_1_4. The host checks every field again at submission.
    if (full && f->glide_combine && !p->cubes &&
        rs8_h5_identify(f->packet.style.factor, p->constants[7]) &&
        rs8_h5_matches(full->code, full->size, f->active_ps->samples)) p->cubes = RS8_PS_H5;
#ifdef RS_XPDM_PACKED_RGB
    // D3D9 alone advertises PixelShader1xMaxValue = 255. Preserve
    // legacy DX8 clamping even when both runtimes share the adapter.
    if (f->active_ps && f->packed_rgb && f->split_constants && p->cubes != RS8_PS_H5)
        p->cubes |= RS8_PS_RANGE_255;
#endif
    // A software vertex pipeline can leave a projected coordinate in
    // XYZRHW. Carry the count even though its matrix is already applied.
    // ps_1_4 and ps_2_0 specify projection in their own instructions.
    if (!full && (f->active_ps || layers) && projection8(f)) {
        f->tl.transform = f->transform;
        p->cubes |= RS8_PS_PROJECTED;
    }
#endif
    p->program = full ? address8(full) : f->active_ps ? address8(&f->active_ps->code) :
                 layers > 4 ? address8(&f->high) : 0;
#ifdef RS_XPDM_FIXED8
    if (layers > RS8_PS14_SAMPLERS) {
        // Leave shader resources and legacy packets in place. The
        // second pair shares its input state with ps_2_0 samplers.
        vertex_copy8(&f->fixed.pair[0], &f->high, sizeof f->high);
        for (unsigned i = 0; i < 2; ++i) {
            RS8Second *extra = &f->fixed.pair[1].extra[i];
            extra->layer.stage = f->sampler20[i];
            extra->transform = f->transform20[i];
            vertex_copy8(extra->texture, f->texture20[i], sizeof extra->texture);
        }
        p->program = address8(&f->fixed);
    }
#endif
    f->extended = !!f->active_ps || p->cubes || layers >= 4;
#ifdef RS_XPDM_DEPTH_TEXTURES
    // Preserve the comparison coordinate even for one fixed stage.
    if (compare) f->extended = TRUE;
#endif
    f->layers = f->active_ps ? 4 : layers;
    return TRUE;
}
