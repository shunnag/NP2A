// Reuse the shared color/depth texture, materials and samplers. One
// render pass for both expanded and object-space geometry. The guest's
// vertex and index allocations may already be gone at submission time.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static id<MTLRenderPipelineState> rs8_mesh_pipeline, rs8_point_pipeline, rs8_vs_pipeline;
// The default pipelines accept every texture and program. Additional
// variants only remove stages proven inactive in this draw's snapshot.
enum { RS8_SINGLE_IMAGE = 6, RS8_DIFFUSE_ONLY, RS8_FIXED_VS,
       RS8_ONLY_DXT1, RS8_ONLY_ARGB, RS8_DXT1_ARGB, RS8_ARGB_TINT,
       RS8_INDEXED_PS14 = RS8_DIRECT_DXT5 + 1, RS8_INDEXED_PS20 = RS8_PIXEL20 + 1, RS8_OBJECT_KINDS,
       RS8_CACHED_PROGRAM = 32 };
_Static_assert(RS8_DIFFUSE_ONLY == 7 && RS8_ONLY_DXT1 == 9 && RS8_ONLY_ARGB == 10 && RS8_DXT1_ARGB == 11 &&
               RS8_ARGB_TINT == 12 && RS8_DIRECT_DXT5 == 13 && RS8_INDEXED_PS14 == 14 &&
               RS8_INDEXED_PS20 == 16 && RS8_OBJECT_KINDS <= RS8_CACHED_PROGRAM,
               "Metal object texture variants");
#ifdef RS8_VERIFY
static unsigned rs8_format_mask, rs8_direct_hits[2];
unsigned rs8_metal_direct(bool object) { return rs8_direct_hits[object]; }
unsigned rs8_metal_formats(void) { return rs8_format_mask; }
void rs8_metal_clear_formats(void) { rs8_format_mask = 0; }
#endif
static id<MTLRenderPipelineState> rs8_object_alt[2][RS8_OBJECT_KINDS];
static id<MTLRenderPipelineState> rs8_point_argb, rs8_point_tint;
static id<MTLBuffer> rs8_mesh_data, rs8_mesh_uniforms;

static id<MTLRenderPipelineState> rs8_object_compile(id<MTLLibrary> lib, NSString *vert, NSString *entry,
                                                    unsigned kind, MTLFunctionConstantValues *vs)
{
    MTLFunctionConstantValues *values = [[MTLFunctionConstantValues alloc] init];
    [values setConstantValue:&kind type:MTLDataTypeUInt atIndex:0];
    NSError *error = nil;
    id<MTLRenderPipelineState> result = nil;
    id<MTLFunction> vertex = vs ? [lib newFunctionWithName:vert constantValues:vs error:&error] :
                                  [lib newFunctionWithName:vert];
    id<MTLFunction> fragment = [lib newFunctionWithName:entry constantValues:values error:&error];
    if (vertex && fragment) {
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = vertex;
        d.fragmentFunction = fragment;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRG32Uint;
        result = [lib.device newRenderPipelineStateWithDescriptor:d error:&error];
        DROP(d);
    }
#ifdef RS8_VERIFY
    if (!result && error) fprintf(stderr, "RS-GPU indexed: %s\n", error.localizedDescription.UTF8String);
#endif
    DROP(vertex);
    DROP(fragment);
    DROP(values);
    return result;
}

static id<MTLRenderPipelineState> rs8_object_pipeline(id<MTLLibrary> lib, NSString *vert, NSString *entry,
                                                     unsigned kind)
{
    return rs8_object_compile(lib, vert, entry, kind, nil);
}

#include "special_metal8.h"
#include "mesh_alpha_metal8.h"

