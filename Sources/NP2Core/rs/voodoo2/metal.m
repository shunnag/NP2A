// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// One thread owns a pixel from the full clear to the last primitive.
// Ordered bins preserve equal-Z ties without per-pixel atomics or a
// floating point depth conversion. Only private scratch buffers are shared.
#include "metal.h"

#if defined(__APPLE__) && defined(__aarch64__)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#define MSL(...) @#__VA_ARGS__
static NSString *const program = @"#include <metal_stdlib>\n" MSL(
    using namespace metal;
    struct Surface { uint width, height, stride, step, rgb, z; };
    struct Triangle { int2 a,b,c; int start[4], dx[4], dy[4]; };

    inline bool covers(int2 a, int2 b, int2 p) {
        int2 d = b-a, r = p-a;
        return d.x*r.y - d.y*r.x >= (d.y > 0 || (d.y == 0 && d.x <= 0));
    }

    inline int channel(device const Triangle& t, int2 d, int k) {
        uint v = uint(t.start[k])*16u + uint(t.dx[k])*uint(d.x) + uint(t.dy[k])*uint(d.y);
        return clamp(as_type<int>(v) >> 16, 0, 255);
    }

    kernel void raster(device const Triangle* triangles [[buffer(0)]],
                       device const uint* bins [[buffer(1)]],
                       device const ushort* indices [[buffer(2)]],
                       device ushort* color [[buffer(3)]],
                       device ushort* depth [[buffer(4)]],
                       device atomic_uint* counters [[buffer(5)]],
                       constant Surface& s [[buffer(6)]],
                       uint2 xy [[thread_position_in_grid]]) {
        if (xy.x >= s.width || xy.y >= s.height) return;
        uint tile = (xy.y >> 4)*((s.width + 15) >> 4) + (xy.x >> 4);
        uint first = bins[tile], end = bins[tile+1], parity = xy.y & (s.step-1);
        int2 p = int2(xy)*16+8;
        ushort rgb = ushort(s.rgb);
        uint z = s.z, drawn = 0, rejected = 0;
        for (uint j = first; j < end; ++j) {
            uint i = indices[j];
            device const Triangle& t = triangles[i];
            if (!(covers(t.a,t.b,p) && covers(t.b,t.c,p) && covers(t.c,t.a,p))) continue;
            int2 d = p-t.a;
            long plane = long(t.start[3])*16 + long(t.dx[3])*d.x + long(t.dy[3])*d.y;
            uint sample = uint(clamp(plane >> 16, 0L, 65535L));
            if (sample >= z) {
                ++rejected;
                continue;
            }
            ++drawn;
            z = sample;
            rgb = ushort(((channel(t,d,0) >> 3) << 11) | ((channel(t,d,1) >> 2) << 5) |
                         (channel(t,d,2) >> 3));
            uint hit = simd_or(1u << parity);
            if (simd_is_first()) atomic_fetch_or_explicit(counters+4+i, hit, memory_order_relaxed);
        }
        uint row = s.step == 2 ? (xy.y >> 1) + parity*((s.height+1) >> 1) : xy.y;
        uint offset = row*s.stride + xy.x;
        color[offset] = rgb;
        depth[offset] = ushort(z);
        for (uint i = 0; i < s.step; ++i) {
            uint passed = simd_sum(i == parity ? drawn : 0u);
            uint skipped = simd_sum(i == parity ? rejected : 0u);
            if (simd_is_first()) {
                if (passed) atomic_fetch_add_explicit(counters+i, passed, memory_order_relaxed);
                if (skipped) atomic_fetch_add_explicit(counters+2+i, skipped, memory_order_relaxed);
            }
        }
    }
);
#undef MSL
_Static_assert(sizeof(RSv2Surface) == 24 && sizeof(RSv2Triangle) == 72, "Metal layout");

enum { Tiles = 64 * 48, MaxRefs = 256 * 1024, Pixels = 1024 * 768, Buffers = 6 };
static id<MTLCommandQueue> queue;
static id<MTLCommandBuffer> pending;
static id<MTLComputePipelineState> pipeline;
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
    for (int i = 0; i < Buffers; ++i) DROP(buffers[i]);
    attempted = false;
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
    id<MTLLibrary> lib = [device newLibraryWithSource:program options:nil error:NULL];
    id<MTLFunction> fn = [lib newFunctionWithName:@"raster"];
    if (fn) pipeline = [device newComputePipelineStateWithFunction:fn error:NULL];
    DROP(fn);
    DROP(lib);
    if (pipeline && pipeline.maxTotalThreadsPerThreadgroup >= 256) {
        const unsigned sizes[Buffers] = {
            sizeof(RSv2Triangle)*RS_V2_TRIANGLES, (Tiles+1)*4, MaxRefs*2,
            Pixels*2, Pixels*2, (4+RS_V2_TRIANGLES)*4
        };
        unsigned i = 0;
        for (; i < Buffers; ++i) {
            buffers[i] = [device newBufferWithLength:sizes[i] options:MTLResourceStorageModeShared];
            if (!buffers[i]) break;
        }
        if (i == Buffers) queue = [device newCommandQueue];
    }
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

bool rs_v2_metal_submit(const RSv2Surface *s, const RSv2Triangle *tris, unsigned n)
{
    @autoreleasepool {
        if (pending || !n || n > RS_V2_TRIANGLES || s->width > s->stride || s->stride > 1024 ||
            s->height > 768 || !s->width || !s->height || (s->step != 1 && s->step != 2) ||
            !prepare() || !bin(s, tris, n)) return false;
        memcpy(buffers[0].contents, tris, n * sizeof *tris);
        uint32_t *counters = buffers[5].contents;
        memset(counters, 0, (n+4)*sizeof *counters);
        id<MTLCommandBuffer> command = [queue commandBuffer];
        id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
        if (!encoder) return false;
        [encoder setComputePipelineState:pipeline];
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
            for (unsigned k = 0; k < n; ++k) out->written[i] += (counters[4+k] >> i) & 1;
        }
        return true;
    }
}
#else
bool rs_v2_metal_available(void) { return false; }
void rs_v2_metal_close(void) {}
bool rs_v2_metal_submit(const RSv2Surface *s, const RSv2Triangle *tris, unsigned n)
{
    (void)s; (void)tris; (void)n;
    return false;
}
bool rs_v2_metal_finish(unsigned cards, unsigned n, RSv2Result *out)
{
    (void)cards; (void)n; (void)out;
    return false;
}
#endif
