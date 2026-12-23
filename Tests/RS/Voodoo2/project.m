/* Compare the exact production projection shader against signed CPU floor.
 * This executable has its own copy of the shader and no guest data.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#import "metal.m"
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>

static uint64_t next_value(uint64_t *state)
{
    return *state = *state * 2862933555777941757ULL + 3037000493;
}

int main(void)
{
    @autoreleasepool {
        if (!rs_v2_metal_available()) return 1;
        id<MTLDevice> device = queue.device;
        NSString *check = [program stringByAppendingString:
            @"\nkernel void division(device const long2* input [[buffer(0)]],"
             "device long* output [[buffer(1)]], uint i [[thread_position_in_grid]]) {"
             "long2 p=input[i]; output[i]=project(p.x,p.y,1048576.0f/float(p.y)); }"];
        NSError *error = nil;
        id<MTLLibrary> lib = [device newLibraryWithSource:check options:nil error:&error];
        id<MTLFunction> fn = [lib newFunctionWithName:@"division"];
        id<MTLComputePipelineState> op = fn ? [device newComputePipelineStateWithFunction:fn error:&error] : nil;
        if (!op || op.maxTotalThreadsPerThreadgroup < 256) {
            fprintf(stderr, "Metal projection: %s\n", error.localizedDescription.UTF8String ?: "unavailable");
            return 1;
        }
        enum { Count = 1 << 20 };
        id<MTLBuffer> input = [device newBufferWithLength:Count*16 options:MTLResourceStorageModeShared];
        id<MTLBuffer> output = [device newBufferWithLength:Count*8 options:MTLResourceStorageModeShared];
        if (!input || !output) return 1;
        uint64_t state = 1325;
        int64_t *pairs = input.contents;
        for (unsigned i = 0; i < Count; ++i) {
            int64_t s = (int64_t)(next_value(&state) >> 28) - (1LL << 35);
            int64_t w = (next_value(&state) >> 29) + 1;
            const int64_t near = (int64_t)((i / 8) % 3) - 1;
            switch (i % 8) {
            case 0: w = 1; break; // force the long division for large quotients
            case 1: w = 1LL << (i / 8 % 35); break;
            case 2: w = 1LL << 22; s = (1LL << 24) + near; break;
            case 3: w = 1LL << 22; s = -(1LL << 24) + near; break;
            case 4: s = near; break;
            case 5: s = (i & 8) ? -(1LL << 35) : ((1LL << 35)-16); w = (1LL << 35)-16; break;
            case 6: w = ((w >> 21)+1) << 20; s = (s / (w >> 20)) * (w >> 20) + near; break;
            }
            pairs[2*i] = s;
            pairs[2*i+1] = w;
        }
        id<MTLCommandBuffer> command = [queue commandBuffer];
        id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
        [encoder setComputePipelineState:op];
        [encoder setBuffer:input offset:0 atIndex:0];
        [encoder setBuffer:output offset:0 atIndex:1];
        [encoder dispatchThreads:MTLSizeMake(Count,1,1) threadsPerThreadgroup:MTLSizeMake(256,1,1)];
        [encoder endEncoding];
        [command commit];
        [command waitUntilCompleted];
        if (command.status != MTLCommandBufferStatusCompleted) return 1;
        int64_t *result = output.contents;
        for (unsigned i = 0; i < Count; ++i) {
            int64_t n = pairs[2*i]*1048576, w = pairs[2*i+1];
            int64_t ref = n / w - (n % w < 0);
            if (result[i] != ref) {
                fprintf(stderr, "Projection %u: %" PRId64 " / %" PRId64 ", expected %" PRId64
                        ", got %" PRId64 "\n", i, n, w, ref, result[i]);
                return 1;
            }
        }
        // Also exercise the complete texture sampler at W > 0, W == 0,
        // W < 0 on adjacent pixels. Same projection as texture-test.inc.
        static const uint16_t pixels[RS_V2_TEXELS] = {0xf800, 0x07e0};
        RSv2Triangle tri = {.x1 = 4*16, .y2 = 4*16,
                            .start = {1 << 17, 0, 3 << 28, 5 << 12},
                            .dx = {0, 0, -(1 << 29), 0}};
        for (unsigned cards = 1; cards <= 2; ++cards) {
            RSv2Surface surface = {.width = 32, .height = 16, .stride = 32, .step = cards,
                                   .z = 65535, .z_mask = 1, .texture_mode = 0x41a09};
            RSv2Result r;
            if (!rs_v2_metal_submit(&surface, &tri, 1, pixels, NULL) ||
                !rs_v2_metal_finish(cards, 1, &r)) return 1;
            for (unsigned y = 0; y < 3; ++y) for (unsigned x = 0; x + y < 3; ++x) {
                unsigned pos = (y / cards + (y % cards) * (16 / cards)) * 32 + x;
                if (r.color[pos] != (x ? 0xf800 : 0x07e0) || r.depth[pos] != 5) {
                    fprintf(stderr, "Metal tclampw mismatch at %u,%u on %u card(s)\n", x, y, cards);
                    return 1;
                }
            }
        }
        rs_v2_metal_close();
        printf("Metal: %d signed projections including quotient boundaries match CPU floor\n",Count);
    }
    return 0;
}