static void rs8_build_mesh(id<MTLLibrary> lib)
{
    static const unsigned variants[] = {
        RS8_INDEXED_PS20, RS8_INDEXED_PS14, RS8_EXTENDED, RS8_BASE, RS8_SINGLE_IMAGE, RS8_DIFFUSE_ONLY,
        RS8_FIXED_VS, RS8_ONLY_DXT1, RS8_ONLY_ARGB, RS8_DXT1_ARGB, RS8_ARGB_TINT, RS8_DIRECT_DXT5
    };
    static const unsigned points[] = {RS8_EXTENDED, RS8_ONLY_ARGB, RS8_ARGB_TINT};
    enum { PerType = sizeof variants / sizeof variants[0], Points = sizeof points / sizeof points[0] };
    // Keep the same worker limit for all pipelines. In particular, no
    // worker has to compile the whole transform cache serially.
    unsigned cached = lib.device.supportsShaderBarycentricCoordinates &&
                      [lib.functionNames containsObject:@"rs8AlphaVertex"] ? RS8_CACHE_JOBS : 0;
    rs8_build_batch(lib, cached + Points + 2 * PerType, ^(unsigned job) {
        if (job < cached) {
            rs8_alpha_open(lib, job);
        } else if (job < cached + Points) {
            unsigned k = points[job - cached];
            id<MTLRenderPipelineState> pipeline = rs8_object_pipeline(lib, @"rs8PointVertex", @"rs8PointFragment", k);
            if (k == RS8_EXTENDED) rs8_point_pipeline = pipeline;
            else if (k == RS8_ONLY_ARGB) rs8_point_argb = pipeline;
            else rs8_point_tint = pipeline;
        } else {
            unsigned n = job - cached - Points;
            unsigned p = n < PerType, k = variants[n % PerType];
            if (!p && (k == RS8_FIXED_VS || k == RS8_DIRECT_DXT5 ||
                       k == RS8_INDEXED_PS14 || k == RS8_INDEXED_PS20)) return;
            id<MTLRenderPipelineState> pipeline =
                rs8_object_pipeline(lib, p ? @"rs8VSVertex" : @"rs8MeshVertex",
                                    p ? @"rs8VSFragment" : @"rs8MeshFragment", k);
            if (k != RS8_EXTENDED) rs8_object_alt[p][k] = pipeline;
            else if (p) rs8_vs_pipeline = pipeline;
            else rs8_mesh_pipeline = pipeline;
        }
    });
    if (rs8_vs_pipeline && !rs8_cancelled()) rs8_special_open(lib);
}

// Format checks cover all live stages, including the third when
// the second stage computes texture coordinates. The shader's active
// and filter tests still apply to each individual image and mip.
static unsigned rs8_formats(const RS8Material *m)
{
    const RS8Image *im[] = {&m->image, &m->next.image, &m->third.image};
    unsigned mask = 0;
    for (unsigned i = 0; i < 3; ++i) {
        if (!rs8_active(im[i])) continue;
        if (im[i]->format == RS8_DXT1) mask |= 1;
        else if (im[i]->format == RS8_8888) mask |= 2;
        else return 0;
    }
    return mask == 1 ? RS8_ONLY_DXT1 : mask == 2 ? RS8_ONLY_ARGB : mask ? RS8_DXT1_ARGB : 0;
}

// Stage zero starts with CURRENT == DIFFUSE. Only the plain argument
// encodings are interchangeable. Reject complement/alpha replication,
// color-only stages, additional samplers and pixel programs.
static bool rs8_argb_tint(const RS8Material *m)
{
    const RS8Stage *s = &m->style.stage;
    return !m->program && m->image.levels && m->image.format == RS8_8888 &&
           !rs8_active(&m->next.image) && !rs8_active(&m->third.image) &&
           s->u == 1 && s->v == 1 && s->min == 2 && s->mag == 2 && s->mip == 2 &&
           s->color == 4 && s->color1 == 2 && s->color2 <= 1 && s->alpha1 == 2 &&
           (s->alpha == 2 || (s->alpha == 4 && s->alpha2 <= 1));
}

#ifdef RS8_VERIFY
bool rs8_metal_tint(const RS8Material *m) { return rs8_argb_tint(m); }
#endif

