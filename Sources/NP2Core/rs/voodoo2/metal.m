// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// One thread owns a pixel from the full clear to the last primitive.
// Ordered bins preserve equal-Z ties without per-pixel atomics or a
// floating point depth conversion. Only private scratch buffers are shared.
#include "metal.h"
#include "gpu8.h"

#if defined(__APPLE__) && defined(__aarch64__)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#define MSL(...) @#__VA_ARGS__
static NSString *const program = @"#include <metal_stdlib>\n" MSL(
    using namespace metal;
    constant bool textured [[function_constant(0)]];
    struct Surface { uint width, height, stride, step, rgb, z, mode, zMask, combine, masked; };
    struct Triangle { int2 a,b,c; int start[4], dx[4], dy[4]; };
    struct Color { int start[3], dx[3], dy[3]; };

    inline bool covers(int2 a, int2 b, int2 p) {
        int2 d = b-a, r = p-a;
        return d.x*r.y - d.y*r.x >= (d.y > 0 || (d.y == 0 && d.x <= 0));
    }

    template<typename T> inline int channel(device const T& t, int2 d, int k) {
        uint v = uint(t.start[k])*16u + uint(t.dx[k])*uint(d.x) + uint(t.dy[k])*uint(d.y);
        return clamp(as_type<int>(v) >> 16, 0, 255);
    }

    inline long numerator(device const Triangle& t, int2 d, int k) {
        return long(t.start[k])*16 + long(t.dx[k])*d.x + long(t.dy[k])*d.y;
    }

    // 1/W is strictly positive. A shared reciprocal supplies only a
    // candidate. An exact remainder certifies floor(n/w) even for a
    // negative numerator or an estimate on a texel boundary. At the
    // allowed extrema |q*w| < 2^57, |n| <= 2^55 (see v2_tex_setup).
    inline long project(long s, long w, float scale) {
        long n = s * 1048576L;
        float estimate = float(s) * scale;
        if (abs(estimate) < 4194304.0f) {
            long q = long(int(estimate));
            long rem = n - q*w;
            if (rem >= -w && rem < w*2) return q + long(rem >= w) - long(rem < 0);
        }
        return n >= 0 ? n / w : -1L - ((-1L - n) / w);
    }

    inline uint axis(long p, uint edge) {
        return edge ? uint(clamp(p, 0L, 255L)) : uint(p) & 255u;
    }

    inline uint3 expand565(uint p) {
        uint3 c = uint3(p >> 11, (p >> 5) & 63u, p & 31u);
        return (c << uint3(3,2,3)) | (c >> uint3(2,4,2));
    }

    inline uint3 texel(device const Triangle& t, int2 d, uint mode, device const ushort* pixels) {
        long u = numerator(t,d,0), v = numerator(t,d,1);
        if (mode & 1u) {
            long w = numerator(t,d,2);
            if (w <= 0) u = v = 0;
            else {
                float scale = 1048576.0f / float(w);
                u = project(u,w,scale);
                v = project(v,w,scale);
            }
        } else {
            u >>= 14;
            v >>= 14;
        }
        uint cx = mode & 64u, cy = mode & 128u;
        if (!(mode & 6u)) return expand565(pixels[axis(v >> 8,cy)*256 + axis(u >> 8,cx)]);
        u -= 128;
        v -= 128;
        uint l = axis(u >> 8,cx), r = axis((u >> 8)+1,cx);
        uint a = axis(v >> 8,cy)*256, b = axis((v >> 8)+1,cy)*256;
        uint x = uint(u)&255u, y = uint(v)&255u;
        uint3 upper = expand565(pixels[a+l])*(256-x) + expand565(pixels[a+r])*x;
        uint3 lower = expand565(pixels[b+l])*(256-x) + expand565(pixels[b+r])*x;
        return (upper*(256-y) + lower*y) >> 16;
    }

    kernel void raster(device const Triangle* triangles [[buffer(0)]],
                       device const uint* bins [[buffer(1)]],
                       device const ushort* indices [[buffer(2)]],
                       device ushort* color [[buffer(3)]],
                       device ushort* depth [[buffer(4)]],
                       device atomic_uint* counters [[buffer(5)]],
                       constant Surface& s [[buffer(6)]],
                       device const ushort* pixels [[buffer(7)]],
                       device const Color* colors [[buffer(8)]],
                       uint2 xy [[thread_position_in_grid]]) {
        if (xy.x >= s.width || xy.y >= s.height) return;
        uint tile = (xy.y >> 4)*((s.width + 15) >> 4) + (xy.x >> 4);
        uint first = bins[tile], end = bins[tile+1], parity = xy.y & (s.step-1);
        int2 p = int2(xy)*16+8;
        ushort rgb = ushort(s.rgb);
        uint z = s.z, drawn = 0, rejected = 0, masked = 0, visible = ~0u;
        bool skip = (s.masked >> ((xy.y & 3u)*8u + 7u - (xy.x & 7u))) & 1u;
        for (uint j = first; j < end; ++j) {
            uint i = indices[j];
            device const Triangle& t = triangles[i];
            if (!(covers(t.a,t.b,p) && covers(t.b,t.c,p) && covers(t.c,t.a,p))) continue;
            if (skip) {
                ++masked;
                continue;
            }
            int2 d = p-t.a;
            long plane = numerator(t,d,3);
            uint sample = uint(clamp(plane >> 16, 0L, 65535L));
            uint relation = sample < z ? 1u : sample > z ? 4u : 2u;
            if (!(relation & s.zMask)) {
                ++rejected;
                continue;
            }
            ++drawn;
            z = sample;
            if (textured) visible = i;
            else rgb = ushort(((channel(t,d,0) >> 3) << 11) | ((channel(t,d,1) >> 2) << 5) |
                              (channel(t,d,2) >> 3));
            uint hit = simd_or(1u << parity);
            if (simd_is_first()) atomic_fetch_or_explicit(counters+6+i, hit, memory_order_relaxed);
        }
        if (textured && visible != ~0u) {
            device const Triangle& t = triangles[visible];
            int2 d = p-t.a;
            uint3 c = texel(t,d,s.mode,pixels);
            if (s.combine) {
                device const Color& v = colors[visible];
                uint3 shade = uint3(channel(v,d,0), channel(v,d,1), channel(v,d,2));
                c = (s.combine == 1u ? c * (shade + 1u) : shade * (c + 1u)) >> 8;
            }
            rgb = ushort(((c.r >> 3) << 11) | ((c.g >> 2) << 5) | (c.b >> 3));
        }
        uint row = s.step == 2 ? (xy.y >> 1) + parity*((s.height+1) >> 1) : xy.y;
        uint offset = row*s.stride + xy.x;
        color[offset] = rgb;
        depth[offset] = ushort(z);
        for (uint i = 0; i < s.step; ++i) {
            uint passed = simd_sum(i == parity ? drawn : 0u);
            uint skipped = simd_sum(i == parity ? rejected : 0u);
            uint holes = simd_sum(i == parity ? masked : 0u);
            if (simd_is_first()) {
                if (passed) atomic_fetch_add_explicit(counters+i, passed, memory_order_relaxed);
                if (skipped) atomic_fetch_add_explicit(counters+2+i, skipped, memory_order_relaxed);
                if (holes) atomic_fetch_add_explicit(counters+4+i, holes, memory_order_relaxed);
            }
        }
    }
);
#undef MSL
_Static_assert(sizeof(RSv2Surface) == 40 && sizeof(RSv2Triangle) == 72 &&
               sizeof(RSv2Color) == 36, "Metal layout");
