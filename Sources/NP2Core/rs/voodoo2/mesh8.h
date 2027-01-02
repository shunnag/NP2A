// Send object-space meshes to Metal without expanding every index to a
// transformed vertex on the emulation thread. Only host-owned snapshots
// survive a command. Keep a CPU fallback for a failed command buffer.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

typedef struct {
    RS8Packet packet;
    RS8Transform transform;
    RS8PointState point;
    RS8Second next, third;
} RS8MeshBackup;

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
        .normalize_normal = t->normalize,
        .specular_on = q->style.specular, .fog_mode = rs8_vertex_fog(q->style.fog) ? t->fog_mode : 0,
        .range_fog = !!t->range_fog, .legacy_profile = rs8_legacy_profile,
        .folded = c->folded, .sampled = c->sampled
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
    for (unsigned j = 0; j < 3; ++j) if (c->sampled & (1u << j)) {
        RS8MeshCoord *slot = &u->slot[j];
        slot->coord = c->tex_offset[j] / 4;
        slot->components = c->tex_size[j] / 4;
        slot->generate = c->generate[j];
        slot->transform = c->transform[j];
        if (slot->transform) memcpy(slot->texture, &c->texture[j], sizeof slot->texture);
    }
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

// Compact sparse ranges and wide spans in first-use order. Keep the
// staged vertex count within the existing transform and replay limits.
// Dense WORD draws can still reference vertex 65535 directly.
static bool rs8_mesh_snapshot(ND2 *d, uint8_t *dst, const RS8Packet *q, unsigned base,
                              unsigned *length, uint32_t *indices, uint16_t *remap)
{
    unsigned available = *length / q->stride, words = 3*q->count;
    if (available <= words && available <= RS8_MAX_VERTICES)
        return rs8_copy_vertices(d, dst, q, base, *length);
    unsigned first = base / q->stride, count = 0;
    memset(remap, 0xff, available * sizeof *remap);
    RS8Reader reader = {.d = d};
    for (unsigned i = 0; i < words; ++i) {
        unsigned index = indices[i];
        if (index >= available) return false;
        if (remap[index] == UINT16_MAX) {
            // Leave the sentinel unused. Larger sets take the regular
            // projection path, which retains full-width input indices.
            if (count == UINT16_MAX) return false;
            const uint8_t *src;
            uint8_t *out = dst + count*q->stride;
            if (!rs8_source(q, &reader, first + index, &src, out)) return false;
            if (src != out) memcpy(out, src, q->stride);
            remap[index] = (uint16_t)count++;
        }
        indices[i] = remap[index];
    }
    *length = count * q->stride;
    return true;
}

// For an indexed pixel program the cache already stores the clipped
// vertices for Z. Choose the coordinates that need their exact weights
// once per draw. Projected textures take the separate projected path.
static unsigned rs8_mesh_program_coords(const RS8PSState *ps)
{
    if (!ps) return 0;
    // Shader model 3 uses the projected path with a separate signature.
    if (ps->model20) return ps->model20 == 1 ? ps->program.coords & ((1u << RS8_PS20_COORDS) - 1) : 0;
    if (ps->program.phase14) return ps->program.coords & 63u;
    // A dependent read can use a source register with no texture bound.
    unsigned coords = ps->legacy_steps ? ps->program.coords & 15u : 0;
    // TEXKILL tests a signed interpolant even without a texture at
    // that stage. Native interpolation can flip its sign near zero.
    for (unsigned j = 0; j < ps->program.addressing; ++j) {
        const RS8PSInstruction *p = ps->program.inst + j;
        unsigned unit = (p->dst & 255u) - RS8_PS_T;
        if (p->op == 65 && unit < RS8_PS_SAMPLERS) coords |= 1u << unit;
    }
    for (unsigned j = 0; j < 4; ++j) {
        if (!(ps->program.samples & (1u << j))) continue;
        const RS8PSMap *map = ps->map + j;
        if (!map->depth && map->face[0].levels > 1 && (map->stage.mip & 3u) == 2)
            coords |= 1u << j;
    }
    return coords;
}

