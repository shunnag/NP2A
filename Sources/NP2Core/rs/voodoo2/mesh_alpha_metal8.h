// Bounded private results for indexed draws after lighting or vs_1_1.
// The immutable source remains available for replay.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { RS8_ALPHA_FIXED, RS8_ALPHA_VS, RS8_ALPHA_PROGRAM, RS8_ALPHA_KERNELS };
static id<MTLComputePipelineState> rs8_alpha_prepare[RS8_ALPHA_KERNELS];
static id<MTLRenderPipelineState> rs8_alpha_program[RS8_OBJECT_KINDS];
static id<MTLRenderPipelineState> rs8_alpha_render, rs8_alpha_tint, rs8_alpha_dxt5, rs8_alpha_diffuse;
enum { RS8_CACHED_FORMATS = RS8_DXT1_ARGB - RS8_ONLY_DXT1 + 1 };
static id<MTLRenderPipelineState> rs8_alpha_format[RS8_CACHED_FORMATS];
#define RS8_CUT_LAYOUT(...) __VA_ARGS__
#include "mesh_cut_layout8.h"
static id<MTLComputePipelineState> rs8_alpha_cut;
static id<MTLBuffer> rs8_alpha_vertices, rs8_cut_buffer;
#ifdef RS8_VERIFY
static unsigned rs8_alpha_hits[2], rs8_alpha_diffuse_hits;
unsigned rs8_metal_diffuse_hits(void) { return rs8_alpha_diffuse_hits; }
static bool rs8_alpha_disabled;
static unsigned rs8_cut_budget = ~0u;
static bool rs8_cuts_prepared;
void rs8_metal_cut_limit(unsigned corners) { rs8_cut_budget = corners; }
unsigned rs8_metal_cut_count(void)
{
    return rs8_cuts_prepared ? ((unsigned *)rs8_cut_buffer.contents)[RS8_CUT_USED] : 0;
}
bool rs8_metal_alpha_supported(void) { return queue.device.supportsShaderBarycentricCoordinates; }
unsigned rs8_metal_alpha_hits(bool vs) { return rs8_alpha_hits[vs]; }
void rs8_metal_alpha_disable(bool disabled) { rs8_alpha_disabled = disabled; }
#endif

// Each slot has one writer. The caller publishes the whole batch
// together. A missing base pipeline still disables the entire cache
// in rs8_prepare_alpha even if an optional pipeline succeeded.
enum {
    RS8_CACHE_PS20, RS8_CACHE_PS14, RS8_CACHE_EXTENDED, RS8_CACHE_BASE,
    RS8_CACHE_DIFFUSE, RS8_CACHE_TINT, RS8_CACHE_DXT5,
    RS8_CACHE_CUT, RS8_CACHE_KERNEL,
    RS8_CACHE_FORMAT = RS8_CACHE_KERNEL + RS8_ALPHA_KERNELS,
    RS8_CACHE_JOBS = RS8_CACHE_FORMAT + RS8_CACHED_FORMATS
};

static void rs8_alpha_open(id<MTLLibrary> lib, unsigned job)
{
    if (job < RS8_CACHE_BASE) {
        static const unsigned variants[] = {RS8_INDEXED_PS20, RS8_INDEXED_PS14, RS8_EXTENDED};
        _Static_assert(sizeof variants / sizeof variants[0] == RS8_CACHE_BASE, "cached shaders");
        unsigned kind = variants[job];
        rs8_alpha_program[kind] = rs8_object_pipeline(lib, @"rs8ProgramVertex", @"rs8VSFragment",
                                                       RS8_CACHED_PROGRAM | kind);
    } else if (job == RS8_CACHE_BASE) {
        rs8_alpha_render = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_FIXED_VS);
    } else if (job == RS8_CACHE_DIFFUSE) {
        rs8_alpha_diffuse = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_DIFFUSE_ONLY);
    } else if (job == RS8_CACHE_TINT) {
        rs8_alpha_tint = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_ARGB_TINT);
    } else if (job == RS8_CACHE_DXT5) {
        rs8_alpha_dxt5 = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_DIRECT_DXT5);
    } else if (job >= RS8_CACHE_FORMAT) {
        unsigned i = job - RS8_CACHE_FORMAT;
        rs8_alpha_format[i] = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_ONLY_DXT1 + i);
    } else {
        NSString *names[1 + RS8_ALPHA_KERNELS] =
            {@"rs8PrepareCuts", @"rs8PrepareMesh", @"rs8PrepareVS", @"rs8PrepareProgram"};
        NSString *name = names[job - RS8_CACHE_CUT];
        id<MTLFunction> f = [lib newFunctionWithName:name];
        NSError *error = nil;
        id<MTLComputePipelineState> state = f ? [lib.device newComputePipelineStateWithFunction:f error:&error] : nil;
#ifdef RS8_VERIFY
        if (!state) fprintf(stderr, "RS-GPU %s: %s\n", name.UTF8String,
                             error.localizedDescription.UTF8String ?: "missing shader");
#endif
        if (job == RS8_CACHE_CUT) rs8_alpha_cut = state;
        else rs8_alpha_prepare[job - RS8_CACHE_KERNEL] = state;
        DROP(f);
    }
}

