// For alpha-tested meshes a one-ULP UV error can replace the whole
// visible surface. Cache the vertex results once so a fragment can use
// the same snapped edges as CPU recovery. The cache is draw-local.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
    @"\n#ifdef RS8_BARYCENTRICS\n"
    MSL8(
    struct AlphaVertex {
        float4 position, diffuse, secondary;
        float2 uv, uv1, uv2;
        int2 grid;
    };
    static_assert(sizeof(AlphaVertex) == 80, "indexed alpha vertex");
    inline int2 alphaGrid(float4 p, constant RS8MeshState &c) {
        // Homogeneous clipping can add vertices that need their own
        // rounding. Retain native perspective interpolation in that case.
        if (!(p.w >= 1.e-12f && p.w < 1.e18f && p.z >= 0.f && p.z <= p.w &&
              all(abs(p.xy) <= p.w))) return int2(-1);
        float2 xy = fma(p.xy * (1.f / p.w), c.viewport.zw, c.viewport.xy);
        return int2(round(xy * 256.f));
    }
    inline AlphaVertex alphaOutput(VSOutput v, constant RS8MeshState &c) {
        return {meshCoverage(v.position, c), v.diffuse, v.secondary, v.t0.xy, v.t1.xy,
                v.t2.xy, alphaGrid(v.position, c)};
    }
    kernel void rs8PrepareVS(uint id [[thread_position_in_grid]],
                             device const uint *raw [[buffer(0)]],
                             constant RS8MeshState &c [[buffer(1)]],
                             constant VSProgram &vs [[buffer(2)]],
                             device AlphaVertex *dst [[buffer(3)]]) {
        dst[id] = alphaOutput(vsRun(id, raw, c, vs), c);
    }
    kernel void rs8PrepareFast(uint id [[thread_position_in_grid]],
                               device const uint *raw [[buffer(0)]],
                               constant RS8MeshState &c [[buffer(1)]],
                               constant VSProgram &vs [[buffer(2)]],
                               device AlphaVertex *dst [[buffer(3)]]) {
        dst[id] = alphaOutput(vsFast(id, raw, c, vs), c);
    }
    kernel void rs8PrepareMesh(uint id [[thread_position_in_grid]],
                               device const uint *raw [[buffer(0)]],
                               constant RS8MeshState &c [[buffer(1)]],
                               device AlphaVertex *dst [[buffer(3)]]) {
        float4 eye;
        MeshOutput v = meshAttributes(id, raw, c, eye);
        dst[id] = AlphaVertex{meshCoverage(v.position, c), v.diffuse, v.secondary, v.uv,
                              v.uv1, v.uv2, alphaGrid(v.position, c)};
    }
    vertex MeshOutput rs8AlphaVertex(uint id [[vertex_id]], device const AlphaVertex *src [[buffer(0)]],
                                     constant RS8MeshState &c [[buffer(1)]]) {
        AlphaVertex a = src[id];
        float4 p = a.position;
        return {p, a.diffuse, a.secondary, a.diffuse, a.secondary, a.uv, a.uv1, a.uv2, c.material, c.wide,
                float2(p.z, p.w - p.z), c.guard.zw};
    }

    inline long alphaEdge(int2 a, int2 b) {
        return long(a.x) * b.y - long(a.y) * b.x;
    }
    inline float2 alphaUV(float2 a, float2 b, float2 c, float3 w, float4 hi, float4 lo, float inverse) {
        return rs8_affine_uv(w.x*a + w.y*b + w.z*c, a, b, c, hi, lo, inverse);
    }
    inline void alphaInterpolate(thread MeshOutput &v, int2 point, constant Material &m,
                                  device const AlphaVertex *src, device const uint *indices) {
        device const AlphaVertex &a = src[indices[0]], &b = src[indices[1]], &c = src[indices[2]];
        if (a.position.w != b.position.w || a.position.w != c.position.w ||
            a.grid.x < 0 || b.grid.x < 0 || c.grid.x < 0) return;
        int2 x = a.grid - point, y = b.grid - point, z = c.grid - point;
        long3 e = long3(alphaEdge(y,z), alphaEdge(z,x), alphaEdge(x,y));
        long area = e.x + e.y + e.z;
        if (!area) return;
        bool reverse = area < 0;
        if (reverse) { area = -area; e = -e.xzy; }
        if (any(e < 0)) return;
        float inverse = 1.f / float(area);
        float3 w = float3(e) * inverse;
        float4 hi = float4(float3(e >> 16) * 65536.f, 0.f);
        float4 lo = float4(float3(e & 65535L), 0.f);
        device const AlphaVertex &first = reverse ? c : b, &last = reverse ? b : c;
        v.uv = alphaUV(a.uv, first.uv, last.uv, w, hi, lo, inverse);
        if (activeStage(m.second)) v.uv1 = alphaUV(a.uv1, first.uv1, last.uv1, w, hi, lo, inverse);
        if (activeStage(m.third)) v.uv2 = alphaUV(a.uv2, first.uv2, last.uv2, w, hi, lo, inverse);
    }
    fragment RasterColor rs8AlphaFragment(MeshInput srcIn [[stage_in]], RasterColor pixel,
                                           bool front [[front_facing]], uint face [[primitive_id]],
                                           MESH_COORDS
                                           device const uchar *ram [[buffer(2)]],
                                           constant Material &m [[buffer(3)]],
                                           device const AlphaVertex *src [[buffer(4)]],
                                           device const uint *indices [[buffer(5)]],
                                           constant float2 &shift [[buffer(7)]]) {
        if (!MESH_VALID) return pixel;
        MeshOutput v = meshFragment(srcIn,shift);
        // The mip footprint still belongs to the original helper quad.
        Gradients g = {gradient(v.uv), gradient(v.uv1), gradient(v.uv2), float4(0.f)};
        uint z = meshDepth(m, v.position.z, v.clipZ, v.depthRange);
        if (!m.depth.d24s8 && m.s.z && !compare(m.s.compareZ, z, pixel.value.y)) return pixel;
        int2 point = int2(uint2(v.position.xy))*256;
        alphaInterpolate(v, point, m, src, indices + 3u*face);
        meshColors(v, m.s);
        if (!all(isfinite(v.uv)) || !all(isfinite(v.uv1)) || !all(isfinite(v.uv2))) return pixel;
        float4 color = meshLayers(v.diffuse, v.secondary, v.uv, v.uv1, v.uv2, g, m, ram);
        return meshFinish(m, pixel, color, v.secondary, v.position, z, v.wide, !front);
    }
    )
    @"\n#endif\n"
