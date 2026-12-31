// Host side for large RS3D fixed-function draws. Reuse the PCI device's
// queue, but allocate independent shared buffers only on first use.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "shader8.h"

static const unsigned rs8_sizes[] = {
    RS8_GROUP * sizeof(RS8Face), RS8_MATERIALS * sizeof(RS8Material),
    RS8_SNAPSHOT, 2 * RS8_LARGE_PIXELS * sizeof(uint32_t), RS8_STAT_EVENTS * RS8_STAT_BINS * sizeof(uint32_t),
    RS8_BINS * sizeof(uint32_t)
};
enum { RS8Buffers = sizeof(rs8_sizes) / sizeof(*rs8_sizes) };
static id<MTLBuffer> rs8_buffers[RS8Buffers], rs8_output_buffer;
// Match the Metal function constants in shader8.h.
enum { RS8_GENERAL = 0, RS8_EXTENDED = 1, RS8_BASE = 2, RS8_LAYER_565 = 3, RS8_BASE_LAYERS = 4,
       RS8_PIXEL = 5, RS8_VARIANTS, RS8_DIRECT_DXT5 = 13, RS8_PIXEL20 = 15, RS8_MSAA = 17 };
static id<MTLComputePipelineState> rs8_pipelines[RS8_MSAA + 1];
static id<MTLRenderPipelineState> rs8_render[RS8_MSAA + 1], rs8_large_face[RS8_VARIANTS];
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
static bool rs8_set_scissor(id<MTLRenderCommandEncoder> encoder, const RS8Region *r, RS8Rect s,
                            unsigned x, unsigned y, unsigned width, unsigned height)
{
    unsigned right = x + width, bottom = y + height;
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

// Compile independent pipeline slots without changing the device's global
// compilation policy. Limit CPU contention with the guest and its audio.
// dispatch_apply joins every lane before the next phase reads its slots.
#include <stdatomic.h>
// Give every warm-up its own generation, including when the last one
// completed normally. An abandoned build can finish (and even publish)
// after a reset, but cannot make its replacement appear ready.
// Only one build runs at a time, including all its dispatch_apply lanes.
static atomic_uint_fast64_t rs8_generation;
static uint_fast64_t rs8_compiling;
// The worker publishes disjoint groups after joining their last jobs.
// Only the bus owner keeps the generation it is still waiting for.
static atomic_uint_fast64_t rs8_fixed, rs8_projected, rs8_specialized;
static uint_fast64_t rs8_warming, rs8_waiting;

// The four fixed-function slots may be visible while PS 1.x is
// still compiling. Wait only for draws that actually need it.
bool rs8_metal_pixel_pending(void)
{
    return rs8_waiting && atomic_load_explicit(&rs8_projected, memory_order_acquire) != rs8_waiting;
}

// Monotonic between resets. Once acquired, no further polling is needed.
bool rs8_metal_specializing(void)
{
    if (!rs8_waiting) return false;
    if (atomic_load_explicit(&rs8_specialized, memory_order_acquire) != rs8_waiting) return true;
    rs8_waiting = 0;
    return false;
}

static bool rs8_cancelled(void)
{
    return atomic_load_explicit(&rs8_generation, memory_order_relaxed) != rs8_compiling;
}

static void rs8_build_batch(id<MTLLibrary> lib, unsigned count, void (^build)(unsigned))
{
    if (rs8_cancelled()) return;
    NSUInteger limit = lib.device.maximumConcurrentCompilationTaskCount;
    size_t lanes = limit ? MIN(limit, 4u) : 1;
    atomic_uint next = 0;
    atomic_uint *cursor = &next;
    dispatch_apply(lanes, DISPATCH_APPLY_AUTO, ^(size_t lane) {
        (void)lane;
        while (!rs8_cancelled()) {
            unsigned i = atomic_fetch_add_explicit(cursor, 1, memory_order_relaxed);
            if (i >= count) break;
            @autoreleasepool { build(i); }
        }
    });
}

static bool rs8_tried;
static dispatch_group_t rs8_building;
static bool rs8_build_done(void);

#include "mesh_metal8.h"
#ifdef RS8_VERIFY
// Set before warm-up and clear only after joining the last group.
static void (*rs8_gate)(void *, unsigned);
static void *rs8_gate_context;
void rs8_metal_test_gate(void (*hook)(void *, unsigned), void *context)
{
    rs8_gate_context = context;
    rs8_gate = hook;
}

// A successful map can precede the last (mesh) batch.
unsigned rs8_metal_pipeline_count(void)
{
    if (rs8_building && dispatch_group_wait(rs8_building, DISPATCH_TIME_NOW)) return 0;
    unsigned n = !!rs8_mesh_pipeline + !!rs8_vs_pipeline + !!rs8_point_pipeline +
                 !!rs8_point_argb + !!rs8_point_tint + !!rs8_alpha_render + !!rs8_alpha_tint +
                 !!rs8_alpha_diffuse;
    for (unsigned i = 0; i < RS8_CACHED_FORMATS; ++i) n += !!rs8_alpha_format[i];
    n += !!rs8_alpha_dxt5 + !!rs8_alpha_cut;
    for (unsigned i = 0; i < RS8_ALPHA_KERNELS; ++i) n += !!rs8_alpha_prepare[i];
    for (unsigned k = 0; k < RS8_OBJECT_KINDS; ++k)
        n += !!rs8_alpha_program[k] + !!rs8_object_alt[0][k] + !!rs8_object_alt[1][k];
    for (unsigned i = 0; i < RS8_VARIANTS; ++i) n += !!rs8_large_face[i];
    for (unsigned i = 0; i <= RS8_MSAA; ++i) n += !!rs8_render[i] + !!rs8_pipelines[i];
    return n;
}

// Borrowed until the next successful group poll, close or new warm-up.
dispatch_group_t rs8_metal_test_group(void) { return rs8_building; }
#endif

// Only the serial owner touches the group handle. A successful poll
// publishes every completed slot, including release of an old build.
static bool rs8_build_done(void)
{
    if (!rs8_building) return true;
    if (dispatch_group_wait(rs8_building, DISPATCH_TIME_NOW)) return false;
#if !__has_feature(objc_arc)
    dispatch_release(rs8_building);
#endif
    rs8_building = NULL;
    return true;
}

// The bus owner chains compilation and release. Only the last group
// can hand back *all* slots. Never block a dispatch worker
// waiting for its predecessor, even during a burst of resets.
static void rs8_enqueue_build(dispatch_block_t block)
{
    // Initial pipelines are on the path to interactive guest drawing.
    // Utility QoS can leave the CPU rasterizing for most of a minute
    // on a cold cache. Stay below the emulation thread's priority.
    dispatch_queue_t worker = dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0);
    dispatch_group_t previous = rs8_building;
    dispatch_group_t next = dispatch_group_create();
    rs8_building = next;
    if (!previous) {
        dispatch_group_async(next, worker, block);
        return;
    }
    dispatch_group_enter(next);
#if !__has_feature(objc_arc)
    dispatch_retain(next);
#endif
    dispatch_group_notify(previous, worker, ^{
        block();
        dispatch_group_leave(next);
#if !__has_feature(objc_arc)
        dispatch_release(next);
#endif
    });
#if !__has_feature(objc_arc)
    dispatch_release(previous);
#endif
}