static void rs8_alpha_drop_pipelines(void)
{
    for (unsigned i = 0; i < RS8_CACHED_FORMATS; ++i) DROP(rs8_alpha_format[i]);
    for (unsigned i = 0; i < RS8_ALPHA_KERNELS; ++i) DROP(rs8_alpha_prepare[i]);
    for (unsigned i = 0; i < RS8_OBJECT_KINDS; ++i) DROP(rs8_alpha_program[i]);
    DROP(rs8_alpha_render);
    DROP(rs8_alpha_tint);
    DROP(rs8_alpha_diffuse);
    DROP(rs8_alpha_dxt5);
    DROP(rs8_alpha_cut);
}

static unsigned rs8_cached_program(const RS8MeshDraw *d, const RS8Material *m)
{
    if (!d->program || !m->program || m->direct_dxt5 == RS8_DXT5_XY) return 0;
    return d->ps20 ? RS8_INDEXED_PS20 : d->ps14 ? RS8_INDEXED_PS14 : RS8_EXTENDED;
}

static unsigned rs8_alpha_kernel(const RS8MeshDraw *d, unsigned program)
{
    return program ? RS8_ALPHA_PROGRAM : d->program ? RS8_ALPHA_VS : RS8_ALPHA_FIXED;
}

static bool rs8_point_mips(const RS8Image *image, const RS8Stage *s)
{
    // Discrete level selection is sensitive to cancelling UVs. A
    // single-level image needs no derivatives for mip selection.
    return image->levels > 1 && (s->mip & 3u) == 2;
}

// The slope of a single-level source can move the next stage across
// a minification threshold even when it blends adjacent mip levels.
static bool rs8_bump_mips(const RS8Stage *s, const RS8Layer *next)
{
    const RS8Stage *env = &next->stage;
    return rs8_bump(s->color) && rs8_lod_varies(next->image.levels, env->mip, env->min, env->mag);
}

static bool rs8_cached_coordinates(const RS8Material *m)
{
    return (m->style.test && m->style.compare > 1 && m->style.compare < 8) ||
           rs8_point_mips(&m->image, &m->style.stage) || rs8_point_mips(&m->next.image, &m->next.stage) ||
           rs8_point_mips(&m->third.image, &m->third.stage) ||
           rs8_bump_mips(&m->style.stage, &m->next) || rs8_bump_mips(&m->next.stage, &m->third);
}