enum { ColorOffset = sizeof(RSv2Triangle) * RS_V2_TRIANGLES };

enum { Tiles = 64 * 48, MaxRefs = 256 * 1024, Pixels = 1024 * 768, Buffers = 6 };
static id<MTLCommandQueue> queue;
static id<MTLCommandBuffer> pending;
static id<MTLComputePipelineState> pipeline, texturedPipeline;
static id<MTLBuffer> texels;
static bool triedBuffers;
static id<MTLBuffer> buffers[Buffers];
static bool attempted;

#if __has_feature(objc_arc)
#define DROP(x) (x) = nil
#else
#define DROP(x) do { [(x) release]; (x) = nil; } while (0)
#endif

void rs_v2_metal_close(void)
{
    DROP(pending);
    DROP(queue);
    DROP(pipeline);
    DROP(texturedPipeline);
    DROP(texels);
    triedBuffers = false;
    for (int i = 0; i < Buffers; ++i) DROP(buffers[i]);
    attempted = false;
}

// Specialize RGB and texture paths separately. The draw is opaque, so
// an occluded texel never needs a divide or a bilinear fetch. We still
// process every depth test and retain the chip's fragment statistics.
static id<MTLComputePipelineState> newPipeline(id<MTLLibrary> library, NSString *kernel, MTLDataType type, const void *setting)
    __attribute__((ns_returns_retained));
