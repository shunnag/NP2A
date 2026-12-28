// Host side for large RS3D fixed-function draws. Reuse the PCI device's
// queue, but allocate independent shared buffers only on first use.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "shader8.h"

static const unsigned rs8_sizes[] = {
    RS8_GROUP * sizeof(RS8Face), RS8_MATERIALS * sizeof(RS8Material),
    RS8_SNAPSHOT, 2 * RS8_PIXELS * sizeof(uint32_t), RS8_METRICS * sizeof(uint32_t),
    RS8_BINS * sizeof(uint32_t)
};
enum { RS8Buffers = sizeof(rs8_sizes) / sizeof(*rs8_sizes) };
static id<MTLBuffer> rs8_buffers[RS8Buffers], rs8_output_buffer;
// Match the Metal function constants in shader8.h.
enum { RS8_GENERAL = 0, RS8_DXT = 1, RS8_BASE = 2, RS8_LAYER_565 = 3, RS8_BASE_LAYERS = 4,
       RS8_PIXEL = 5, RS8_VARIANTS, RS8_DIRECT_DXT5 = 13, RS8_PIXEL20 = 15 };
static id<MTLComputePipelineState> rs8_pipelines[RS8_PIXEL20 + 1];
static id<MTLRenderPipelineState> rs8_render[RS8_PIXEL20 + 1], rs8_large_face[RS8_VARIANTS];
static id<MTLTexture> rs8_target_image;
// The emulation thread is the sole reader and writer. Only take
// timestamps during explicit timing runs, after preparing the inputs.
#include <time.h>
static RS8MetalTiming *rs8_measure;

void rs8_metal_measure(RS8MetalTiming *out)
{
    rs8_measure = out;
}

static uint64_t rs8_clock(void)
{
    return rs8_measure ? clock_gettime_nsec_np(CLOCK_UPTIME_RAW) : 0;
}

// One integrated render pass can overlap ordinary guest execution.
// Only the serial bus owner acquires a command and releases its arenas.
static id<MTLCommandBuffer> rs8_submitted;

static bool rs8_wait(id<MTLCommandBuffer> command, uint64_t start)
{
    [command waitUntilCompleted];
    bool ok = command.status == MTLCommandBufferStatusCompleted;
    if (rs8_measure) {
        rs8_measure->waiting += rs8_clock() - start;
        // Device time overlaps guest work and may exceed host wait time.
        double begin = command.GPUStartTime, end = command.GPUEndTime;
        double elapsed = (end - begin) * 1.e9;
        if (ok && begin > 0 && elapsed > 0 && elapsed < 0x1p64) {
            ++rs8_measure->measured;
            rs8_measure->gpu += (uint64_t)(elapsed + .5);
        }
    }
    return ok;
}

bool rs8_metal_busy(void)
{
    if (!rs8_submitted) return false;
    MTLCommandBufferStatus status = rs8_submitted.status;
    return status != MTLCommandBufferStatusCompleted && status != MTLCommandBufferStatusError;
}

bool rs8_metal_complete(void)
{
    @autoreleasepool {
        if (!rs8_submitted) return false;
        bool ok = rs8_wait(rs8_submitted, rs8_clock());
        DROP(rs8_submitted);
        return ok;
    }
}

static bool rs8_execute(id<MTLCommandBuffer> command, uint64_t start, bool defer)
{
    uint64_t issue = rs8_clock();
    [command commit];
    if (rs8_measure) {
        ++rs8_measure->commands;
        rs8_measure->encoding += issue - start;
        // Commit and blocking waits are host work. Guest execution
        // between the two is excluded from the accumulated wait.
        if (defer) rs8_measure->waiting += rs8_clock() - issue;
    }
    if (!defer) return rs8_wait(command, issue);
#if __has_feature(objc_arc)
    rs8_submitted = command;
#else
    rs8_submitted = [command retain];
#endif
    return true;
}

// Region coordinates are absolute. Projected batches may upload only
// a cropped part of the target. Mesh batches keep the original origin.
static bool rs8_set_scissor(id<MTLRenderCommandEncoder> encoder, const RS8Region *r,
                            unsigned x, unsigned y, unsigned width, unsigned height)
{
    unsigned right = x + width, bottom = y + height;
    RS8Rect s = r->scissor;
    if (s.right) {
        if (x < s.left) x = s.left;
        if (y < s.top) y = s.top;
        if (right > s.right) right = s.right;
        if (bottom > s.bottom) bottom = s.bottom;
        if (x >= right || y >= bottom) return false;
    }
    [encoder setScissorRect:(MTLScissorRect){x - r->left, y - r->top, right - x, bottom - y}];
    return true;
}