// Both vertex paths use the same checked index range and immutable
// snapshot. The programmable path fetches only declared DWORD fields.
static bool rs8_mesh_batch(ND2 *d, const RS8Target *target, const RS8Transform *t,
                           const RS8VSBinding *binding, const RS8PSState *ps,
                           const RS8Second *next, const RS8Second *third)
{
    const RS8Packet *q = target->q;
    if (q->width > 1024 || q->height > RS8_ROWS) return false;
    if (v2_unavailable || q->style.shade == 1 || q->style.fog == RS8_FOG_FACTOR) return false;
    // Adjacent faces can require different coordinates at the same
    // index. Keep Metal rasterization and expand their corners first.
    if (ps ? rs8_wrap_inputs(ps) :
        rs8_wrap_layers(q, next ? &next->layer : NULL, third ? &third->layer : NULL)) return false;
    bool ps14 = ps && ps->program.phase14;
    bool ps20 = ps && ps->model20;
    // One vertex path for multipass materials, even when the pixel
    // shader version or number of fixed texture stages changes.
    // Texture projection needs the full coordinate and both neighbours
    // through the divide. Use the projected Metal path for these faces.
    // Coarse mip selection also requires all three projected corners.
    if (ps && (!binding || ps->projection || rs8_mip_extent(ps->map[0].sampling))) return false;
    RS8Context c = {0};
    RS8VS vs;
    unsigned size, extra = binding ? sizeof vs : 0;
    if (!rs8_input(d, q, q->stride, &size)) return false;
    if (binding) {
        if (q->count < 64 || q->stride % 4 || !rs8_viewport(&c, t, q)) return false;
        memset(&vs, 0, sizeof vs);
        if (!rs8_vs_open(d, binding, q->stride, &vs, NULL)) return false;
        for (unsigned j = 0; j < vs.inputs; ++j)
            if (vs.input[j].offset % 4) return false;
    } else {
        // Multipass materials can change the texture count while reusing
        // geometry and depth. Snapping screen coordinates on just one
        // pass breaks both EQUAL and LESSEQUAL. Use one threshold.
        if (q->count < 192u || (q->fvf & 32) || !rs8_camera(&c, t, q, next, third)) return false;
    }
    if (c.z0 > c.z1) return false;
    RS8Queue *a = &rs8_queue;
    if (!a->mesh_bytes && !rs8_metal_mesh_map(&rs8_mesh_arena)) return false;
    if (binding && !rs8_mesh_arena.programs) return false;
    // Legacy sampling and colour at the pixel centre on shifted passes
    // need projected corners. Without the cache, project these faces
    // first and use the ordinary triangle queue.
    // The legacy transform rounds vertex Z before interpolation.
    // The native rasterizer cannot recover that plane. With slope
    // bias, project first and let the normal triangle path apply it.
    bool rounded_z = c.folded && q->style.z == 1;
    if (rounded_z && target->output.slope) return false;
    bool needs_cache = rounded_z || (!ps && rs8_fixed_sampling(target));
    if (!needs_cache && !ps20 && target->aa && !(target->aa & RS8_AA_CENTER)) {
        if (binding) {
            for (unsigned i = 0; i < vs.count; ++i) {
                unsigned out = vs.instruction[i].result;
                if (out == RS8_VS_COLOR || out == RS8_VS_COLOR + 1 || (out == RS8_VS_FOG && q->style.fog == 1)) {
                    needs_cache = true;
                    break;
                }
            }
        } else needs_cache = c.lit || (q->fvf & (64 | 128)) || rs8_vertex_fog(q->style.fog);
    }
    if (needs_cache && !rs8_mesh_arena.cache_available) return false;
    if ((ps14 && !rs8_mesh_arena.ps14) || (ps20 && !rs8_mesh_arena.ps20)) return false;
    unsigned words = q->count * 3;
    unsigned padded = (words * 4 + 15u) & ~15u;
    _Static_assert(RS8_MAX_PRIMITIVES * 12u + RS8_MAX_VERTICES * RS8_MAX_STRIDE +
                   sizeof(RS8VS) + 30 <= RS8_MESH_BYTES, "one indexed draw");
    // A full transform cache must not change the depth plane used
    // for every draw already in the queue. Bound the packed input
    // before staging, then charge only the span actually retained.
    _Static_assert(RS8_MAX_VERTICES * RS8_ALPHA_PROGRAM_SLOTS <= RS8_ALPHA_LIMIT, "one transform");
    unsigned slots = ps ? RS8_ALPHA_PROGRAM_SLOTS : 1;
    unsigned bound = q->bytes / q->stride;
    if (bound > RS8_MAX_VERTICES) bound = RS8_MAX_VERTICES;
    unsigned reserve = (bound * q->stride + 15u) & ~15u;
    if (bound > words) bound = words;
    if (a->mesh_bytes > RS8_MESH_BYTES - padded - extra - reserve ||
        a->mesh_slots > RS8_ALPHA_LIMIT - slots * bound ||
        a->mesh_primitives >= 1024u * 1024) rs8_flush();
    unsigned offset = a->mesh_bytes;
    uint8_t *data = rs8_mesh_arena.bytes;
    uint32_t *indices = (uint32_t *)(data + offset);
    // Once every index has been validated we can reuse its input space.
    static union { uint8_t raw[RS8_MAX_INDICES]; uint16_t remap[RS8_INDEX32_VERTICES]; } ix;
    unsigned base, length;
    if ((size && !rs8_read(d, ix.raw, q->indices, size)) ||
        !rs8_mesh_indices(q, size ? ix.raw : NULL, indices, &base, &length) ||
        !rs8_mesh_snapshot(d, data + offset + padded, q, base, &length, indices, ix.remap)) return false;
    RS8Packet copy = *q;
    if (!binding && !c.lit && !(q->fvf & 128)) copy.style.specular = 0;
    RS8Target r = *target;
    r.q = &copy;
    // The allocator may flush for a texture or mode change. Offsets
    // remain valid in this case: submission is synchronous and neither
    // the normal queue nor recovery writes to the staged mesh data.
    if (!(ps ? rs8_ps_enqueue(&r, ps, NULL) : rs8_enqueue(&r, NULL))) return false;
    unsigned i = a->materials - 1;
    a->mesh_bytes = offset + padded + ((length + 15u) & ~15u);
    a->mesh_slots += slots * (length / q->stride);
    RS8MeshState *u = rs8_mesh_arena.uniforms + i;
    rs8_mesh_draws[i] = (RS8MeshDraw){offset + padded, offset, words, q->style.cull,
        t->x, t->y, t->width, t->height, c.z0, c.z1, 0, ps14, ps20, needs_cache, length / q->stride, r.scissor};
    if (binding) {
        *u = (RS8MeshState){.stride = q->stride / 4, .material = i,
                           .wide = q->version == RS8_VERSION_XRGB, .fog_mode = q->style.fog == 1};
        u->legacy_profile = rs8_legacy_profile;
        u->sampled = rs8_mesh_program_coords(ps);
        rs8_mesh_draws[i].program = a->mesh_bytes + 1;
        memcpy(data + a->mesh_bytes, &vs, sizeof vs);
        a->mesh_bytes += extra;
    } else rs8_mesh_uniforms_from(u, i, &c);
    // Triangles use the viewport centre, signed scale and inverse scale
    // for coverage. Points have a separate, expanded viewport below.
    float sx = .5f * t->width, sy = -.5f * t->height;
    u->viewport = (MeshVec){t->x + sx, t->y - sy, sx, sy};
    u->guard = (MeshVec){1.f / sx, 1.f / sy, c.z0, c.z1};
    u->raster.grid = rs8_raster_grid(rs8_four_bit_grid);
    copy.image = a->map.materials[i].image;
    copy.bytes = length;
    copy.primitive = RS8_SINGLE;
    copy.start = 0;
    copy.vertices = copy.indices = 0;
    copy.index_stride = 6;
    RS8MeshBackup *saved = rs8_mesh_backup + i;
    *saved = (RS8MeshBackup){.packet = copy, .transform = *t};
    // Keep the coordinate selectors and transforms with the immutable
    // images. Recovery cannot consult the guest packet or stale offsets.
    if (next) {
        saved->next = *next;
        saved->next.layer = a->map.materials[i].next;
    }
    if (third) {
        saved->third = *third;
        saved->third.layer = a->map.materials[i].third;
    }
    return true;
}