static void rs8_drop_pipelines(void)
{
    rs8_special_close();
    rs8_alpha_drop_pipelines();
    DROP(rs8_mesh_pipeline);
    DROP(rs8_vs_pipeline);
    DROP(rs8_point_pipeline);
    DROP(rs8_point_argb);
    DROP(rs8_point_tint);
    for (unsigned p = 0; p < 2; ++p)
        for (unsigned k = 0; k < RS8_OBJECT_KINDS; ++k) DROP(rs8_object_alt[p][k]);
    for (int i = 0; i < RS8_VARIANTS; ++i) {
        DROP(rs8_render[i]);
        DROP(rs8_large_face[i]);
    }
    for (unsigned i = RS8_ONLY_DXT1; i <= RS8_DIRECT_DXT5; ++i) DROP(rs8_render[i]);
    DROP(rs8_render[RS8_PIXEL20]);
    DROP(rs8_pipelines[RS8_PIXEL20]);
    DROP(rs8_render[RS8_MSAA]);
    DROP(rs8_pipelines[RS8_MSAA]);
    for (int i = 0; i < RS8_VARIANTS; ++i) DROP(rs8_pipelines[i]);
}

void rs8_metal_close(void)
{
    if (rs8_submitted) (void)rs8_metal_complete();
    if (!rs8_tried) return;
    rs8_tried = false;
    rs8_warming = rs8_waiting = 0;
    if (!rs8_build_done()) {
        // The worker retains its own device. Release the partial set
        // after all in-flight Metal calls and before any replacement.
        atomic_fetch_add_explicit(&rs8_generation, 1, memory_order_relaxed);
        rs8_enqueue_build(^{
            @autoreleasepool { rs8_drop_pipelines(); }
        });
    } else rs8_drop_pipelines();
    // The owner may have used these even while other shaders were
    // compiling. No build worker accesses the workspace.
    DROP(rs8_cut_buffer);
    DROP(rs8_alpha_vertices);
#ifdef RS8_VERIFY
    rs8_cuts_prepared = false;
#endif
    DROP(rs8_mesh_data);
    DROP(rs8_mesh_uniforms);
    DROP(rs8_target_image);
    DROP(rs8_output_buffer);
    for (int i = 0; i < RS8Buffers; ++i) DROP(rs8_buffers[i]);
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

static void rs8_compile(id<MTLDevice> device, uint_fast64_t generation)
{
    rs8_compiling = generation;
    if (rs8_cancelled()) return;
    MTLCompileOptions *options = [[MTLCompileOptions alloc] init];
    // Match the CPU's separate multiply/add rounding for depth and filtering.
    options.mathMode = MTLMathModeSafe;
    options.mathFloatingPointFunctions = MTLMathFloatingPointFunctionsPrecise;
    if (device.supportsShaderBarycentricCoordinates)
        options.preprocessorMacros = @{@"RS8_BARYCENTRICS": @1};
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:rs8_program options:options error:&error];
    if (!library && options.preprocessorMacros.count && !rs8_cancelled()) {
        // Older compilers can reject a fragment input on an otherwise
        // capable GPU. Keep the original shader available in that case.
#ifdef RS8_VERIFY
        fprintf(stderr, "RS3D Metal barycentric shader: %.1024s\n",
                error.localizedDescription.UTF8String ?: "compilation failed");
#endif
        options.preprocessorMacros = @{};
        library = [device newLibraryWithSource:rs8_program options:options error:&error];
    }
    DROP(options);
#ifdef RS8_VERIFY
    if (!library && error) fprintf(stderr, "RS3D Metal: %s\n", error.localizedDescription.UTF8String);
#endif
    if (!library) return;
    // GENERAL also covers the narrower 565 and layered specializations.
    // Keep PS 1.x in flight without holding fixed draws on the CPU
    // until the much larger pixel program finishes. The last fixed
    // job acquires the three other slots before publishing all four.
    static const unsigned common[] = {RS8_GENERAL, RS8_EXTENDED, RS8_PIXEL};
    atomic_uint completed = 0;
    atomic_uint *fixed = &completed;
    rs8_build_batch(library, 6, ^(unsigned job) {
        unsigned i = common[job / 2];
        if (job & 1) rs8_build_render(library, i);
        else rs8_pipelines[i] = newPipeline(library, @"rs8Raster", MTLDataTypeUInt, &i);
        if (i == RS8_PIXEL || atomic_fetch_add_explicit(fixed, 1, memory_order_acq_rel) != 3 ||
            !rs8_pipelines[RS8_GENERAL] || rs8_cancelled()) return;
#ifdef RS8_VERIFY
        if (rs8_gate) rs8_gate(rs8_gate_context, 0);
#endif
        atomic_store_explicit(&rs8_fixed, generation, memory_order_release);
#ifdef RS8_VERIFY
        if (rs8_gate) rs8_gate(rs8_gate_context, 1);
#endif
    });
    if (rs8_pipelines[RS8_GENERAL] && !rs8_cancelled()) {
        atomic_store_explicit(&rs8_projected, generation, memory_order_release);
#ifdef RS8_VERIFY
        if (rs8_gate) rs8_gate(rs8_gate_context, 2);
#endif
        static const unsigned variants[] = {
            RS8_PIXEL20, RS8_MSAA, RS8_BASE, RS8_LAYER_565, RS8_BASE_LAYERS,
            RS8_ONLY_DXT1, RS8_ONLY_ARGB, RS8_DXT1_ARGB, RS8_ARGB_TINT, RS8_DIRECT_DXT5
        };
        enum { Count = sizeof variants / sizeof variants[0] };
        rs8_build_batch(library, 2 * Count + RS8_PIXEL, ^(unsigned job) {
            if (job >= 2 * Count) {
                unsigned i = job - 2 * Count;
                rs8_large_face[i] = rs8_object_pipeline(library, @"rs8Vertex", @"rs8UniformFace", i);
                return;
            }
            unsigned i = variants[job / 2];
            if (i == RS8_PIXEL20 || i == RS8_MSAA) {
                if (!rs8_pipelines[RS8_PIXEL]) return;
            } else if (i >= RS8_ONLY_DXT1) {
                if (!(job & 1) || !rs8_render[i == RS8_DIRECT_DXT5 ? RS8_PIXEL : RS8_GENERAL]) return;
            }
            if (job & 1) rs8_build_render(library, i);
            else rs8_pipelines[i] = newPipeline(library, @"rs8Raster", MTLDataTypeUInt, &i);
        });
        if (!rs8_cancelled()) {
            atomic_store_explicit(&rs8_specialized, generation, memory_order_release);
#ifdef RS8_VERIFY
            if (rs8_gate) rs8_gate(rs8_gate_context, 3);
#endif
            if (rs8_render[RS8_GENERAL] && !rs8_cancelled()) rs8_build_mesh(library);
        }
    }
    DROP(library);
}