#include "mesh_metal8.h"
static bool rs8_tried;
static dispatch_group_t rs8_building;

// The serial owner creates and joins the group. Its worker captures only
// the device, builds immutable pipelines and never reads guest state.
static void rs8_join(void)
{
    if (!rs8_building) return;
    dispatch_group_wait(rs8_building, DISPATCH_TIME_FOREVER);
#if !__has_feature(objc_arc)
    dispatch_release(rs8_building);
#endif
    rs8_building = NULL;
}

void rs8_metal_close(void)
{
    if (rs8_submitted) (void)rs8_metal_complete();
    rs8_join();
    rs8_special_close();
    DROP(rs8_mesh_data);
    rs8_alpha_close();
    DROP(rs8_mesh_uniforms);
    DROP(rs8_mesh_pipeline);
    DROP(rs8_vs_pipeline);
    DROP(rs8_point_pipeline);
    DROP(rs8_point_argb);
    DROP(rs8_point_tint);
    for (unsigned p = 0; p < 2; ++p)
        for (unsigned k = 0; k < RS8_OBJECT_KINDS; ++k) DROP(rs8_object_alt[p][k]);
    DROP(rs8_target_image);
    DROP(rs8_output_buffer);
    for (int i = 0; i < RS8_VARIANTS; ++i) {
        DROP(rs8_render[i]);
        DROP(rs8_large_face[i]);
    }
    for (unsigned i = RS8_ONLY_DXT1; i <= RS8_DIRECT_DXT5; ++i) DROP(rs8_render[i]);
    DROP(rs8_render[RS8_PIXEL20]);
    DROP(rs8_pipelines[RS8_PIXEL20]);
    for (int i = 0; i < RS8Buffers; ++i) DROP(rs8_buffers[i]);
    for (int i = 0; i < RS8_VARIANTS; ++i) DROP(rs8_pipelines[i]);
    rs8_tried = false;
}

static void rs8_build_render(id<MTLLibrary> lib, unsigned variant)
{
    MTLFunctionConstantValues *values = [[MTLFunctionConstantValues alloc] init];
    [values setConstantValue:&variant type:MTLDataTypeUInt atIndex:0];
    NSError *err = nil;
    id<MTLFunction> vertex = [lib newFunctionWithName:@"rs8Vertex"];
    id<MTLFunction> fragment = [lib newFunctionWithName:@"rs8Fragment" constantValues:values error:&err];
    DROP(values);
    if (vertex && fragment) {
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = vertex;
        d.fragmentFunction = fragment;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRG32Uint;
        rs8_render[variant] = [lib.device newRenderPipelineStateWithDescriptor:d error:&err];
        DROP(d);
    }
    DROP(vertex);
    DROP(fragment);
#ifdef RS8_VERIFY
    if (!rs8_render[variant]) fprintf(stderr, "RS-GPU render pipeline %u: %s\n",
                                      variant, err.localizedDescription.UTF8String ?: "missing shader");
#endif
}

static void rs8_compile(id<MTLDevice> device)
{
    MTLCompileOptions *options = [[MTLCompileOptions alloc] init];
    // Match the CPU's separate multiply/add rounding for depth and filtering.
    options.mathMode = MTLMathModeSafe;
    options.mathFloatingPointFunctions = MTLMathFloatingPointFunctionsPrecise;
    if (device.supportsShaderBarycentricCoordinates)
        options.preprocessorMacros = @{@"RS8_BARYCENTRICS": @1};
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:rs8_program options:options error:&error];
    if (!library && options.preprocessorMacros.count) {
        // Older compilers can reject a fragment input on an otherwise
        // capable GPU. Keep the original shader available in that case.
        options.preprocessorMacros = @{};
        library = [device newLibraryWithSource:rs8_program options:options error:&error];
    }
    DROP(options);
#ifdef RS8_VERIFY
    if (!library && error) fprintf(stderr, "RS3D Metal: %s\n", error.localizedDescription.UTF8String);