static id<MTLComputePipelineState> newPipeline(id<MTLLibrary> library, NSString *kernel, MTLDataType type, const void *setting)
{
    MTLFunctionConstantValues *values = [[MTLFunctionConstantValues alloc] init];
    [values setConstantValue:setting type:type atIndex:0];
    id<MTLFunction> fn = [library newFunctionWithName:kernel constantValues:values error:NULL];
    DROP(values);
    id<MTLComputePipelineState> result = nil;
    if (fn) result = [library.device newComputePipelineStateWithFunction:fn error:NULL];
    DROP(fn);
    if (result.maxTotalThreadsPerThreadgroup < 256) DROP(result);
    return result;
}

static bool prepare(void)
{
    if (attempted) return queue != nil;
    attempted = true;
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device.hasUnifiedMemory || ![device supportsFamily:MTLGPUFamilyApple7]) {
        DROP(device);
        return false;
    }
    id<MTLLibrary> library = [device newLibraryWithSource:program options:nil error:NULL];
    const bool shaded = false, textured = true;
    pipeline = newPipeline(library, @"raster", MTLDataTypeBool, &shaded);
    if (pipeline) {
        texturedPipeline = newPipeline(library, @"raster", MTLDataTypeBool, &textured);
        queue = [device newCommandQueue];
    }
    DROP(library);
    DROP(device);
    if (!queue) {
        rs_v2_metal_close();
        attempted = true;
    }
    return queue != nil;
}

bool rs_v2_metal_available(void)
{
    @autoreleasepool {
        return prepare();
    }
}

// A card may be installed but idle for the whole session. Keep the
// larger shared buffers lazy, and do not retry failed allocations per draw.
static bool allocateBuffers(void)
{
    if (triedBuffers) return buffers[Buffers-1] != nil;
    triedBuffers = true;
    const unsigned sizes[Buffers] = {
        ColorOffset + sizeof(RSv2Color)*RS_V2_TRIANGLES, (Tiles+1)*4, MaxRefs*2,
        Pixels*2, Pixels*2, (6+RS_V2_TRIANGLES)*4
    };
    for (unsigned i = 0; i < Buffers; ++i) {
        buffers[i] = [queue.device newBufferWithLength:sizes[i] options:MTLResourceStorageModeShared];
        if (!buffers[i]) {
            while (i) {
                --i;
                DROP(buffers[i]);
            }
            return false;
        }
    }
    return true;
}

static bool bin(const RSv2Surface *s, const RSv2Triangle *tris, unsigned n)
{
    // Count tile references, compute prefix sums, then fill each bin
    // in FIFO order. The caller already bounded coordinates to the view.
    typedef struct { uint8_t l,t,r,b; } Bounds;
    Bounds bounds[RS_V2_TRIANGLES];
    uint32_t cursor[Tiles];
    unsigned columns = (s->width+15)/16;
    unsigned tiles = columns * ((s->height+15)/16);
    memset(cursor, 0, tiles * sizeof *cursor);
    unsigned total = 0;
    for (unsigned i = 0; i < n; ++i) {
        const RSv2Triangle *p = tris+i;
        unsigned l = MIN(p->x0, MIN(p->x1, p->x2)) >> 8;
        unsigned t = MIN(p->y0, MIN(p->y1, p->y2)) >> 8;
        unsigned r = (MAX(p->x0, MAX(p->x1, p->x2))+255) >> 8;
        unsigned b = (MAX(p->y0, MAX(p->y1, p->y2))+255) >> 8;
        if (l > r || r > columns || t > b || b > (s->height+15)/16) return false;
        total += (r-l)*(b-t);
        if (total > MaxRefs) return false;
        bounds[i] = (Bounds){l,t,r,b};
        for (unsigned y = t; y < b; ++y) for (unsigned x = l; x < r; ++x)
            cursor[y*columns+x]++;
    }
    uint32_t *bins = buffers[1].contents;
    uint16_t *indices = buffers[2].contents;
    bins[0] = 0;
    for (unsigned i = 0; i < tiles; ++i) {
        bins[i+1] = bins[i] + cursor[i];
        cursor[i] = bins[i];
    }
    for (unsigned i = 0; i < n; ++i) {
        Bounds p = bounds[i];
        for (unsigned y = p.t; y < p.b; ++y) for (unsigned x = p.l; x < p.r; ++x)
            indices[cursor[y*columns+x]++] = (uint16_t)i;
    }
    return true;
}