// The transformed vertices are immutable until rs8_execute completes.
// Batch adjacent faces from all draws in one dispatch. Only the cut
// polygons consume corner slots, bounded independently of index count.
static bool rs8_prepare_cuts(id<MTLCommandBuffer> command, const RS8MeshDraw *draw,
                             unsigned count, const RS8Material *materials, const unsigned *offset)
{
#ifdef RS8_VERIFY
    rs8_cuts_prepared = false;
    if (!rs8_cut_budget) return false;
#endif
    if (!rs8_alpha_cut) return false;
    unsigned faces = 0, groups = 0, filtered = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!offset[i]) continue;
        unsigned n = draw[i].count / 3;
        if (n > RS8_MAX_PRIMITIVES || n > RS8_MESH_BYTES/12 - faces) return false;
        faces += n;
        if (draw[i].cull == 2 || draw[i].cull == 3) filtered += 3*n;
        groups += (n + RS8_CUT_GROUP - 1) / RS8_CUT_GROUP;
    }
    if (!faces) return false;
    // Word offsets for per-draw face tables. Each table entry holds an
    // index in the corner array plus a byte for the two triangle fans.
    unsigned jobs = RS8_CUT_DRAWS + count;
    unsigned entries = jobs + groups * (sizeof(RS8CutGroup) / sizeof(unsigned));
    // Preserve the original indices for interpolation, software recovery
    // and subsequent samples. Append one filtered copy to each table
    // requiring culling, within the existing allocation limit.
    unsigned corners = (entries + faces + filtered + 3u) & ~3u;
    // The clipping cache, including all tables, never exceeds 8 MiB.
    // A convex triangle gains at most one vertex per clip plane.
    enum { CutBytes = 8u * 1024u * 1024u };
    if (corners >= CutBytes / sizeof(unsigned)) return false;
    unsigned bytes = corners * sizeof(unsigned);
    unsigned limit = (CutBytes - bytes) / RS8_CUT_STRIDE;
    if (limit > faces * 10u) limit = faces * 10u;
    bytes += limit * RS8_CUT_STRIDE;
    if (rs8_cut_buffer.length < bytes) {
        unsigned size = 65536;
        while (size < bytes) size *= 2;
        id<MTLBuffer> buf = [queue.device newBufferWithLength:size options:MTLResourceStorageModeShared];
        if (!buf) return false;
        DROP(rs8_cut_buffer);
        rs8_cut_buffer = buf;
    }
    unsigned *table = rs8_cut_buffer.contents;
    table[RS8_CUT_BASE] = corners;
#ifdef RS8_VERIFY
    if (limit > rs8_cut_budget) limit = rs8_cut_budget;
#endif
    table[RS8_CUT_CAPACITY] = limit;
    table[RS8_CUT_USED] = 0;
    RS8CutGroup *next = (RS8CutGroup *)(table + jobs);
    for (unsigned i = 0; i < count; ++i) {
        if (!offset[i]) continue;
        const RS8MeshDraw *d = draw + i;
        unsigned n = d->count / 3;
        unsigned step = rs8_cached_program(d, materials + i) ? 3 : 1;
        table[RS8_CUT_DRAWS+i] = entries;
        unsigned cull = d->cull == 2 || d->cull == 3 ? d->cull : 0;
        entries += cull ? 4*n : n;
        for (unsigned j = 0; j < n; j += RS8_CUT_GROUP)
            *next++ = (RS8CutGroup){d->indices/4, (offset[i]-1)/RS8_ALPHA_STRIDE, step, i, j, n,
                                   materials[i].style.shade, materials[i].style.fog, cull};
    }
    id<MTLComputeCommandEncoder> e = [command computeCommandEncoder];
    if (!e) return false;
    [e setComputePipelineState:rs8_alpha_cut];
    [e setBuffer:rs8_alpha_vertices offset:0 atIndex:0];
    [e setBuffer:rs8_mesh_uniforms offset:0 atIndex:1];
    [e setBuffer:rs8_mesh_data offset:0 atIndex:2];
    [e setBuffer:rs8_cut_buffer offset:0 atIndex:3];
    [e setBuffer:rs8_cut_buffer offset:jobs * sizeof(unsigned) atIndex:4];
    [e dispatchThreads:MTLSizeMake(groups * RS8_CUT_GROUP, 1, 1)
        threadsPerThreadgroup:MTLSizeMake(rs8_alpha_cut.threadExecutionWidth, 1, 1)];
    [e endEncoding];
#ifdef RS8_VERIFY
    rs8_cuts_prepared = true;
#endif
    return true;
}