// Only NPDISP and an enabled Metal device use this path. Move the first
// shader compilation off the audio deadline. Leave all large buffers lazy.
void rs8_metal_warm(void)
{
    if (rs8_tried || !queue) return;
    rs8_tried = true;
    id<MTLDevice> device = queue.device;
    uint_fast64_t generation = atomic_fetch_add_explicit(&rs8_generation, 1, memory_order_relaxed) + 1;
    rs8_warming = rs8_waiting = generation;
    rs8_enqueue_build(^{
        @autoreleasepool { rs8_compile(device, generation); }
    });
}

static void rs8_prepare(void)
{
    if (!rs8_tried) {
        // A draw can follow a reset before the next explicit warm-up.
        if (!rs8_build_done()) {
            if (prepare()) rs8_metal_warm();
            return;
        }
        rs8_tried = true;
        if (prepare()) rs8_compile(queue.device, atomic_load_explicit(&rs8_generation, memory_order_relaxed));
    } else if (!rs8_build_done() &&
               (!rs8_warming || atomic_load_explicit(&rs8_fixed, memory_order_acquire) != rs8_warming)) {
        // Keep drawing on the CPU until this generation has published
        // its fixed-function render and compute pipelines.
        return;
    }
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
                                      width:1024 height:RS8_ROWS mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = MTLTextureUsageRenderTarget;
    rs8_target_image = [rs8_buffers[3] newTextureWithDescriptor:desc offset:0 bytesPerRow:1024 * 8];
}