static bool rs8_mesh_program(ND2 *d, const RS8Target *target, const RS8Transform *t,
                             const RS8VSBinding *binding, const RS8PSState *ps)
{
    return rs8_mesh_batch(d, target, t, binding, ps, NULL, NULL);
}

static bool rs8_mesh_triangles(ND2 *d, const RS8Target *target, const RS8Transform *t,
                              const RS8VSBinding *binding)
{
    return rs8_mesh_program(d, target, t, binding, NULL);
}

// The GPU receives raw XYZ point lists, never expanded triangles.
// Validate the immutable screen-space stream before enqueueing anything.
// Keep the ordinary decoder for discarded/invalid vertices and for large
// ranges where the exact clipped area is needed to decide the CPU budget.
static bool rs8_screen_points(const RS8Packet *q, const uint8_t *source, float size, float lo, float hi)
{
    unsigned budget = RS8_AREA_LIMIT;
    for (unsigned i = 0; i < q->count; ++i, source += q->stride) {
        RS8Vertex v;
        bool discard = false;
        if (!rs8_screen_position(&v, source, &discard, false) || discard) return false;
        if (q->fvf & 32) memcpy(&size, source + 16, 4);
        if (!isfinite(size)) return false;
        unsigned span = (unsigned)fminf(hi, fmaxf(lo, size)) + 3;
        unsigned cost = 2 * span * span;
        if (cost > budget) return false;
        budget -= cost;
    }
    return true;
}

