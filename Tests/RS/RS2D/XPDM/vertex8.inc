// Direct3D 7 transform-and-lighting state for untransformed DP2 draws.
// The sparse light table belongs to the context, not to the calling
// thread. Only active lights travel with a draw.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void vertex_copy8(void *dst, const void *src, unsigned bytes)
{
    // Unaligned command bytes and plain state owned by this context.
    // No FPU/SSE or CRT in the display driver. The x86 ABI clears DF.
    BYTE *out = (BYTE *)dst;
    const BYTE *in = (const BYTE *)src;
#if defined(__i386__) || defined(__x86_64__)
    ULONG_PTR words = bytes / 4;
    __asm__ volatile("rep movsl" : "+D"(out), "+S"(in), "+c"(words) : : "memory");
    bytes %= 4;
#endif
    for (unsigned i = 0; i < bytes; ++i) out[i] = in[i];
}

static void identity8(unsigned *m)
{
    for (unsigned i = 0; i < 16; ++i) m[i] = i % 5 ? 0 : 0x3f800000;
}

static void vertex_init8(Frame *f)
{
    RS8Transform *t = &f->tl;
    identity8(t->world);
    identity8(t->view);
    identity8(t->projection);
    identity8(t->texture);
    identity8(f->second.texture);
    RS8Stage *next = &f->second.layer.stage;
    next->color = next->alpha = next->coord = 1;
    next->color1 = next->alpha1 = 2;
    next->color2 = next->alpha2 = 1;
    next->u = next->v = next->mag = next->min = next->mip = 1;
    identity8(f->third.texture);
    f->third.layer.stage = *next;
    f->third.layer.stage.coord = 2;
#ifdef RS_XPDM_PS
    identity8(f->pixel.fourth.texture);
    f->pixel.fourth.layer.stage = *next;
    f->pixel.fourth.layer.stage.coord = 3;
    for (unsigned i = 0; i < 2; ++i) {
        identity8(f->high.extra[i].texture);
        f->high.extra[i].layer.stage = *next;
        f->high.extra[i].layer.stage.coord = i + 4;
    }
#endif
#ifdef RS_XPDM_GPU
    for (unsigned i = 0; i < RS_XPDM_FIXED_COUNT; ++i) {
        f->operand[i].color0 = f->operand[i].alpha0 = f->operand[i].result = 1; // CURRENT
        f->operand[i].argb = 0xffffffffu;
    }
    f->color_write = 15;
    f->antialias = TRUE;
    f->sample_mask = 0xffffffffu;
    for (unsigned i = 0; i < RS8_TARGET_COUNT - 1; ++i) f->extra_write[i] = 15;
    f->blend_op = 1;
    f->separate_alpha = FALSE;
    f->alpha_op = 1;      // ADD
    f->alpha_source = 2;  // ONE
    f->alpha_dest = 1;    // ZERO
    f->output_state = (RS8Output9){.factor = 0xffffffffu};
    f->stencil_state = (RS8Depth9){1, 8, 1, 1, 1, 0, 255, 255};
    f->two_sided_enabled = FALSE;
    f->ccw_func = 8;
    f->ccw_fail = f->ccw_zfail = f->ccw_pass = 1;
    unsigned worlds = f->matrix_palette ? RS8_WORLD_COUNT : 4;
    for (unsigned i = 1; i < worlds; ++i) identity8(f->extra_world[i-1]);
    for (unsigned i = 0; i < 2; ++i) identity8(f->texture20[i]);
    for (unsigned i = RS8_PS14_SAMPLERS; i < SAMPLERS9; ++i) {
        RS8Stage *stage = &f->sampler20[i - RS8_PS14_SAMPLERS];
        *stage = *next;
        stage->coord = i;
    }
    f->vertex_blend = f->indexed_blend = f->tween_factor = 0;
    f->rect = (RS8Rect){0, 0, f->packet.width, f->packet.height};
    f->clipping = TRUE;
    f->point = (RS8PointState){.size=0x3f800000, .minimum=0x3f800000, .a=0x3f800000,
                               .maximum=0x43800000}; // 256 px
#endif
    t->width = f->packet.width;
    t->height = f->packet.height;
    t->far_z = t->fog_end = t->density = 0x3f800000;
    t->lighting = t->color_vertex = t->local_viewer = 1;
    t->diffuse = 1;
    t->specular = 2;
    for (unsigned i = 0; i < 4; ++i) t->surface.diffuse[i] = 0x3f800000;
}

