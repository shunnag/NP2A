// Host side for large RS3D fixed-function draws. Reuse the PCI device's
// queue, but allocate independent shared buffers only on first use.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "shader8.h"

static const unsigned rs8_sizes[] = {
    RS8_GROUP * sizeof(RS8Face), RS8_MATERIALS * sizeof(RS8Material),
    RS8_SNAPSHOT, RS8_PIXELS * sizeof(uint32_t), RS8_METRICS * sizeof(uint32_t),
    RS8_BINS * sizeof(uint32_t)
};
enum { RS8Buffers = sizeof(rs8_sizes) / sizeof(*rs8_sizes) };
static id<MTLBuffer> rs8_buffers[RS8Buffers];
enum { RS8_GENERAL, RS8_DXT, RS8_BASE, RS8_VARIANTS };
static id<MTLComputePipelineState> rs8_pipelines[RS8_VARIANTS];
static bool rs8_compiled[RS8_VARIANTS];
static id<MTLLibrary> rs8_library;
static bool rs8_tried;

void rs8_metal_close(void)
{
    for (int i = 0; i < RS8Buffers; ++i) DROP(rs8_buffers[i]);
    for (int i = 0; i < RS8_VARIANTS; ++i) {
        DROP(rs8_pipelines[i]);
        rs8_compiled[i] = false;
    }
    DROP(rs8_library);
    rs8_tried = false;
}

static id<MTLComputePipelineState> rs8_pipeline(unsigned kind)
{
    if (!rs8_compiled[kind]) {
        rs8_compiled[kind] = true;
        rs8_pipelines[kind] = newPipeline(rs8_library, @"rs8Raster", MTLDataTypeUInt, &kind);
    }
    return rs8_pipelines[kind];
}

static void rs8_prepare(void)
{
    rs8_tried = true;
    if (!prepare()) return;
    MTLCompileOptions *options = [[MTLCompileOptions alloc] init];
    // Match the CPU's separate multiply/add rounding for depth and filtering.
    options.mathMode = MTLMathModeSafe;
    options.mathFloatingPointFunctions = MTLMathFloatingPointFunctionsPrecise;
    NSError *error = nil;
    rs8_library = [queue.device newLibraryWithSource:rs8_program options:options error:&error];
    DROP(options);
    if (!rs8_pipeline(RS8_GENERAL)) {
#ifdef RS8_VERIFY
        if (error) fprintf(stderr, "RS3D Metal: %s\n", error.localizedDescription.UTF8String);
#endif
        DROP(rs8_library);
        return;
    }
    for (unsigned i = 0; i < RS8Buffers; ++i) {
        rs8_buffers[i] = [queue.device newBufferWithLength:rs8_sizes[i] options:MTLResourceStorageModeShared];
        if (!rs8_buffers[i]) {
            rs8_metal_close();
            rs8_tried = true;
            return;
        }
    }
}

bool rs8_metal_map(RS8Workspace *map)
{
    @autoreleasepool {
        if (!rs8_tried) rs8_prepare();
        if (!rs8_pipelines[RS8_GENERAL]) return false;
        *map = (RS8Workspace){rs8_buffers[0].contents, rs8_buffers[1].contents,
                              rs8_buffers[2].contents, rs8_buffers[3].contents,
                              rs8_buffers[5].contents};
        return true;
    }
}

bool rs8_metal_run(const RS8Region *r, uint32_t counters[RS8_METRICS])
{
    @autoreleasepool {
        if ((r->tiled && r->tiled != 3 && r->tiled != 4) || !rs8_pipelines[RS8_GENERAL] ||
            !r->faces || r->faces > RS8_GROUP || !r->width || !r->height ||
            r->width > 1024 || r->left > 1024 - r->width ||
            r->height > 768 || r->top > 768 - r->height || (r->cards != 1 && r->cards != 2))
            return false;
        // The zero mask is valid only if every material has at most
        // one stage and samples level zero. Never reorder the batch.
        unsigned kind = (r->features & RS8_NEEDS_DXT) ? RS8_DXT :
                         !r->features ? RS8_BASE : RS8_GENERAL;
        id<MTLComputePipelineState> chosen = rs8_pipeline(kind);
#ifndef RS8_VERIFY
        if (!chosen && kind == RS8_BASE) chosen = rs8_pipelines[RS8_GENERAL];
#endif
        if (!chosen) return false;
        memset(rs8_buffers[4].contents, 0, rs8_sizes[4]);
        id<MTLCommandBuffer> command = [queue commandBuffer];
        id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
        if (!encoder) return false;
        [encoder setComputePipelineState:chosen];
        for (unsigned i = 0; i < RS8Buffers; ++i) [encoder setBuffer:rs8_buffers[i] offset:0 atIndex:i];
        [encoder setBytes:r length:sizeof *r atIndex:RS8Buffers];
        unsigned edge = r->tiled == 3 ? 8 : 16;
        [encoder dispatchThreads:MTLSizeMake(r->width, r->height, 1)
            threadsPerThreadgroup:MTLSizeMake(edge, edge, 1)];
        [encoder endEncoding];
        [command commit];
        [command waitUntilCompleted];
        if (command.status != MTLCommandBufferStatusCompleted) return false;
        memcpy(counters, rs8_buffers[4].contents, rs8_sizes[4]);
        return true;
    }
}