// Copy only the referenced run. Input coordinates and colors are live
// until this call returns and must not be read from a worker later.
static bool rs8_mesh_points(ND2 *d, const RS8Target *target)
{
    const RS8Packet *q = target->q;
    RS8PointDraw call;
    if (q->width > 1024 || q->height > RS8_ROWS) return false;
    if (v2_unavailable || q->count < 256 || q->style.fog == RS8_FOG_FACTOR || !d->gpu || !d->page ||
        !rs8_point_range(q) || !nd2_request(d, &call, sizeof call)) return false;
    RS8Context c = {0};
    const RS8Transform *t = &call.shader.vertex.triple.env.dual.model.tl;
    const RS8PointState *p = &call.state;
    RS8Packet copy = *q;
    bool screen = q->op == RS8_DRAW;
    if (screen) {
        // XYZRHW positions already include the viewport transform.
        // Generated sprite UVs do not use the optional texture sets.
        unsigned offset[9];
        if (!p->sprite || q->style.fog ||
            (q->fvf & (RS8_FVF_FOG | RS8_FVF_DIFFUSE4 | RS8_FVF_SPECULAR4)) ||
            !rs8_screen_offsets(q, offset) || !rs8_viewport(&c, t, &copy) || c.z0 > c.z1) return false;
        copy.style.cull = 1;
    } else {
        if (p->sprite) copy.image = (RS8Image){0};
        if (!rs8_camera(&c, t, &copy, NULL, NULL) || c.z0 > c.z1) return false;
        copy.image = q->image;
    }
    if (!c.lit && !(q->fvf & 128)) copy.style.specular = 0;
    float size = rs8_float(p->size), lo = rs8_float(p->minimum), hi = rs8_float(p->maximum);
    float a = rs8_float(p->a), b = rs8_float(p->b), k = rs8_float(p->c);
    if (!isfinite(size) || !(lo >= 0 && hi >= 0) || !isfinite(lo + hi) ||
        (!screen && p->scale && (!(a >= 0 && b >= 0 && k >= 0) || !isfinite(a+b+k)))) return false;
    hi = fminf(hi, RS8_MAX_POINT_SIZE);
    lo = fminf(hi, lo);
    RS8Queue *queue = &rs8_queue;
    if ((!queue->mesh_bytes && !rs8_metal_mesh_map(&rs8_mesh_arena)) || !rs8_mesh_arena.points) return false;
    unsigned length = q->count * q->stride, padded = (length + 15u) & ~15u;
    if (queue->mesh_bytes > RS8_MESH_BYTES - padded || queue->mesh_primitives >= 1024u * 1024)
        rs8_flush();
    unsigned offset = queue->mesh_bytes;
    if (!rs8_copy_vertices(d, rs8_mesh_arena.bytes + offset, q, q->start * q->stride, length))
        return false;
    if (screen && !rs8_screen_points(q, rs8_mesh_arena.bytes + offset, size, lo, hi)) return false;
    RS8Target r = *target;
    r.q = &copy;
    if (!rs8_enqueue(&r, NULL)) return false;
    unsigned i = queue->materials - 1;
    queue->mesh_bytes = offset + padded;
    RS8MeshState *u = rs8_mesh_arena.uniforms + i;
    if (screen) {
        *u = (RS8MeshState){.stride = q->stride / 4, .fvf = q->fvf, .material = i,
                           .wide = q->version == RS8_VERSION_XRGB};
    } else rs8_mesh_uniforms_from(u, i, &c);
    u->raster.point = (MeshVec){size, lo, hi, !!p->sprite};
    u->attenuation = (MeshVec){a, b, k, p->scale ? (float)t->height : 0.f};
    u->viewport = (MeshVec){t->x + .5f, t->y + .5f, t->width * .5f, t->height * .5f};
    // Map the chosen pixel range back through the padded viewport.
    u->guard = (MeshVec){2.f / (t->width + 256.f), -2.f / (t->height + 256.f), c.z0, c.z1};
    rs8_mesh_draws[i] = (RS8MeshDraw){offset, UINT32_MAX, q->count, 1,
        t->x, t->y, t->width, t->height, c.z0, c.z1, 0, false, false, false, q->count, r.scissor};
    copy.image = queue->map.materials[i].image;
    copy.bytes = length;
    copy.start = 0;
    copy.vertices = 1; // nonzero range tag, recovery uses only host bytes
    rs8_mesh_backup[i] = (RS8MeshBackup){.packet = copy, .transform = *t, .point = *p};
    return true;
}

