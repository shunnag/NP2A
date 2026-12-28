// A small UV error can change alpha coverage or select a different
// mip level. Cache indexed vertex results for the duration of the draw
// to recover the same snapped edges as the CPU.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
    @"\n#ifdef RS8_BARYCENTRICS\n"
    MSL8(
    struct AlphaVertex {
        float4 position;
        float2 uv, uv1, uv2;
        int2 grid;
        uchar4 diffuse, secondary;
        float2 depth;
    };
    static_assert(sizeof(AlphaVertex) == 64, "indexed alpha vertex");
    // Negative coordinates are valid inside the 1.5 W guard band in
    // lighting8.h. Reserve a value outside every legal viewport.
    constant int invalidGrid = -0x40000000;
    inline int2 alphaGrid(float4 p, constant RS8MeshState &c) {
        // New vertices produced by clipping require separate rounding.
        if (!(p.w >= 1.e-12f && p.w < 1.e18f && p.z >= 0.f && p.z <= p.w &&
              all(abs(p.xy) <= 1.5f * p.w))) return int2(invalidGrid);
        float2 xy = fma(p.xy * (1.f / p.w), c.viewport.zw, c.viewport.xy);
        return int2(round(xy * 256.f));
    }
    // Both vertex paths quantize colours to 8 bits before interpolation.
    // Cache the integer values and use the space to carry both ends of
    // the depth range, as in rs8_project. Compute each quotient once.
    inline AlphaVertex alphaVertex(float4 p, float4 diffuse, float4 secondary, float2 u, float2 v,
                                    float2 t, constant RS8MeshState &c) {
        int2 grid = alphaGrid(p, c);
        float2 z = float2(0);
        if (grid.x != invalidGrid) {
            z = projectedDivide(float2(p.z, p.w - p.z), p.w);
            z.x = fma(c.guard.w - c.guard.z, saturate(z.x), c.guard.z);
        }
        return {p, u, v, t, grid, uchar4(diffuse * 255.f + .5f), uchar4(secondary * 255.f + .5f), z};
    }
    inline AlphaVertex alphaOutput(VSOutput v, constant RS8MeshState &c) {
        return alphaVertex(v.position, v.diffuse, v.secondary, v.t0.xy, v.t1.xy, v.t2.xy, c);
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
        dst[id] = alphaVertex(v.position, v.diffuse, v.secondary, v.uv, v.uv1, v.uv2, c);
    }
    vertex MeshOutput rs8AlphaVertex(uint id [[vertex_id]], device const AlphaVertex *src [[buffer(0)]],
                                     constant RS8MeshState &c [[buffer(1)]]) {
        AlphaVertex a = src[id];
        // Keep the original clip position for intersections below. The
        // subpixel nudge only applies to coverage in the rasterizer.
        float4 p = meshCoverage(a.position, c);
        float4 diffuse = float4(a.diffuse) * (1.f/255.f);
        float4 secondary = float4(a.secondary) * (1.f/255.f);
        return {p, diffuse, secondary, diffuse, secondary, a.uv, a.uv1, a.uv2, c.material, c.wide,
                float2(p.z, p.w - p.z), c.guard.zw};
    }

    inline long alphaEdge(int2 a, int2 b) {
        return long(a.x) * b.y - long(a.y) * b.x;
    }
    inline float2 alphaUV(float2 a, float2 b, float2 c, float3 w, float4 hi, float4 lo, float inverse) {
        return rs8_affine_uv(w.x*a + w.y*b + w.z*c, a, b, c, hi, lo, inverse);
    }
    inline float2 alphaProjected(float2 a, float2 b, float2 c, float3 w, float3 rw, float d) {
        float2 uv = w.x * (a * rw.x) + w.y * (b * rw.y) + w.z * (c * rw.z);
        return rs8_constant_uv(projectedDivide(uv, d), a, b, c);
    }
    // Match rs8_clip_attributes, interpolating from the inside endpoint
    // even when another triangle traverses the same edge backwards.
    inline bool cutMipEdge(thread const AlphaVertex &base, thread AlphaVertex &v, float2 axis) {
        float a = 1.5f * base.position.w - dot(axis, base.position.xy);
        float b = 1.5f * v.position.w - dot(axis, v.position.xy);
        if (!(a > 0.f && b < 0.f)) return false;
        float k = projectedDivide(a, a - b);
        v.position = base.position + (v.position - base.position) * k;
        v.uv = base.uv + (v.uv - base.uv) * k;
        v.uv1 = base.uv1 + (v.uv1 - base.uv1) * k;
        v.uv2 = base.uv2 + (v.uv2 - base.uv2) * k;
        return true;
    }
    inline int guardCorner(thread const AlphaVertex &base, thread AlphaVertex &v, float4 viewport) {
        if (!(v.position.w >= 1.e-12f && v.position.w < 1.e18f &&
              v.position.z >= 0.f && v.position.z <= v.position.w)) return 0;
        int plane = 0;
        // Y before X, as in rs8_clip_polygon. The second cut may use
        // the rounded intersection made by the first.
        if (abs(v.position.y) > 1.5f * v.position.w) {
            plane = v.position.y < 0.f ? -1 : 1;
            if (!cutMipEdge(base, v, float2(0, plane))) return 0;
        }
        if (abs(v.position.x) > 1.5f * v.position.w) {
            plane = v.position.x < 0.f ? -2 : 2;
            if (!cutMipEdge(base, v, float2(plane / 2, 0))) return 0;
        }
        float4 p = v.position;
        if (!plane || !(p.w > 0.f && all(abs(p.xy) <= 1.51f * p.w))) return 0;
        float2 xy = fma(p.xy * gradientReciprocal(p.w), viewport.zw, viewport.xy);
        v.grid = int2(round(xy * 256.f));
        return plane;
    }
    inline bool guardTriangle(thread const AlphaVertex &a, thread AlphaVertex &b,
                              thread AlphaVertex &c, float4 viewport) {
        // Two edges ending on the same plane still bound one triangle.
        // guardQuad handles a single cut that leaves two triangles.
        int plane = guardCorner(a, b, viewport);
        return plane && plane == guardCorner(a, c, viewport);
    }
    // Use the same fan origin as rs8_clip_before. A single corner
    // outside one guard plane can leave two different mip gradients.
    inline bool mipBefore(float2 a, float2 b) {
        if (abs(a.y) != abs(b.y)) return abs(a.y) > abs(b.y);
        if (a.y != b.y) return a.y < b.y;
        if (abs(a.x) != abs(b.x)) return abs(a.x) > abs(b.x);
        return a.x < b.x;
    }
    inline void mipOrder(thread AlphaVertex &a, thread AlphaVertex &b) {
        if (mipBefore(b.position.xy, a.position.xy)) {
            AlphaVertex t = a;
            a = b;
            b = t;
        }
    }
    inline bool guardQuad(thread AlphaVertex &a, thread AlphaVertex &b, thread AlphaVertex &c,
                          float4 viewport, int2 point) {
        mipOrder(a, b);
        mipOrder(a, c);
        mipOrder(b, c);
        bool outsideA = a.grid.x == invalidGrid;
        bool outsideC = c.grid.x == invalidGrid;
        AlphaVertex left = outsideA ? c : a;
        AlphaVertex right = outsideA || outsideC ? b : c;
        AlphaVertex i = outsideA ? a : outsideC ? c : b;
        AlphaVertex j = i;
        if (all(abs(i.position.xy) > 1.5f * i.position.w)) return false;
        int plane = guardCorner(left, i, viewport);
        if (!plane || plane != guardCorner(right, j, viewport)) return false;
        // Cyclic clipping begins with the edge from C to A.
        AlphaVertex fourth = outsideC ? j : c;
        AlphaVertex origin = outsideA || outsideC ? i : a;
        AlphaVertex second = outsideA ? j : outsideC ? a : i;
        AlphaVertex third = outsideA || outsideC ? b : j;
        int2 diagonal = third.grid - origin.grid;
        long side = alphaEdge(diagonal, point - origin.grid);
        long ref = alphaEdge(diagonal, second.grid - origin.grid);
        if (!ref) return false;
        bool first = (side > 0) == (ref > 0);
        if (!side) first = (ref > 0) == (diagonal.y < 0 || (!diagonal.y && diagonal.x > 0));
        a = origin;
        b = first ? second : third;
        c = first ? third : fourth;
        return true;
    }
    inline void alphaInterpolate(thread MeshOutput &v, thread Gradients &g, int2 point, constant Material &m,
                                  device const AlphaVertex *src, device const uint *indices,
                                  device const RS8MeshState *state, thread uint &depth, bool snappedZ) {
        AlphaVertex a = src[indices[0]], b = src[indices[1]], c = src[indices[2]];
        bool3 valid = int3(a.grid.x, b.grid.x, c.grid.x) != invalidGrid;
        bool clipped = !all(valid);
        if (clipped) {
            float4 viewport = state[v.material].viewport;
            int count = int(valid.x) + int(valid.y) + int(valid.z);
            if (count == 2) {
                if (!guardQuad(a, b, c, viewport, point)) return;
            } else if (count != 1 || !(valid.x ? guardTriangle(a, b, c, viewport) :
                       valid.y ? guardTriangle(b, c, a, viewport) : guardTriangle(c, a, b, viewport))) return;
        }
        int2 x = a.grid - point, y = b.grid - point, z = c.grid - point;
        long3 e = long3(alphaEdge(y,z), alphaEdge(z,x), alphaEdge(x,y));
        long area = e.x + e.y + e.z;
        if (!area) return;
        bool reverse = area < 0;
        if (reverse) { area = -area; e = -e.xzy; }
        thread const AlphaVertex &first = reverse ? c : b, &last = reverse ? b : c;
        float inverse = gradientReciprocal(float(area));
        float3 w = float3(e) * inverse;
        if (snappedZ && !clipped && all(e >= 0)) {
            float2 range = v.depthRange;
            float3 d = float3(a.depth.x, first.depth.x, last.depth.x);
            bool farZ = m.depth.d24s8 && m.s.fog != 2 && range.x == 0.f && range.y == 1.f &&
                        all(d >= .5f) && (d.x != d.y || d.y != d.z);
            if (farZ) d = float3(a.depth.y, first.depth.y, last.depth.y);
            float plane = rs8_depth_plane(d.x, d.y, d.z, w.x, w.y, w.z);
            depth = encodeDepth(m, (farZ ? 1.f - plane : plane) + depthOffset(m));
        }
        // Subtracting rounded UVs from adjacent fragments loses the
        // small slope of a repeated texture. Differentiate the two
        // independent weights using this face for both lanes.
        float4 rhw = float4(gradientReciprocal(a.position.w), gradientReciprocal(first.position.w),
                            gradientReciprocal(last.position.w), 0.f);
        float2 u = float2(first.grid - a.grid) * (1.f / 256.f);
        float2 t = float2(last.grid - a.grid) * (1.f / 256.f);
        bool affine = rhw.x == rhw.y && rhw.x == rhw.z;
        float4 step = affine ? float4(t.y, -u.y, -t.x, u.x) * (65536.f * inverse) :
            rs8_quad_steps(uint(point.x) >> 8, uint(point.y) >> 8, float4(w, 0.f), rhw, u.x, u.y, t.x, t.y,
                           65536.f * inverse);
        if (m.image.levels > 1 && (m.s.t.mip & 3u) == 2)
            g.a = rs8_quad_gradient(step, a.uv, first.uv, last.uv);
        if (m.second.levels > 1 && (m.t1.mip & 3u) == 2)
            g.b = rs8_quad_gradient(step, a.uv1, first.uv1, last.uv1);
        if (m.third.levels > 1 && (m.t2.mip & 3u) == 2)
            g.c = rs8_quad_gradient(step, a.uv2, first.uv2, last.uv2);
        if (clipped || !m.s.test || any(e < 0)) return;
        if (!affine) {
            float d = w.x * rhw.x + w.y * rhw.y + w.z * rhw.z;
            if (!(d > 0.f)) return;
            v.uv = alphaProjected(a.uv, first.uv, last.uv, w, rhw.xyz, d);
            if (activeStage(m.second)) v.uv1 = alphaProjected(a.uv1, first.uv1, last.uv1, w, rhw.xyz, d);
            if (activeStage(m.third)) v.uv2 = alphaProjected(a.uv2, first.uv2, last.uv2, w, rhw.xyz, d);
            return;
        }
        float4 hi = float4(float3(e >> 16) * 65536.f, 0.f);
        float4 lo = float4(float3(e & 65535L), 0.f);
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
                                           constant float2 &shift [[buffer(7)]],
                                           device const RS8MeshState *state [[buffer(8)]]) {
        if (!MESH_VALID) return pixel;
        MeshOutput v = meshFragment(srcIn,shift);
        // Keep native derivatives for continuous filters and complex
        // clips. Evaluate them before divergent depth tests.
        Gradients g = {gradient(v.uv), gradient(v.uv1), gradient(v.uv2), float4(0.f)};
        uint z = meshDepth(m, v.position.z, v.clipZ, v.depthRange);
        bool snappedZ = m.s.z == 1 && !m.output.slope && all(shift == 0.f);
        int2 point = int2(uint2(v.position.xy))*256;
        alphaInterpolate(v, g, point, m, src, indices + 3u*face, state, z, snappedZ);
        if (!m.depth.d24s8 && m.s.z && !compare(m.s.compareZ, z, pixel.value.y)) return pixel;
        meshColors(v, m.s);
        if (!all(isfinite(v.uv)) || !all(isfinite(v.uv1)) || !all(isfinite(v.uv2))) return pixel;
        float4 color = meshLayers(v.diffuse, v.secondary, v.uv, v.uv1, v.uv2, g, m, ram);
        return meshFinish(m, pixel, color, v.secondary, v.position, z, v.wide, !front);
    }
    )
    @"\n#endif\n"
