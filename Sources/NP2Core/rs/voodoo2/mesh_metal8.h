// Reuse the shared color/depth texture, materials and samplers. One
// render pass per contiguous group of object-space draws. The guest's
// vertex and index allocations may already be gone at submission time.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static id<MTLRenderPipelineState> rs8_mesh_pipeline, rs8_point_pipeline;
static id<MTLBuffer> rs8_mesh_data, rs8_mesh_uniforms;

static id<MTLRenderPipelineState> rs8_object_pipeline(id<MTLLibrary> lib, bool points)
{
    MTLFunctionConstantValues *values = [[MTLFunctionConstantValues alloc] init];
    unsigned kind = RS8_DXT; // all fixed-function formats and mip levels
    [values setConstantValue:&kind type:MTLDataTypeUInt atIndex:0];
    NSError *error = nil;
    id<MTLRenderPipelineState> result = nil;
    id<MTLFunction> vertex = [lib newFunctionWithName:points ? @"rs8PointVertex" : @"rs8MeshVertex"];
    NSString *entry = points ? @"rs8PointFragment" : @"rs8MeshFragment";
    id<MTLFunction> fragment = [lib newFunctionWithName:entry constantValues:values error:&error];
    if (vertex && fragment) {
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = vertex;
        d.fragmentFunction = fragment;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRG32Uint;
        result = [queue.device newRenderPipelineStateWithDescriptor:d error:&error];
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

static void rs8_build_mesh(id<MTLLibrary> lib)
{
    rs8_mesh_pipeline = rs8_object_pipeline(lib, false);
    rs8_point_pipeline = rs8_object_pipeline(lib, true);
}

bool rs8_metal_mesh_map(RS8MeshArena *a)
{
    @autoreleasepool {
        RS8Workspace map;
        if (!rs8_metal_map(&map) || !rs8_target_image || !rs8_mesh_pipeline) return false;
        if (!rs8_mesh_data)
            rs8_mesh_data = [queue.device newBufferWithLength:RS8_MESH_BYTES options:MTLResourceStorageModeShared];
        if (!rs8_mesh_uniforms)
            rs8_mesh_uniforms = [queue.device newBufferWithLength:RS8_MATERIALS * sizeof(RS8MeshState)
                                                         options:MTLResourceStorageModeShared];
        if (!rs8_mesh_data || !rs8_mesh_uniforms) return false;
        *a = (RS8MeshArena){rs8_mesh_data.contents, rs8_mesh_uniforms.contents, rs8_point_pipeline != nil};
        return true;
    }
}

bool rs8_metal_mesh_run(const RS8MeshDraw *draw, unsigned count)
{
    @autoreleasepool {
        if (!count || count > RS8_MATERIALS || !rs8_mesh_pipeline ||
            !rs8_mesh_data || !rs8_mesh_uniforms || !rs8_target_image) return false;
        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = rs8_target_image;
        pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLCommandBuffer> command = [queue commandBuffer];
        id<MTLRenderCommandEncoder> e = [command renderCommandEncoderWithDescriptor:pass];
        if (!e) return false;
        [e setVertexBuffer:rs8_mesh_data offset:0 atIndex:0];
        [e setVertexBuffer:rs8_mesh_uniforms offset:0 atIndex:1];
        [e setFragmentBuffer:rs8_buffers[1] offset:0 atIndex:1];
        [e setFragmentBuffer:rs8_buffers[2] offset:0 atIndex:2];
        [e setFrontFacingWinding:MTLWindingClockwise];
        for (unsigned i = 0; i < count; ++i) {
            const RS8MeshDraw *d = draw + i;
            // Pixel centres in D3D8 are integer coordinates. The
            // viewport shift accounts for Metal's half-pixel offset.
            bool points = d->indices == UINT32_MAX;
            double pad = points ? 128. : 0.;
            [e setRenderPipelineState:points ? rs8_point_pipeline : rs8_mesh_pipeline];
            [e setViewport:(MTLViewport){d->x + .5 - pad, d->y + .5 - pad, d->width + pad*2,
                                         d->height + pad*2, d->near_z, d->far_z}];
            [e setScissorRect:(MTLScissorRect){d->x, d->y, d->width, d->height}];
            [e setCullMode:d->cull == 2 ? MTLCullModeFront : d->cull == 3 ? MTLCullModeBack : MTLCullModeNone];
            [e setVertexBufferOffset:d->data atIndex:0];
            [e setVertexBufferOffset:i * sizeof(RS8MeshState) atIndex:1];
            if (points)
                [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:d->count];
            else [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:d->count indexType:MTLIndexTypeUInt32
                         indexBuffer:rs8_mesh_data indexBufferOffset:d->indices];
        }
        [e endEncoding];
        [command commit];
        [command waitUntilCompleted];
        return command.status == MTLCommandBufferStatusCompleted;
    }
}