static bool rs8_recover_points(RS8Target *r, const RS8MeshBackup *saved, const uint8_t *source)
{
    RS8PointDraw call = {.state = saved->point};
    call.shader.vertex.triple.env.dual.model.tl = saved->transform;
    RS8Packet q = saved->packet;
    r->q = &q;
    // Bound the temporary vertices independently of the total point count.
    for (unsigned first = 0; first < saved->packet.count; first += 1024) {
        q.start = first;
        q.count = saved->packet.count - first;
        if (q.count > 1024) q.count = 1024;
        RS8PSBatch batch = {.budget = RS8_AREA_LIMIT};
        if (!rs8_point_source(NULL, &q, &batch, NULL, false, false, false, &call, source)) {
            free(batch.position);
            return false;
        }
        r->sprite = batch.sprite;
        for (unsigned k = 0; k < batch.visible; ++k) rs8_triangle(r, batch.position + 3*k);
        free(batch.position);
    }
    return true;
}

static bool rs8_mesh_recover_pixel(RS8Target *target, const RS8Transform *t,
                                   const RS8MeshDraw *draw, const RS8VS *vs, const RS8PSState *ps)
{
    RS8PSDraw call = {0};
    call.vertex.triple.env.dual.model.tl = *t;
    call.vertex.binding.program = 1; // replay selects the host program
    RS8Packet q = *target->q;
    const unsigned total = q.count;
    target->q = &q;
    RS8PSReplay saved = {vs, (const uint32_t *)(rs8_mesh_arena.bytes + draw->indices),
                         rs8_mesh_arena.bytes + draw->data};
    RS8PSBatch batch = {0};
    bool ok = true;
    for (unsigned i = 0; i < total; i += q.count) {
        q.count = total - i < 256 ? total - i : 256;
        batch.budget = RS8_AREA_LIMIT;
        batch.visible = 0;
        batch.colors.used = 0;
        if (!rs8_ps_geometry(NULL, &q, &call, ps, &batch, &saved)) {
            ok = false;
            break;
        }
        for (unsigned j = 0, next = 0; j < batch.visible; ++j) {
            target->colors = rs8_face_colors(&batch.colors, &next, j);
            rs8_raster(target, batch.position + 3*j, ps, batch.face + j);
        }
        saved.indices += q.count * 3;
    }
    target->colors = NULL;
    free(batch.colors.data);
    free(batch.position);
    free(batch.face);
    return ok;
}