#endif
    if (library) {
        for (unsigned i = 0; i < RS8_VARIANTS; ++i) {
            rs8_pipelines[i] = newPipeline(library, @"rs8Raster", MTLDataTypeUInt, &i);
            if (!i && !rs8_pipelines[i]) break;
            rs8_build_render(library, i);
            if (i != RS8_PIXEL)
                rs8_large_face[i] = rs8_object_pipeline(library, @"rs8Vertex", @"rs8UniformFace", i);
        }
        if (rs8_render[RS8_PIXEL]) rs8_build_render(library, RS8_DIRECT_DXT5);
        if (rs8_render[RS8_GENERAL]) {
            for (unsigned i = RS8_ONLY_DXT1; i <= RS8_ARGB_TINT; ++i) rs8_build_render(library, i);
            rs8_build_mesh(library);
        }
        // Keep the larger ps_2_0 register file out of earlier pipelines.
        if (rs8_pipelines[RS8_PIXEL]) {
            unsigned i = RS8_PIXEL20;
            rs8_pipelines[i] = newPipeline(library, @"rs8Raster", MTLDataTypeUInt, &i);
            rs8_build_render(library, i);
        }
        DROP(library);
    }
}

// Only NPDISP and an enabled Metal device use this path. Move the first
// shader compilation off the audio deadline. Leave all large buffers lazy.
void rs8_metal_warm(void)
{
    if (rs8_tried || !queue) return;
    rs8_tried = true;
    id<MTLDevice> device = queue.device;
    rs8_building = dispatch_group_create();
    dispatch_group_async(rs8_building, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        @autoreleasepool { rs8_compile(device); }
    });
}

static void rs8_prepare(void)
{
    if (!rs8_tried) {
        rs8_tried = true;
        if (prepare()) rs8_compile(queue.device);
    } else rs8_join();
    if (!rs8_pipelines[RS8_GENERAL]) return;
    for (unsigned i = 0; i < RS8Buffers; ++i) {
        rs8_buffers[i] = [queue.device newBufferWithLength:rs8_sizes[i] options:MTLResourceStorageModeShared];
        if (!rs8_buffers[i]) {
            rs8_metal_close();
            rs8_tried = true;
            return;
        }
    }
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG32Uint
                                      width:1024 height:768 mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = MTLTextureUsageRenderTarget;
    rs8_target_image = [rs8_buffers[3] newTextureWithDescriptor:desc offset:0 bytesPerRow:1024 * 8];
}

bool rs8_metal_map(RS8Workspace *map)
{
    @autoreleasepool {
        if (rs8_submitted) return false;
        if (!rs8_buffers[0]) rs8_prepare();
        if (!rs8_buffers[0]) return false;
        *map = (RS8Workspace){rs8_buffers[0].contents, rs8_buffers[1].contents,
                              rs8_buffers[2].contents, rs8_buffers[3].contents,
                              rs8_buffers[5].contents};
        return true;
    }
}

