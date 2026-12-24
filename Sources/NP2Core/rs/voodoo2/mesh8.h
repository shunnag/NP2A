// Send object-space meshes to Metal without expanding every index to a
// transformed vertex on the emulation thread. Only host-owned snapshots
// survive a command. Keep a CPU fallback for a failed command buffer.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

typedef struct {
    RS8Packet packet;
    RS8Transform transform;
} RS8MeshBackup;

static RS8MeshDraw rs8_mesh_draws[RS8_MATERIALS];
static RS8MeshBackup rs8_mesh_backup[RS8_MATERIALS];
static RS8MeshArena rs8_mesh_arena;

static void rs8_mesh_uniforms_from(RS8MeshState *u, unsigned material, const RS8Context *c)
{
    const RS8Packet *q = c->q;
    const RS8Transform *t = c->t;
    *u = (RS8MeshState){
        .diffuse = c->diffuse, .specular = c->specular, .ambient = c->ambient,
        .emissive = c->emissive, .global = c->global,
        .fog = {c->fog_start, c->fog_end, c->density, c->power},
        .stride = q->stride / 4, .fvf = q->fvf, .material = material,
        .wide = q->version == RS8_VERSION_XRGB, .lighting = c->lit,
        .count = c->lit ? t->count : 0, .local_viewer = t->local_viewer,
        .normalize_normal = t->normalize, .coord = c->tex_offset[0] / 4,
        .generate = c->generate[0], .transform = c->transform[0], .components = c->tex_size[0] / 4,
        .specular_on = q->style.specular, .fog_mode = q->style.fog ? t->fog_mode : 0,
        .range_fog = t->range_fog, .sampled = c->sampled
    };
    if (t->color_vertex) {
        unsigned source[] = {0, q->fvf & 64 ? 1u : 0u, q->fvf & 128 ? 2u : 0u};
        u->kd = source[t->diffuse];
        u->ks = source[t->specular];
        u->ka = source[t->ambient_source];
        u->ke = source[t->emissive];
    }
    memcpy(u->camera, &c->camera, sizeof u->camera);
    memcpy(u->projection, &c->projection, sizeof u->projection);
    memcpy(u->normal, &c->normal, sizeof u->normal);
    memcpy(u->texture, &c->texture[0], sizeof u->texture);
    for (unsigned j = 0; j < u->count; ++j) {
        const RS8Lamp *l = c->lights + j;
        u->lamps[j] = (RS8MeshLight){l->diffuse, l->specular, l->ambient, l->position,
            l->direction, {l->a0, l->a1, l->a2, l->range}, {l->inner, l->outer, l->falloff, (float)l->kind}};
    }
}

// Index validation precedes every vertex read. Keep all 65536 possible
// WORD indices including 0xffff by widening to Metal UInt32. The runtime
// can supply a negative base (encoded modulo 2^32).
static bool rs8_mesh_indices(const RS8Packet *q, const uint8_t *ix, uint32_t *indices,
                             unsigned *base, unsigned *length)
{
    unsigned low = UINT32_MAX, high = 0, n = q->count * 3;
    if (q->primitive == RS8_SINGLE && ix && q->index_stride == 6) {
        for (unsigned i = 0; i < n; ++i) {
            unsigned v = rs8_index16(ix + i*2) + q->start;
            if (v < low) low = v;
            if (v > high) high = v;
            indices[i] = v;
        }
    } else {
        for (unsigned j = 0; j < q->count; ++j) {
            for (unsigned i = 0; i < 3; ++i) {
                unsigned v = rs8_vertex_index(q, ix, j, i);
                if (v < low) low = v;
                if (v > high) high = v;
                indices[3*j+i] = v;
            }
        }
    }
    if (high >= q->bytes / q->stride) return false;
    if (low) for (unsigned i = 0; i < n; ++i) indices[i] -= low;
    *base = low * q->stride;
    *length = (high - low + 1) * q->stride;
    return true;
}