bool rs8_metal_map(RS8Workspace *map)
{
    @autoreleasepool {
        if (rs8_submitted) return false;
        if (!rs8_buffers[0]) rs8_prepare();
        if (!rs8_buffers[0]) {
            // An unfinished group may still own pipeline slots. Look only
            // at the owner's handle, without a second poll or a wait.
            if (rs8_measure && rs8_building) {
                ++rs8_measure->pending_maps;
                if (!rs8_measure->first_pending) rs8_measure->first_pending = rs8_clock();
            }
            return false;
        }
        if (rs8_measure && !rs8_measure->first_map) rs8_measure->first_map = rs8_clock();
        *map = (RS8Workspace){rs8_buffers[0].contents, rs8_buffers[1].contents,
                              rs8_buffers[2].contents, rs8_buffers[3].contents,
                              rs8_buffers[5].contents, rs8_buffers[4].contents};
        return true;
    }
}

// Even a single-target ps_2_0 compute dispatch needs writable storage
// at buffer(7). Bind one unused word until the first MRT request.
static bool rs8_output_storage(unsigned bytes)
{
    if (rs8_output_buffer.length >= bytes) return true;
    DROP(rs8_output_buffer);
    rs8_output_buffer = [queue.device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    return rs8_output_buffer != nil;
}

uint32_t *rs8_metal_outputs(const RS8Region *r)
{
    @autoreleasepool {
        unsigned bytes = rs8_output_bytes(r);
        if (rs8_submitted || !rs8_buffers[0] || !bytes || !rs8_output_storage(bytes)) return NULL;
        return rs8_output_buffer.contents;
    }
}

static unsigned rs8_variant(const RS8Region *r)
{
    // The PS2 compute kernel also handles fixed function and PS1.
    // It is the only kernel with synchronous attachment storage.
    if (r->mask) return RS8_PIXEL20;
    // Every draw in the batch contributes its requirements. Use
    // specialised sampling only when every stage qualifies.
    unsigned kind;
    // Compile the centre interpolation math out of ordinary draws.
    // The wider ps_2_0 pipeline handles multisampling on its own.
    if (r->features & RS8_POSITION_MASK)
        return r->features & RS8_PIXEL_PROGRAM20 ? RS8_PIXEL20 : RS8_MSAA;
    switch (r->features & ~(RS8_WIDE_TARGET | RS8_WIDE_DEPTH | RS8_RENDER | RS8_PIXEL_STATS)) {
    case 0:
    case RS8_NON_565:                    kind = RS8_BASE; break;
    case RS8_NEEDS_LAYERS:               kind = RS8_LAYER_565; break;
    case RS8_NEEDS_LAYERS | RS8_NON_565: kind = RS8_BASE_LAYERS; break;
    default:
        kind = (r->features & RS8_PIXEL_PROGRAM20) ? RS8_PIXEL20 :
               (r->features & RS8_PIXEL_PROGRAM) ? RS8_PIXEL :
               (r->features & RS8_NEEDS_EXTENDED) ? RS8_EXTENDED : RS8_GENERAL;
        break;
    }
    if (rs8_waiting && (kind == RS8_BASE || kind == RS8_LAYER_565 || kind == RS8_BASE_LAYERS))
        return RS8_GENERAL;
    return kind;
}

// Raw submitters must also avoid the optional slots, even if they do
// not use the queue's early CPU path.
static bool rs8_region_ready(const RS8Region *r)
{
    return !rs8_metal_specializing() ||
           (!r->mask && !(r->features & (RS8_PIXEL_PROGRAM20 | RS8_POSITION_MASK)) &&
            (!(r->features & RS8_PIXEL_PROGRAM) || !rs8_metal_pixel_pending()));
}

// PCI uses compute for the per-board counters. The integrated device
// can collect its optional Glide counters in the render pass.
bool rs8_metal_triangles(const RS8Region *r)
{
    return !rs8_large_region(r) && rs8_target_image && rs8_region_ready(r) && rs8_render[rs8_variant(r)] && r->cards == 1;
}

// Mixing fixed texture stages and pixel programs in a single render pass
// must not force all fragments through the largest shader. Changing the
// pipeline preserves tile memory, draw order and the original vertex IDs.
#ifdef RS8_VERIFY
static unsigned rs8_projected_mask;
unsigned rs8_metal_projected_formats(void) { return rs8_projected_mask; }
#endif
static unsigned rs8_material_pipeline(const RS8Material *m, unsigned fallback, const RS8Region *r)
{
    // A projected draw in a mixed mesh pass still needs the AA variant.
    if (rs8_waiting || (r->features & RS8_POSITION_MASK)) return fallback;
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
        if (rs8_extended_format(im->format)) flags |= RS8_NEEDS_EXTENDED;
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
    if (rs8_waiting || kind >= RS8_VARIANTS || !rs8_large_face[kind] || r->faces > 256 || r->width * r->height < 65536) return false;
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
    [encoder setViewport:(MTLViewport){-1536.0 - r->left, -1536.0 - r->top, 4096, 4096, 0, 1}];
    if (!rs8_set_scissor(encoder, r, r->scissor, r->left, r->top, r->width, r->height)) {
        [encoder endEncoding];
        return rs8_execute(command, start, defer);
    }
    [encoder setVertexBuffer:rs8_buffers[0] offset:0 atIndex:0];
    for (unsigned i = 0; i < 3; ++i) [encoder setFragmentBuffer:rs8_buffers[i] offset:0 atIndex:i];
    [encoder setFragmentBuffer:rs8_buffers[4] offset:0 atIndex:10];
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
    } else if (kind == RS8_PIXEL20 || kind == RS8_PIXEL || kind == RS8_EXTENDED || kind == RS8_GENERAL) {
        const RS8Face *faces = rs8_buffers[0].contents;
        const RS8Material *materials = rs8_buffers[1].contents;
        // The allocator appends one material for each nonempty draw.
        unsigned last = faces[r->faces - 1].material;
        unsigned first = 0, variant = rs8_material_pipeline(materials, kind, r);
        for (unsigned i = 1; i <= last; ++i) {
            unsigned next = rs8_material_pipeline(materials + i, kind, r);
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
            r->width > RS8_LARGE || r->left > RS8_LARGE - r->width ||
            r->height > RS8_LARGE || r->top > RS8_LARGE - r->height || (r->cards != 1 && r->cards != 2) ||
            (rs8_large_region(r) && (r->cards != 1 || (r->features & (RS8_RENDER | RS8_POSITION_MASK | RS8_LEGACY_MSAA)))))
            return false;
        if ((r->features & RS8_PIXEL_STATS) && r->cards != 1) return false;
        if (!rs8_region_ready(r)) return false;
        unsigned kind = rs8_variant(r);
        if (r->mask && (r->cards != 1 || defer || !rs8_output_bytes(r) ||
                        rs8_output_buffer.length < rs8_output_bytes(r) || (r->features & RS8_RENDER))) return false;
        if (r->features & RS8_RENDER) {
            if (r->features & RS8_PIXEL_STATS) memset(rs8_buffers[4].contents, 0, rs8_sizes[4]);
            memset(counters, 0, RS8_METRICS * sizeof *counters);
            return rs8_render_run(r, kind, defer);
        }
        id<MTLComputePipelineState> chosen = rs8_pipelines[kind];
#ifndef RS8_VERIFY
        if (!chosen && kind != RS8_EXTENDED && kind != RS8_PIXEL && kind != RS8_PIXEL20 && kind != RS8_MSAA)
            chosen = rs8_pipelines[RS8_GENERAL];
#endif
        if (!chosen) return false;
        if (kind == RS8_PIXEL20 && !rs8_output_storage(sizeof(uint32_t))) return false;
        memset(rs8_buffers[4].contents, 0, RS8_METRICS * sizeof *counters);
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
        memcpy(counters, rs8_buffers[4].contents, RS8_METRICS * sizeof *counters);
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
