// Bounded private results for indexed draws after lighting or vs_1_1.
// The immutable source remains available for replay.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { RS8_ALPHA_FIXED, RS8_ALPHA_VS, RS8_ALPHA_PROGRAM, RS8_ALPHA_KERNELS };
static id<MTLComputePipelineState> rs8_alpha_prepare[RS8_ALPHA_KERNELS];
static id<MTLRenderPipelineState> rs8_alpha_program[RS8_OBJECT_KINDS];
static id<MTLRenderPipelineState> rs8_alpha_render, rs8_alpha_tint, rs8_alpha_dxt5;
enum { RS8_CACHED_FORMATS = RS8_DXT1_ARGB - RS8_ONLY_DXT1 + 1 };
static id<MTLRenderPipelineState> rs8_alpha_format[RS8_CACHED_FORMATS];
static id<MTLBuffer> rs8_alpha_vertices;
enum { RS8_ALPHA_STRIDE = 64, RS8_ALPHA_LIMIT = 4 * RS8_MAX_VERTICES };
#ifdef RS8_VERIFY
static unsigned rs8_alpha_hits[2];
static bool rs8_alpha_disabled;
bool rs8_metal_alpha_supported(void) { return queue.device.supportsShaderBarycentricCoordinates; }
unsigned rs8_metal_alpha_hits(bool vs) { return rs8_alpha_hits[vs]; }
void rs8_metal_alpha_disable(bool disabled) { rs8_alpha_disabled = disabled; }
#endif

static void rs8_alpha_open(id<MTLLibrary> lib)
{
    if (!lib.device.supportsShaderBarycentricCoordinates ||
        ![lib.functionNames containsObject:@"rs8AlphaVertex"]) return;
    rs8_alpha_render = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_FIXED_VS);
    if (!rs8_alpha_render) return;
    const unsigned variants[] = {RS8_EXTENDED, RS8_INDEXED_PS14, RS8_INDEXED_PS20};
    for (unsigned i = 0; i < sizeof variants / sizeof variants[0]; ++i) {
        unsigned kind = variants[i];
        rs8_alpha_program[kind] = rs8_object_pipeline(lib, @"rs8ProgramVertex", @"rs8VSFragment",
                                                       RS8_CACHED_PROGRAM | kind);
    }
    rs8_alpha_tint = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_ARGB_TINT);
    rs8_alpha_dxt5 = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_DIRECT_DXT5);
    NSString *names[RS8_ALPHA_KERNELS] = {@"rs8PrepareMesh", @"rs8PrepareVS", @"rs8PrepareProgram"};
    for (unsigned i = 0; i < RS8_ALPHA_KERNELS; ++i) {
        id<MTLFunction> f = [lib newFunctionWithName:names[i]];
        NSError *error = nil;
        if (f) rs8_alpha_prepare[i] = [lib.device newComputePipelineStateWithFunction:f error:&error];
#ifdef RS8_VERIFY
        if (!rs8_alpha_prepare[i]) fprintf(stderr, "RS-GPU alpha transform %u: %s\n",
                                           i, error.localizedDescription.UTF8String ?: "missing shader");
#endif
        DROP(f);
    }
}

static void rs8_cached_open(id<MTLLibrary> lib, unsigned i)
{
    if (lib.device.supportsShaderBarycentricCoordinates &&
        [lib.functionNames containsObject:@"rs8AlphaVertex"])
        rs8_alpha_format[i] = rs8_object_pipeline(lib, @"rs8AlphaVertex", @"rs8AlphaFragment", RS8_ONLY_DXT1 + i);
}

static void rs8_alpha_close(void)
{
    for (unsigned i = 0; i < RS8_CACHED_FORMATS; ++i) DROP(rs8_alpha_format[i]);
    for (unsigned i = 0; i < RS8_ALPHA_KERNELS; ++i) DROP(rs8_alpha_prepare[i]);
    for (unsigned i = 0; i < RS8_OBJECT_KINDS; ++i) DROP(rs8_alpha_program[i]);
    DROP(rs8_alpha_render);
    DROP(rs8_alpha_tint);
    DROP(rs8_alpha_dxt5);
    DROP(rs8_alpha_vertices);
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

static bool rs8_cached_coordinates(const RS8Material *m)
{
    return (m->style.test && m->style.compare > 1 && m->style.compare < 8) ||
           rs8_point_mips(&m->image, &m->style.stage) || rs8_point_mips(&m->next.image, &m->next.stage) ||
           rs8_point_mips(&m->third.image, &m->third.stage);
}

// Offsets are in bytes plus one. Uncached draws keep the normal indexed
// pipeline. Sparse inputs were already packed by rs8_mesh_snapshot.
// The compute and render encoders share a command buffer.
static bool rs8_prepare_alpha(id<MTLCommandBuffer> command, const RS8MeshDraw *draw,
                              unsigned count, const RS8Material *materials, unsigned *offset, bool center)
{
    if (!rs8_alpha_render) return false;
    unsigned total = 0;
    for (unsigned i = 0; i < count; ++i) {
        const RS8MeshDraw *d = draw + i;
        const RS8Material *m = materials + i;
        if (!d->count || d->indices == UINT32_MAX || !d->vertices || d->vertices > d->count) continue;
        bool depth = center && m->depth.d24s8 && m->style.z == 1 && !m->output.slope;
        unsigned program = rs8_cached_program(d, m);
        unsigned slots = d->vertices;
        if (program) {
            if (!depth) continue;
            if (!rs8_alpha_program[program] || slots > RS8_ALPHA_LIMIT / 3) return false;
            slots *= 3; // ProgramVertex stores all eight float4 coordinates.
        } else if (m->program) {
            if (!d->program || m->direct_dxt5 != RS8_DXT5_XY || !rs8_alpha_dxt5) {
                if (depth) return false;
                continue;
            }
        } else if (!depth && (!rs8_active(&m->image) || m->style.stage.color == 1 ||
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