static BOOL vertex_state8(Frame *f, DWORD id, DWORD value)
{
    RS8Transform *t = &f->tl;
    switch (id) {
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_WRAP_SM3
    case 198: case 199: case 200: case 201: // D3DRS_WRAP8..15 use a separate range.
    case 202: case 203: case 204: case 205:
        return !f->wrap_sm3 || scalar_state8(f, &f->upper_wrap[id-198], value & 15u);
#endif
    case 128: case 129: case 130: case 131: // D3DRS_WRAP0..7
    case 132: case 133: case 134: case 135:
        if (!f->coordinate_wrap) return TRUE;
        // Legacy runtimes can clear one axis starting from all ones
        // (e.g. 0xfffffffe). Only the four D3DWRAPCOORD bits are state.
        value &= 15u;
        if (value) f->has_wrap = TRUE;
        return scalar_state8(f, &f->wrap[id-128], value);
    case 35: return !f->table_fog || (value <= 3 && scalar_state8(f, &f->fog_mode, value));
#endif
    case 36: return scalar_state8(f, &t->fog_start, value);
    case 37: return scalar_state8(f, &t->fog_end, value);
    case 38: return scalar_state8(f, &t->density, value);
    case 48: return scalar_state8(f, &t->range_fog, value);
    case 137: return scalar_state8(f, &t->lighting, value);
    case 139: return scalar_state8(f, &t->ambient, value);
    case 140: return scalar_state8(f, &t->fog_mode, value);
    case 141: return scalar_state8(f, &t->color_vertex, value);
    case 142: return scalar_state8(f, &t->local_viewer, value);
    case 143: return scalar_state8(f, &t->normalize, value);
    case 145: return scalar_state8(f, &t->diffuse, value);
    case 146: return scalar_state8(f, &t->specular, value);
    case 147: return scalar_state8(f, &t->ambient_source, value);
    case 148: return scalar_state8(f, &t->emissive, value);
    case 151: return scalar_state8(f, &f->vertex_blend, value);
    case 152: return scalar_state8(f, &f->clip_mask, value);
#ifdef RS_XPDM_GPU
    case 136: return scalar_state8(f, &f->clipping, !!value);
    case 154: return scalar_state8(f, &f->point.size, value);
    case 155: return scalar_state8(f, &f->point.minimum, value);
    case 156: return scalar_state8(f, &f->point.sprite, !!value);
    case 157: return scalar_state8(f, &f->point.scale, !!value);
    case 158: return scalar_state8(f, &f->point.a, value);
    case 159: return scalar_state8(f, &f->point.b, value);
    case 160: return scalar_state8(f, &f->point.c, value);
    case 166: return scalar_state8(f, &f->point.maximum, value);
    case 167: return scalar_state8(f, &f->indexed_blend, !!value);
    case 170: return scalar_state8(f, &f->tween_factor, value);
#endif
    }
    return TRUE;
}

// DP2's DWORD light indices are independent of the number of active
// lights. CREATE reserves an index but carries no light data. Materialize
// only definitions from SETLIGHT_DATA, never an array indexed by a guest
// DWORD. For a light enabled before SetLight, use the Direct3D default.
static const RS8Light default_light8 = {
    .kind = 3, .diffuse = {0x3f800000, 0x3f800000, 0x3f800000, 0},
    .direction = {0, 0, 0x3f800000}
};

static RS8Light *source8(Frame *f, unsigned index, BOOL write)
{
    for (unsigned i = 0; i < f->defined_lights; ++i)
        if (f->light_keys[i] == index) return &f->sources[i];
    if (!write || f->defined_lights == RS8_LIGHT_HANDLES) return NULL;
    unsigned i = f->defined_lights++;
    f->light_keys[i] = index;
    return &f->sources[i];
}