bool rs_v2_metal_submit(const RSv2Surface *s, const RSv2Triangle *tris, unsigned n,
                        const uint16_t *image, const RSv2Color *colors)
{
    @autoreleasepool {
        if (pending || !n || n > RS_V2_TRIANGLES || s->width > s->stride || s->stride > 1024 ||
            s->combine > 2 || (s->combine && (!s->texture_mode || !colors)) ||
            s->z_mask > 7 || s->height > 768 || !s->width || !s->height || (s->step != 1 && s->step != 2) ||
            !prepare() || !allocateBuffers() || !bin(s, tris, n)) return false;
        if (s->texture_mode) {
            if (!image || !texturedPipeline) return false;
            if (!texels) {
                texels = [queue.device newBufferWithLength:RS_V2_TEXELS * sizeof(*image)
                                                   options:MTLResourceStorageModeShared];
                if (!texels) {
                    DROP(texturedPipeline);
                    return false;
                }
            }
            memcpy(texels.contents, image, RS_V2_TEXELS * sizeof(*image));
        }
        memcpy(buffers[0].contents, tris, n * sizeof *tris);
        if (s->combine) memcpy((uint8_t *)buffers[0].contents + ColorOffset, colors, n * sizeof *colors);
        uint32_t *counters = buffers[5].contents;
        memset(counters, 0, (n+6)*sizeof *counters);
        id<MTLCommandBuffer> command = [queue commandBuffer];
        id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
        if (!encoder) return false;
        [encoder setComputePipelineState:s->texture_mode ? texturedPipeline : pipeline];
        if (s->texture_mode) {
            [encoder setBuffer:texels offset:0 atIndex:7];
            [encoder setBuffer:buffers[0] offset:ColorOffset atIndex:8];
        }
        for (unsigned i = 0; i < Buffers; ++i) [encoder setBuffer:buffers[i] offset:0 atIndex:i];
        [encoder setBytes:s length:sizeof *s atIndex:Buffers];
        [encoder dispatchThreads:MTLSizeMake(s->width, s->height, 1)
            threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
        [encoder endEncoding];
#if __has_feature(objc_arc)
        pending = command;
#else
        pending = [command retain];
#endif
        [command commit];
        return true;
    }
}

bool rs_v2_metal_finish(unsigned cards, unsigned n, RSv2Result *out)
{
    @autoreleasepool {
        if (!pending) return false;
        if (pending.status != MTLCommandBufferStatusCompleted) [pending waitUntilCompleted];
        bool ok = pending.status == MTLCommandBufferStatusCompleted;
        DROP(pending);
        if (!ok) {
            rs_v2_metal_close();
            attempted = true;
            return false;
        }
        const uint32_t *counters = buffers[5].contents;
        *out = (RSv2Result){.color = buffers[3].contents, .depth = buffers[4].contents};
        for (unsigned i = 0; i < cards; ++i) {
            out->drawn[i] = counters[i];
            out->rejected[i] = counters[2+i];
            out->masked[i] = counters[4+i];
            for (unsigned k = 0; k < n; ++k) out->written[i] += (counters[6+k] >> i) & 1;
        }
        return true;
    }
}

#include "metal8.h"
#else
void rs8_metal_warm(void) {}
void rs8_metal_close(void) {}
bool rs8_metal_pixel_pending(void) { return false; }
bool rs8_metal_specializing(void) { return false; }
bool rs8_metal_triangles(const RS8Region *r) { (void)r; return false; }
bool rs8_metal_mesh_map(RS8MeshArena *a) { (void)a; return false; }
bool rs8_metal_mesh_run(const RS8MeshDraw *draw, unsigned count, const RS8Region *region)
{
    (void)draw; (void)count; (void)region;
    return false;
}
bool rs8_metal_submit(const RS8MeshDraw *draw, unsigned count, const RS8Region *region)
{
    (void)draw; (void)count; (void)region;
    return false;
}
bool rs8_metal_busy(void) { return false; }
bool rs8_metal_complete(void) { return false; }
void rs8_metal_measure(RS8MetalTiming *out) { (void)out; }
uint32_t *rs8_metal_outputs(const RS8Region *r) { (void)r; return NULL; }
bool rs8_metal_map(RS8Workspace *map) { (void)map; return false; }
bool rs8_metal_run(const RS8Region *r, uint32_t counters[RS8_METRICS])
{
    (void)r; (void)counters;
    return false;
}
bool rs_v2_metal_available(void) { return false; }
void rs_v2_metal_close(void) {}
bool rs_v2_metal_submit(const RSv2Surface *s, const RSv2Triangle *tris, unsigned n,
                        const uint16_t *image, const RSv2Color *colors)
{
    (void)s; (void)tris; (void)n; (void)image; (void)colors;
    return false;
}
bool rs_v2_metal_finish(unsigned cards, unsigned n, RSv2Result *out)
{
    (void)cards; (void)n; (void)out;
    return false;
}
#endif