static id<MTLRenderPipelineState> rs8_cached_pipeline(const RS8Material *m, bool vs)
{
    if (m->program) {
#ifdef RS8_VERIFY
        ++rs8_direct_hits[1];
#endif
        return rs8_alpha_dxt5;
    }
    // With every stage inactive the fixed transform supplies zero UVs.
    // A constant-only stage can still change the colour without an image.
    if (rs8_alpha_diffuse && !vs && !rs8_active(&m->image) &&
        !rs8_active(&m->next.image) && !rs8_active(&m->third.image)) {
#ifdef RS8_VERIFY
        ++rs8_alpha_diffuse_hits;
#endif
        return rs8_alpha_diffuse;
    }
    if (rs8_alpha_tint && rs8_argb_tint(m)) {
#ifdef RS8_VERIFY
        rs8_format_mask |= vs ? 32 : 64;
#endif
        return rs8_alpha_tint;
    }
    unsigned kind = rs8_formats(m);
    if (kind && rs8_alpha_format[kind - RS8_ONLY_DXT1]) {
#ifdef RS8_VERIFY
        rs8_format_mask |= 1u << (kind - RS8_ONLY_DXT1);
#endif
        return rs8_alpha_format[kind - RS8_ONLY_DXT1];
    }
    return rs8_alpha_render;
}

static id<MTLRenderPipelineState> rs8_point_select(const RS8Material *m)
{
    if (rs8_point_tint && rs8_argb_tint(m)) {
#ifdef RS8_VERIFY
        rs8_format_mask |= 16;
#endif
        return rs8_point_tint;
    }
    if (!rs8_point_argb || m->program || rs8_formats(m) != RS8_ONLY_ARGB)
        return rs8_point_pipeline;
#ifdef RS8_VERIFY
    rs8_format_mask |= 8;
#endif
    return rs8_point_argb;
}

static id<MTLRenderPipelineState> rs8_object_select(const RS8Material *m, const RS8MeshDraw *draw)
{
    unsigned program = draw->program;
    bool vs = program != 0;
    id<MTLRenderPipelineState> full = vs ? rs8_vs_pipeline : rs8_mesh_pipeline;
    if (m->program && !vs) return full;
    unsigned k, format;
    if (draw->ps20) k = RS8_INDEXED_PS20;
    else if (draw->ps14) k = RS8_INDEXED_PS14;
    else if (m->program && m->direct_dxt5 && rs8_object_alt[vs][RS8_DIRECT_DXT5]) {
        k = RS8_DIRECT_DXT5;
#ifdef RS8_VERIFY
        ++rs8_direct_hits[1];
#endif
    } else if (m->program) k = RS8_EXTENDED;
    else if (!rs8_active(&m->image) || m->style.stage.color == 1) k = RS8_DIFFUSE_ONLY;
    else if (rs8_object_alt[vs][RS8_ARGB_TINT] && rs8_argb_tint(m)) {
        k = RS8_ARGB_TINT;
#ifdef RS8_VERIFY
        rs8_format_mask |= vs ? 32 : 64;
#endif
    } else if ((format = rs8_formats(m)) && rs8_object_alt[vs][format]) {
        k = format;
#ifdef RS8_VERIFY
        rs8_format_mask |= 1u << (format - RS8_ONLY_DXT1);
#endif
    } else if (!rs8_active(&m->next.image)) {
        bool levels = m->image.levels > 1 && (m->style.stage.mip & 3u) > 1;
        k = levels || rs8_extended_format(m->image.format) ? RS8_SINGLE_IMAGE : RS8_BASE;
    } else if (vs) k = RS8_FIXED_VS;
    else return full;
    if (vs) {
        id<MTLRenderPipelineState> fast = rs8_special_pipeline(program - 1, k);
        if (fast) return fast;
    }
    return rs8_object_alt[vs][k] ? rs8_object_alt[vs][k] : full;
}