// Offsets are in bytes plus one. Uncached draws keep the normal indexed
// pipeline. Sparse inputs were already packed by rs8_mesh_snapshot.
// The compute and render encoders share a command buffer.
static bool rs8_prepare_alpha(id<MTLCommandBuffer> command, const RS8MeshDraw *draw,
                              unsigned count, const RS8Material *materials, unsigned *offset)
{
    if (!rs8_alpha_render) return false;
    const RS8MeshState *state = rs8_mesh_uniforms.contents;
    unsigned total = 0;
    for (unsigned i = 0; i < count; ++i) {
        const RS8MeshDraw *d = draw + i;
        const RS8Material *m = materials + i;
        if (!d->count || d->indices == UINT32_MAX || !d->vertices || d->vertices > d->count) continue;
        // D16 also compares against the integer-grid plane. A single
        // unit can expose the back of a blended object without changing Z.
        bool depth = m->style.z == 1 && !m->output.slope;
        // Interpolate the fog byte on the same grid whether or not
        // the depth test is enabled.
        bool fog = !d->program && !m->style.z &&
                   m->style.shade != 1 && rs8_vertex_fog(m->style.fog);
        unsigned program = rs8_cached_program(d, m);
        unsigned slots = d->vertices;
        if (program) {
            // TEXKILL and point mip selection also need the sample
            // position when this pass leaves depth untouched.
            if (!d->needs_cache && !depth && (m->style.z || !state[i].sampled)) continue;
            if (!rs8_alpha_program[program] || slots > RS8_ALPHA_LIMIT / RS8_ALPHA_PROGRAM_SLOTS) {
                if (depth) return false;
                continue;
            }
            slots *= RS8_ALPHA_PROGRAM_SLOTS; // ProgramVertex stores all eight float4 coordinates.
        } else if (m->program) {
            if (!d->program || m->direct_dxt5 != RS8_DXT5_XY || !rs8_alpha_dxt5) {
                if (depth) return false;
                continue;
            }
        } else if (!d->needs_cache && !depth && !fog && (!rs8_active(&m->image) || m->style.stage.color == 1 ||
                              !rs8_cached_coordinates(m))) continue;
        // A native depth plane on one pass and a snapped plane on
        // another can leave holes even if the input vertices match.
        if (slots > RS8_ALPHA_LIMIT - total || !rs8_alpha_prepare[rs8_alpha_kernel(d, program)]) {
            if (depth) return false;
            continue;
        }
        offset[i] = total * RS8_ALPHA_STRIDE + 1;
        total += slots;
    }
    if (!total) return false;
#ifdef RS8_VERIFY
    if (rs8_alpha_disabled) return false;
#endif
    if (rs8_alpha_vertices.length < total * RS8_ALPHA_STRIDE) {
        unsigned capacity = 4096;
        while (capacity < total) capacity *= 2;
        if (capacity > RS8_ALPHA_LIMIT) capacity = RS8_ALPHA_LIMIT;
        id<MTLBuffer> data = [queue.device newBufferWithLength:capacity * RS8_ALPHA_STRIDE
                                                      options:MTLResourceStorageModePrivate];
        if (!data) return false;
        DROP(rs8_alpha_vertices);
        rs8_alpha_vertices = data;
    }
    // All inputs are immutable for this command buffer. Every draw
    // writes a disjoint range. The next render encoder consumes them
    // through the same tracked buffer.
    id<MTLComputeCommandEncoder> encoder =
        [command computeCommandEncoderWithDispatchType:MTLDispatchTypeConcurrent];
    if (!encoder) return false;
    [encoder setBuffer:rs8_mesh_data offset:0 atIndex:0];
    [encoder setBuffer:rs8_mesh_uniforms offset:0 atIndex:1];
    [encoder setBuffer:rs8_mesh_data offset:0 atIndex:2];
    [encoder setBuffer:rs8_alpha_vertices offset:0 atIndex:3];
    for (unsigned i = 0; i < count; ++i) {
        if (!offset[i]) continue;
        const RS8MeshDraw *d = draw + i;
        unsigned kernel = rs8_alpha_kernel(d, rs8_cached_program(d, materials + i));
        id<MTLComputePipelineState> state = rs8_alpha_prepare[kernel];
        if (kernel == RS8_ALPHA_VS) {
            id<MTLComputePipelineState> fast = rs8_special_pipeline(d->program - 1, RS8_SPECIAL_ALPHA);
            if (fast) state = fast;
        }
        [encoder setComputePipelineState:state];
        [encoder setBufferOffset:d->data atIndex:0];
        [encoder setBufferOffset:i * sizeof(RS8MeshState) atIndex:1];
        if (d->program) [encoder setBufferOffset:d->program - 1 atIndex:2];
        [encoder setBufferOffset:offset[i] - 1 atIndex:3];
        [encoder dispatchThreads:MTLSizeMake(d->vertices,1,1)
           threadsPerThreadgroup:MTLSizeMake(state.threadExecutionWidth,1,1)];
#ifdef RS8_VERIFY
        ++rs8_alpha_hits[!!d->program];
#endif
    }
    [encoder endEncoding];
    return true;
}