static bool rs8_mesh_recover(const RS8Queue *a, unsigned i)
{
    const RS8MeshBackup *saved = rs8_mesh_backup + i;
    // The original sample plane is already selected. Preserve both
    // the coverage offset and the interpolation location for replay.
    unsigned pass = rs8_region_pass(&a->region);
    const RS8MeshDraw *draw = rs8_mesh_draws + i;
    RS8Target target = {.q = &saved->packet, .view = {a->view[0]}, .ram = a->map.textures,
                        .pass = pass, .offset = rs8_offset(pass),
                        .scissor = draw->scissor, .output = a->map.materials[i].output,
                        .depth = a->map.materials[i].depth};
    if (target.q->style.fog & RS8_FOG_PIXEL) target.pixel_fog = a->map.materials[i].pixel_fog;
    RS8Context c = {0};
    if (draw->indices == UINT32_MAX)
        return rs8_recover_points(&target, saved, rs8_mesh_arena.bytes + draw->data);
    if (!rs8_limit_viewport(&target, &saved->transform)) return true;
    if (draw->program) {
        const RS8Material *m = a->map.materials + i;
        target.next = m->next;
        target.third = m->third;
        memcpy(target.bump, m->bump, sizeof m->bump);
        if (!rs8_viewport(&c, &saved->transform, target.q)) return false;
        c.program = (const RS8VS *)(rs8_mesh_arena.bytes + (draw->program - 1));
        if (m->program) {
            const RS8PSState *ps = (const RS8PSState *)(target.ram + (m->program - 1));
            return rs8_mesh_recover_pixel(&target, &saved->transform, draw, c.program, ps);
        }
        c.sampled = target.q->image.levels || target.next.image.levels || target.third.image.levels;
    } else {
        const RS8Material *m = a->map.materials + i;
        target.next = m->next;
        target.third = m->third;
        memcpy(target.bump, m->bump, sizeof m->bump);
        const RS8Second *next = rs8_active(&target.next.image) ? &saved->next : NULL;
        const RS8Second *third = rs8_active(&target.third.image) ? &saved->third : NULL;
        if (!rs8_camera(&c, &saved->transform, target.q, next, third)) return false;
    }
    const uint32_t *words = (const uint32_t *)(rs8_mesh_arena.bytes + draw->indices);
    // Recovery is rare. Bound the temporary storage even for the
    // maximum clipping expansion and process triangles in input order.
    enum { STEP = 8, CAPACITY = STEP * RS8_CLIP_MAX };
    uint16_t ix[3 * STEP];
    RS8ClipColors colors[CAPACITY];
    RS8ClipBatch clipped = {.data = colors, .capacity = CAPACITY, .fixed = true};
    RS8Vertex vertices[3 * CAPACITY];
    uint16_t origins[CAPACITY];
    bool pregrid = rs8_four_bit_grid && rs8_mip_extent(a->map.materials[i].fixed_sampling);
    RS8Span span = {.ctx = &c, .ix = (const uint8_t *)ix, .out = vertices,
                    .origins = pregrid ? origins : NULL,
                    .source = rs8_mesh_arena.bytes + draw->data, .capacity = CAPACITY};
    for (unsigned n = 0; n < target.q->count; n += STEP) {
        unsigned count = target.q->count - n;
        span.end = count < STEP ? count : STEP;
        for (unsigned k = 0; k < span.end * 3; ++k) ix[k] = (uint16_t)words[n * 3 + k];
        span.clipped = &clipped;
        clipped.used = 0;
        if (!rs8_project_span(&span, NULL)) return false;
        for (unsigned k = 0, j = 0; k < span.written; ++k) {
            target.colors = rs8_face_colors(&clipped, &j, k);
            target.origins = pregrid ? origins + k : NULL;
            rs8_triangle(&target, vertices + 3*k);
        }
    }
    return true;
}

static void rs8_mesh_result(RS8Queue *a, bool ok)
{
    if (ok) {
        rs8_plane(a, true);
        ++rs8_stats.batches;
        rs8_stats.metal += a->region.faces + a->mesh_primitives;
        for (unsigned i = 0; i < a->materials; ++i) {
            const RS8MeshDraw *draw = &rs8_mesh_draws[i];
            if (!draw->count) continue;
            ++rs8_stats.object_draws;
            if (draw->indices == UINT32_MAX) rs8_stats.points += draw->count;
            else rs8_stats.indexed += draw->count / 3;
        }
    } else {
        for (unsigned j = 0; j < a->materials; ++j) {
            if (rs8_mesh_draws[j].count) {
                if (!rs8_mesh_recover(a, j)) ++rs8_stats.refused;
            } else {
                unsigned end = j+1 == a->materials ? a->region.faces : a->map.materials[j+1].first;
                rs8_replay(a, a->map.materials[j].first, end, NULL);
            }
        }
        ++rs8_stats.replays;
        rs8_stats.replayed += a->region.faces + a->mesh_primitives;
    }
}
