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
#endif
#ifdef RS_XPDM_GPU
    for (unsigned i = 0; i < 3; ++i) identity8(f->extra_world[i]);
    f->vertex_blend = f->indexed_blend = 0;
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

static void vertex_state8(Frame *f, DWORD id, DWORD value)
{
    RS8Transform *t = &f->tl;
    switch (id) {
    case 36: t->fog_start = value; break;
    case 37: t->fog_end = value; break;
    case 38: t->density = value; break;
    case 48: t->range_fog = value; break;
    case 137: t->lighting = value; break;
    case 139: t->ambient = value; break;
    case 140: t->fog_mode = value; break;
    case 141: t->color_vertex = value; break;
    case 142: t->local_viewer = value; break;
    case 143: t->normalize = value; break;
    case 145: t->diffuse = value; break;
    case 146: t->specular = value; break;
    case 147: t->ambient_source = value; break;
    case 148: t->emissive = value; break;
    case 151: f->vertex_blend = value; break;
    case 152: f->clip_mask = value; break;
#ifdef RS_XPDM_GPU
    case 154: f->point.size = value; break;
    case 155: f->point.minimum = value; break;
    case 156: f->point.sprite = !!value; break;
    case 157: f->point.scale = !!value; break;
    case 158: f->point.a = value; break;
    case 159: f->point.b = value; break;
    case 160: f->point.c = value; break;
    case 166: f->point.maximum = value; break;
    case 167: f->indexed_blend = !!value; break;
#endif
    }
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
#endif
#ifdef RS_XPDM_GPU
            if (id >= 257 && id <= 259) m = f->extra_world[id - 257];
            if (id >= 4 && id <= 6) m = f->extra_world[id - 4];
#endif
            if (m) {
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