bool rs8_metal_mesh_map(RS8MeshArena *a)
{
    @autoreleasepool {
        RS8Workspace map;
        // The first successful map only guarantees common projected draws.
        if (!rs8_metal_map(&map) || !rs8_target_image || !rs8_build_done() ||
            rs8_metal_specializing() || !rs8_mesh_pipeline) return false;
        if (!rs8_mesh_data)
            rs8_mesh_data = [queue.device newBufferWithLength:RS8_MESH_BYTES options:MTLResourceStorageModeShared];
        if (!rs8_mesh_uniforms)
            rs8_mesh_uniforms = [queue.device newBufferWithLength:RS8_MATERIALS * sizeof(RS8MeshState)
                                                         options:MTLResourceStorageModeShared];
        if (!rs8_mesh_data || !rs8_mesh_uniforms) return false;
        *a = (RS8MeshArena){rs8_mesh_data.contents, rs8_mesh_uniforms.contents,
                            rs8_point_pipeline != nil, rs8_vs_pipeline != nil,
                            rs8_object_alt[1][RS8_INDEXED_PS14] != nil,
                            rs8_object_alt[1][RS8_INDEXED_PS20] != nil, rs8_alpha_render != nil};
        return true;
    }
}

static unsigned rs8_variant(const RS8Region *);
static unsigned rs8_material_pipeline(const RS8Material *, unsigned, const RS8Region *);