// Even a single-target ps_2_0 compute dispatch needs writable storage
// at buffer(7). Bind one unused word until the first MRT request.
enum { RS8OutputBytes = 3 * RS8_PIXELS * sizeof(uint32_t) };
static bool rs8_output_storage(unsigned bytes)
{
    if (rs8_output_buffer.length >= bytes) return true;
    DROP(rs8_output_buffer);
    rs8_output_buffer = [queue.device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    return rs8_output_buffer != nil;
}

uint32_t *rs8_metal_outputs(void)
{
    @autoreleasepool {
        if (rs8_submitted || !rs8_buffers[0] || !rs8_output_storage(RS8OutputBytes)) return NULL;
        return rs8_output_buffer.contents;
    }
}

static unsigned rs8_variant(const RS8Region *r)
{
    // Every draw in the batch contributes its requirements. Use
    // specialised sampling only when every stage qualifies.
    unsigned kind;
    switch (r->features & ~(RS8_WIDE_TARGET | RS8_WIDE_DEPTH | RS8_RENDER | RS8_POSITION_MASK)) {
    case 0:
    case RS8_NON_565:                    kind = RS8_BASE; break;
    case RS8_NEEDS_LAYERS:               kind = RS8_LAYER_565; break;
    case RS8_NEEDS_LAYERS | RS8_NON_565: kind = RS8_BASE_LAYERS; break;
    default:
        kind = (r->features & RS8_PIXEL_PROGRAM20) ? RS8_PIXEL20 :
               (r->features & RS8_PIXEL_PROGRAM) ? RS8_PIXEL :
               (r->features & RS8_NEEDS_DXT) ? RS8_DXT : RS8_GENERAL;
        break;
    }
    return kind;
}

// The PCI boards expose hardware event counters. Only the independent
// GPU can skip reduction of the per-pixel Z, alpha and fragment counts.
bool rs8_metal_triangles(const RS8Region *r)
{
    return rs8_target_image && rs8_render[rs8_variant(r)] && r->cards == 1;
}

// Mixing fixed texture stages and pixel programs in a single render pass
// must not force all fragments through the largest shader. Changing the
// pipeline preserves tile memory, draw order and the original vertex IDs.
#ifdef RS8_VERIFY
static unsigned rs8_projected_mask;
unsigned rs8_metal_projected_formats(void) { return rs8_projected_mask; }
#endif
static unsigned rs8_material_pipeline(const RS8Material *m, unsigned fallback)
{
    if (m->program) {
        if (m->direct_dxt5 && rs8_render[RS8_DIRECT_DXT5]) {
#ifdef RS8_VERIFY
            ++rs8_direct_hits[0];
#endif
            return RS8_DIRECT_DXT5;
        }
        return fallback == RS8_PIXEL20 ? RS8_PIXEL20 : RS8_PIXEL;
    }
    unsigned family = rs8_argb_tint(m) ? RS8_ARGB_TINT : rs8_formats(m);
    if (family && rs8_render[family]) {
#ifdef RS8_VERIFY
        rs8_projected_mask |= 1u << (family - RS8_ONLY_DXT1);
#endif
        return family;
    }
    unsigned flags = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const RS8Image *im = i == 0 ? &m->image : i == 1 ? &m->next.image : &m->third.image;
        if (i && rs8_active(im)) flags |= RS8_NEEDS_LAYERS;
        if (!im->levels) continue;
        if (rs8_block_bytes(im->format)) flags |= RS8_NEEDS_DXT;
        if (im->format != RS8_565) flags |= RS8_NON_565;
        const RS8Stage *stage = i == 0 ? &m->style.stage : i == 1 ? &m->next.stage : &m->third.stage;
        if (im->levels > 1 && (stage->mip & 3u) > 1) flags |= RS8_NEEDS_LEVELS;
    }
    RS8Region local = {.features = flags};
    unsigned kind = rs8_variant(&local);
    return rs8_render[kind] ? kind : fallback;
}

#ifdef RS8_VERIFY
static bool rs8_no_uniform;
static unsigned rs8_used_uniform;
unsigned rs8_metal_face_entries(bool off)
{
    rs8_no_uniform = off;
    return rs8_used_uniform;
}
#endif

// The fixed bind offsets are four-byte aligned. Restrict the extra
// commands to small batches dominated by large screen-space faces.
static bool rs8_face_uniforms(const RS8Region *r, unsigned kind)
{
#ifdef RS8_VERIFY
    if (rs8_no_uniform) return false;
#endif
    if (kind >= RS8_VARIANTS || !rs8_large_face[kind] || r->faces > 256 || r->width * r->height < 65536) return false;
    const RS8Face *f = rs8_buffers[0].contents;
    unsigned large = 0;
    for (unsigned i = 0; i < r->faces; ++i) {
        if (f[i].material >= RS8_MATERIALS) return false;
        // inverse is measured on the 1/256 grid, with doubled area.
        large += f[i].inverse <= 0x1p-32f;
    }
    return large * 2 >= r->faces;
}

static bool rs8_render_run(const RS8Region *r, unsigned kind, bool defer)
{
    if (!rs8_target_image || !rs8_render[kind] || r->cards != 1 || r->tiled) return false;
    uint64_t start = rs8_clock();
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = rs8_target_image;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLCommandBuffer> command = [queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = [command renderCommandEncoderWithDescriptor:pass];
    if (!encoder) return false;
    [encoder setViewport:(MTLViewport){-512.0 - r->left, -512.0 - r->top, 2048, 2048, 0, 1}];
    if (!rs8_set_scissor(encoder, r, r->left, r->top, r->width, r->height)) {
        [encoder endEncoding];
        return rs8_execute(command, start, defer);
    }
    [encoder setVertexBuffer:rs8_buffers[0] offset:0 atIndex:0];
    for (unsigned i = 0; i < 3; ++i) [encoder setFragmentBuffer:rs8_buffers[i] offset:0 atIndex:i];
    [encoder setFragmentBytes:r length:sizeof *r atIndex:6];
    if (rs8_face_uniforms(r, kind)) {
#ifdef RS8_VERIFY
        ++rs8_used_uniform;
#endif
        const RS8Face *f = rs8_buffers[0].contents;
        [encoder setRenderPipelineState:rs8_large_face[kind]];
        for (unsigned i = 0; i < r->faces; ++i) {
            [encoder setFragmentBufferOffset:i * sizeof(RS8Face) atIndex:0];
            [encoder setFragmentBufferOffset:f[i].material * sizeof(RS8Material) atIndex:1];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:i*3 vertexCount:3];
        }
    } else if (kind == RS8_PIXEL20 || kind == RS8_PIXEL || kind == RS8_DXT || kind == RS8_GENERAL) {
        const RS8Face *faces = rs8_buffers[0].contents;
        const RS8Material *materials = rs8_buffers[1].contents;
        // The allocator appends one material for each nonempty draw.
        unsigned last = faces[r->faces - 1].material;
        unsigned first = 0, variant = rs8_material_pipeline(materials, kind);
        for (unsigned i = 1; i <= last; ++i) {
            unsigned next = rs8_material_pipeline(materials + i, kind);
            if (next == variant) continue;
            [encoder setRenderPipelineState:rs8_render[variant]];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first*3
                           vertexCount:(materials[i].first-first)*3];
            first = materials[i].first;
            variant = next;
        }
        [encoder setRenderPipelineState:rs8_render[variant]];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first*3 vertexCount:(r->faces-first)*3];
    } else {
        [encoder setRenderPipelineState:rs8_render[kind]];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:r->faces*3];
    }
    [encoder endEncoding];
    return rs8_execute(command, start, defer);
}