static BOOL light8(Frame *f, unsigned index, unsigned action, const BYTE *data)
{
    RS8Transform *t = &f->tl;
    unsigned slot = 0;
    while (slot < t->count && f->enabled[slot] != index) ++slot;
    if (action == 2) {
        RS8Light *source = source8(f, index, TRUE);
        if (!source) return FALSE;
        vertex_copy8(source, data, sizeof(*source));
        if (slot < t->count) vertex_copy8(t->lights + slot, source, sizeof(*source));
    } else if (action == 1) {
        if (slot < t->count) {
            --t->count;
            f->enabled[slot] = f->enabled[t->count];
            vertex_copy8(t->lights + slot, t->lights + t->count, sizeof(RS8Light));
        }
    } else if (!action) {
        if (slot == t->count) {
            if (slot >= RS8_LIGHTS) return FALSE;
            const RS8Light *source = source8(f, index, FALSE);
            f->enabled[slot] = index;
            ++t->count;
            vertex_copy8(t->lights + slot, source ? source : &default_light8, sizeof(RS8Light));
        }
    } else return FALSE;
    return TRUE;
}

static BOOL vertex_command8(Frame *f, DWORD code, DWORD n, const BYTE *data, DWORD length, DWORD *off)
{
    RS8Transform *t = &f->tl;
    for (DWORD i = 0; i < n; ++i) {
        const BYTE *p = data + *off;
        unsigned bytes = code == 28 ? 16 : code == 35 ? 4 : code == 33 || code == 36 ? 68 : 8;
        if (!allow(*off, bytes, length)) return FALSE;
        unsigned which = wide(p);
#ifdef RS_XPDM_GPU
        if (f->recording && code != 36) {
            switch (code) {
            case 28:
                if (!block_field8(f, &t->x, p, 16)) return FALSE;
                break;
            case 32:
                if (!block_field8(f, &t->near_z, p, 8)) return FALSE;
                break;
            case 33:
                if (!block_field8(f, &t->surface, p, bytes)) return FALSE;
                break;
            case 34: {
                DWORD action = wide(p + 4);
                if (action == 2) {
                    bytes += sizeof(RS8Light);
                    if (!allow(*off, bytes, length) ||
                        !remember8(f, BLOCK_LIGHT, which, p + 8, sizeof(RS8Light))) return FALSE;
                } else if (action > 1 || !remember8(f, BLOCK_ENABLE, which, &action, 4)) return FALSE;
                break;
            }
            case 35: break;
            default: return FALSE;
            }
            *off += bytes;
            continue;
        }
#endif
        switch (code) {
        case 28:
            t->x = which;
            t->y = wide(p + 4);
            t->width = wide(p + 8);
            t->height = wide(p + 12);
            break;
        case 32:
            t->near_z = which;
            t->far_z = wide(p + 4);
            break;
        case 33:
            vertex_copy8(&t->surface, p, bytes);
            break;
        case 34: {
            unsigned action = wide(p + 4);
            if (action == 2) bytes += sizeof(RS8Light);
            if (!allow(*off, bytes, length) || !light8(f, which, action, p + 8)) return FALSE;
            break;
        }
        case 35:
            // All indices exist implicitly until the first SETLIGHT_DATA.
            break;
        case 36: {
            unsigned id = which & 0x7fffffffu;
            unsigned *m = id == 1 || id == 256 ? t->world : id == 2 ? t->view :
                          id == 3 ? t->projection : id == 16 ? t->texture : id == 17 ? f->second.texture :
                          id == 18 ? f->third.texture : NULL;
#ifdef RS_XPDM_PS
            if (id == 19) m = f->pixel.fourth.texture;
            if (id == 20 || id == 21) m = f->high.extra[id-20].texture;
#endif
#ifdef RS_XPDM_GPU
            if (id == 3 && f->table_fog && !scalar_state8(f, &f->w_fog, 0)) return FALSE;
            if (id >= 257 && id < 256 + (f->matrix_palette ? RS8_WORLD_COUNT : 4))
                m = f->extra_world[id - 257];
            if (id == 22 || id == 23) m = f->texture20[id-22];
            if (id >= 4 && id <= 6) m = f->extra_world[id - 4];
#endif
            if (m) {
#ifdef RS_XPDM_GPU
                if (f->recording) {
                    unsigned unit[16];
                    if (which >> 31) identity8(unit);
                    if (!block_field8(f, m, which >> 31 ? (const void *)unit : p + 4, 64)) return FALSE;
                } else
#endif
                if (which >> 31) identity8(m);
                else vertex_copy8(m, p + 4, 64);
            } else if (!(id >= 18 && id < 24) && !(id >= 4 && id <= 6) &&
                       !(id >= 257 && id <= 511)) return FALSE;
            break;
        }
        default: return FALSE;
        }
        *off += bytes;
    }
    return TRUE;
}