static bool rs8_encode_mesh(const RS8MeshDraw *draw, unsigned count, const RS8Region *r, bool defer)
{
    @autoreleasepool {
        if (!count || count > RS8_MATERIALS || !rs8_build_done() || !rs8_mesh_pipeline ||
            !rs8_mesh_data || !rs8_mesh_uniforms || !rs8_target_image) return false;
        if (r->left || r->top || r->tiled || r->cards != 1 ||
            (r->faces && !rs8_metal_triangles(r))) return false;
        const RS8Material *materials = rs8_buffers[1].contents;
        unsigned kind = rs8_variant(r);
        uint64_t start = rs8_clock();
        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = rs8_target_image;
        pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLCommandBuffer> command = [queue commandBuffer];
        unsigned offsets[RS8_MATERIALS] = {0};
        bool cached = rs8_prepare_alpha(command, draw, count, materials, offsets);
        // Replay if a required cached transform could not be allocated.
        // A native draw here could change edge colours, mip levels or depth.
        for (unsigned i = 0; i < count; ++i)
            if (draw[i].count && draw[i].needs_cache && !(cached && offsets[i])) return false;
        bool cuts = cached && rs8_prepare_cuts(command, draw, count, materials, offsets);
        id<MTLRenderCommandEncoder> e = [command renderCommandEncoderWithDescriptor:pass];
        if (!e) return false;
        bool object = false;
        // The viewport shift locates coverage. Interpolate textures
        // at the original pixel centre, including sprite coordinates.
        RS8Offset offset = rs8_offset(rs8_region_pass(r));
        float shift[2] = {offset.x / 256.f, offset.y / 256.f};
        [e setFragmentBytes:shift length:sizeof shift atIndex:7];
        [e setVertexBytes:shift length:sizeof shift atIndex:7];
        if (cached) {
            [e setFragmentBuffer:rs8_alpha_vertices offset:0 atIndex:4];
            [e setFragmentBuffer:rs8_mesh_data offset:0 atIndex:5];
            [e setFragmentBuffer:rs8_mesh_uniforms offset:0 atIndex:8];
            if (cuts) [e setFragmentBuffer:rs8_cut_buffer offset:0 atIndex:9];
            else {
                unsigned empty = 0;
                [e setFragmentBytes:&empty length:sizeof empty atIndex:9];
            }
        }
        [e setFragmentBuffer:rs8_buffers[0] offset:0 atIndex:0];
        [e setFragmentBytes:r length:sizeof *r atIndex:6];
        [e setVertexBuffer:rs8_mesh_uniforms offset:0 atIndex:1];
        [e setFragmentBuffer:rs8_buffers[1] offset:0 atIndex:1];
        [e setFragmentBuffer:rs8_buffers[2] offset:0 atIndex:2];
        // Mixed batches also call rs8Fragment for projected faces.
        // Reserve a distinct slot from the cached vertices at index 4.
        [e setFragmentBuffer:rs8_buffers[4] offset:0 atIndex:10];
        // Projected faces may index different materials in a single
        // draw. Indexed meshes and point draws share one fixed record
        // across all fragments. Keep the original base bound at slot 1.
        _Static_assert(sizeof(RS8Material) % 4 == 0, "Apple GPU constant offset");
        [e setFragmentBuffer:rs8_buffers[1] offset:0 atIndex:3];
        [e setFrontFacingWinding:MTLWindingClockwise];
        // A guard-band cut can reverse the winding of a near-degenerate
        // triangle on the subpixel grid. Metal may drop it for *both*
        // cull modes. Use front_facing on the clipped triangle, before
        // any fragment changes colour, depth or stencil.
        [e setCullMode:MTLCullModeNone];
        for (unsigned i = 0; i < count; ++i) {
            const RS8MeshDraw *d = draw + i;
            if (!d->count) {
                // Resume the ordinary projected path with its own viewport
                // and face offsets. Never draw across an intervening
                // object-space command, even for the same shader.
                if (!i || object) {
                    object = false;
                    [e setVertexBuffer:rs8_buffers[0] offset:0 atIndex:0];
                    [e setViewport:(MTLViewport){-1536., -1536., 4096, 4096, 0, 1}];
                }
                unsigned first = materials[i].first;
                unsigned pipeline = rs8_material_pipeline(materials+i, kind, r);
                while (i+1 < count && !draw[i+1].count &&
                       !memcmp(&d->scissor, &draw[i+1].scissor, sizeof d->scissor) &&
                       rs8_material_pipeline(materials+i+1, kind, r) == pipeline) ++i;
                if (!rs8_set_scissor(e, r, d->scissor, 0, 0, r->width, r->height)) continue;
                unsigned end = i+1 == count ? r->faces : materials[i+1].first;
                [e setRenderPipelineState:rs8_render[pipeline]];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first*3 vertexCount:(end-first)*3];
                continue;
            }
            if (!object) {
                object = true;
                [e setVertexBuffer:rs8_mesh_data offset:0 atIndex:0];
            }
            // Pixel centres in D3D8 are integer coordinates. The
            // viewport shift accounts for Metal's half-pixel offset.
            bool points = d->indices == UINT32_MAX;
            double pad = points ? 128. : 0.;
            bool prepared = cached && offsets[i];
            if (!prepared && d->program)
                [e setVertexBuffer:rs8_mesh_data offset:d->program - 1 atIndex:2];
            id<MTLRenderPipelineState> pipeline;
            if (prepared) {
                unsigned program = rs8_cached_program(d, materials+i);
                pipeline = program ? rs8_alpha_program[program] : rs8_cached_pipeline(materials+i, !!d->program);
            } else pipeline = points ? rs8_point_select(materials+i) : rs8_object_select(materials+i, d);
            [e setRenderPipelineState:pipeline];
            [e setViewport:(MTLViewport){d->x + .5 - pad - shift[0],
                                         d->y + .5 - pad - shift[1], d->width + pad*2,
                                         d->height + pad*2, d->near_z, d->far_z}];
            if (!rs8_set_scissor(e, r, d->scissor, d->x, d->y, d->width, d->height)) continue;
            [e setFragmentBufferOffset:i * sizeof(RS8Material) atIndex:3];
            if (prepared) {
                [e setVertexBuffer:rs8_alpha_vertices offset:offsets[i] - 1 atIndex:0];
                [e setFragmentBufferOffset:offsets[i] - 1 atIndex:4];
                [e setFragmentBufferOffset:d->indices atIndex:5];
            } else if (cached) [e setVertexBuffer:rs8_mesh_data offset:d->data atIndex:0];
            else [e setVertexBufferOffset:d->data atIndex:0];
            [e setVertexBufferOffset:i * sizeof(RS8MeshState) atIndex:1];
            if (points)
                [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:d->count];
            else {
                bool filtered = cuts && prepared && (d->cull == 2 || d->cull == 3);
                unsigned first = d->indices;
                if (filtered) {
                    const unsigned *table = rs8_cut_buffer.contents;
                    first = (table[RS8_CUT_DRAWS + i] + d->count / 3) * sizeof(unsigned);
                }
                [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:d->count indexType:MTLIndexTypeUInt32
                             indexBuffer:filtered ? rs8_cut_buffer : rs8_mesh_data indexBufferOffset:first];
            }
        }
        [e endEncoding];
        return rs8_execute(command, start, defer);
    }
}