static bool rs8_encode_faces(const RS8Region *r, uint32_t counters[RS8_METRICS], bool defer)
{
    @autoreleasepool {
        if ((r->tiled && r->tiled != 3 && r->tiled != 4) || !rs8_buffers[0] ||
            !r->faces || r->faces > RS8_GROUP || !r->width || !r->height ||
            r->width > 1024 || r->left > 1024 - r->width ||
            r->height > 768 || r->top > 768 - r->height || (r->cards != 1 && r->cards != 2))
            return false;
        unsigned kind = rs8_variant(r);
        if (r->mask && (r->mask > 7 || r->cards != 1 || kind != RS8_PIXEL20 || defer ||
                        rs8_output_buffer.length < RS8OutputBytes || (r->features & RS8_RENDER))) return false;
        if (r->features & RS8_RENDER) {
            memset(counters, 0, RS8_METRICS * sizeof *counters);
            return rs8_render_run(r, kind, defer);
        }
        id<MTLComputePipelineState> chosen = rs8_pipelines[kind];
#ifndef RS8_VERIFY
        if (!chosen && kind != RS8_DXT && kind != RS8_PIXEL && kind != RS8_PIXEL20)
            chosen = rs8_pipelines[RS8_GENERAL];
#endif
        if (!chosen) return false;
        if (kind == RS8_PIXEL20 && !rs8_output_storage(sizeof(uint32_t))) return false;
        memset(rs8_buffers[4].contents, 0, rs8_sizes[4]);
        uint64_t start = rs8_clock();
        id<MTLCommandBuffer> command = [queue commandBuffer];
        id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
        if (!encoder) return false;
        [encoder setComputePipelineState:chosen];
        for (unsigned i = 0; i < RS8Buffers; ++i) [encoder setBuffer:rs8_buffers[i] offset:0 atIndex:i];
        [encoder setBytes:r length:sizeof *r atIndex:RS8Buffers];
        if (kind == RS8_PIXEL20) [encoder setBuffer:rs8_output_buffer offset:0 atIndex:RS8Buffers + 1];
        unsigned edge = r->tiled == 3 ? 8 : 16;
        [encoder dispatchThreads:MTLSizeMake(r->width, r->height, 1)
            threadsPerThreadgroup:MTLSizeMake(edge, edge, 1)];
        [encoder endEncoding];
        if (!rs8_execute(command, start, false)) return false;
        memcpy(counters, rs8_buffers[4].contents, rs8_sizes[4]);
        return true;
    }
}

bool rs8_metal_run(const RS8Region *r, uint32_t counters[RS8_METRICS])
{
    return !rs8_submitted && rs8_encode_faces(r, counters, false);
}

bool rs8_metal_mesh_run(const RS8MeshDraw *draw, unsigned count, const RS8Region *r)
{
    return !rs8_submitted && rs8_encode_mesh(draw, count, r, false);
}

bool rs8_metal_submit(const RS8MeshDraw *draw, unsigned count, const RS8Region *r)
{
    if (rs8_submitted || r->cards != 1 || !(r->features & RS8_RENDER)) return false;
    if (draw) return rs8_encode_mesh(draw, count, r, true);
    uint32_t unused[RS8_METRICS];
    return rs8_encode_faces(r, unused, true);
}