static bool rs8_mesh_submit(ND2 *d, const RS8Target *target, const RS8Transform *t)
{
    const RS8Packet *q = target->q;
    if (v2_unavailable || q->count < 4096 || q->style.shade != 2 || (q->fvf & 32)) return false;
    RS8Context c = {0};
    unsigned size;
    if (!rs8_input(d, q, q->stride, &size) || !rs8_camera(&c, t, q, NULL, NULL) ||
        c.z0 > c.z1) return false;
    RS8Queue *a = &rs8_queue;
    if (!a->mesh_bytes && !rs8_metal_mesh_map(&rs8_mesh_arena)) return false;
    unsigned words = q->count * 3;
    unsigned padded = (words * 4 + 15u) & ~15u;
    if (a->mesh_bytes > RS8_MESH_BYTES - padded - q->bytes ||
        a->region.faces >= 1024u * 1024) rs8_flush();
    unsigned offset = a->mesh_bytes;
    uint8_t *data = rs8_mesh_arena.bytes;
    uint32_t *indices = (uint32_t *)(data + offset);
    static uint8_t ix[RS8_MAX_INDICES];
    unsigned base, length;
    if ((size && !rs8_read(d, ix, q->indices, size)) ||
        !rs8_mesh_indices(q, size ? ix : NULL, indices, &base, &length) ||
        !rs8_copy_pages(d, data + offset + padded, q->vertices + base, length)) return false;
    RS8Packet copy = *q;
    if (!c.lit && !(q->fvf & 128)) copy.style.specular = 0;
    RS8Target r = *target;
    r.q = &copy;
    // The allocator may flush for a texture or mode change. Offsets
    // remain valid in this case: submission is synchronous and neither
    // the normal queue nor recovery writes to the staged mesh data.
    if (!rs8_enqueue(&r, NULL)) return false;
    unsigned i = a->materials - 1;
    a->mesh_bytes = offset + padded + ((length + 15u) & ~15u);
    rs8_mesh_uniforms_from(rs8_mesh_arena.uniforms + i, i, &c);
    rs8_mesh_draws[i] = (RS8MeshDraw){offset + padded, offset, words, q->style.cull,
        t->x, t->y, t->width, t->height, c.z0, c.z1};
    copy.image = a->map.materials[i].image;
    copy.bytes = length;
    copy.primitive = RS8_SINGLE;
    copy.start = 0;
    copy.vertices = copy.indices = 0;
    copy.index_stride = 6;
    rs8_mesh_backup[i] = (RS8MeshBackup){copy, *t};
    return true;
}

static bool rs8_mesh_recover(const RS8Queue *a, unsigned i)
{
    const RS8MeshBackup *saved = rs8_mesh_backup + i;
    const RS8MeshDraw *draw = rs8_mesh_draws + i;
    RS8Target target = {.q = &saved->packet, .view = {a->view[0]}, .ram = a->map.textures};
    RS8Context c = {0};
    if (!rs8_camera(&c, &saved->transform, target.q, NULL, NULL)) return false;
    const uint32_t *words = (const uint32_t *)(rs8_mesh_arena.bytes + draw->indices);
    // Recovery is rare. Bound the temporary storage even for the
    // maximum clipping expansion and process triangles in input order.
    enum { STEP = 8, CAPACITY = STEP * RS8_CLIP_MAX };
    uint16_t ix[3 * STEP];
    RS8Vertex vertices[3 * CAPACITY];
    RS8Span span = {.ctx = &c, .ix = (const uint8_t *)ix, .out = vertices,
                    .source = rs8_mesh_arena.bytes + draw->data, .capacity = CAPACITY};
    for (unsigned n = 0; n < target.q->count; n += STEP) {
        unsigned count = target.q->count - n;
        span.end = count < STEP ? count : STEP;
        for (unsigned k = 0; k < span.end * 3; ++k) ix[k] = (uint16_t)words[n * 3 + k];
        if (!rs8_project_span(&span, NULL)) return false;
        for (unsigned k = 0; k < span.written; ++k) rs8_triangle(&target, vertices + 3*k);
    }
    return true;
}

static void rs8_mesh_finish(RS8Queue *a)
{
    rs8_plane(a, false);
    if (rs8_metal_mesh_run(rs8_mesh_draws, a->materials)) {
        rs8_plane(a, true);
        ++rs8_stats.batches;
        rs8_stats.metal += a->region.faces;
        rs8_stats.indexed += a->region.faces;
        rs8_stats.object_draws += a->materials;
    } else {
        for (unsigned j = 0; j < a->materials; ++j)
            if (!rs8_mesh_recover(a, j)) ++rs8_stats.refused;
        ++rs8_stats.replays;
        rs8_stats.replayed += a->region.faces;
    }
}
