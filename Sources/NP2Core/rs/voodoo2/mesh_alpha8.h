// A small UV or Z error can change coverage or select a different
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
    inline int2 alphaGrid(float4 raw, constant RS8MeshState &c) {
        float4 p = meshClipPosition(raw, c);
        // New vertices produced by clipping require separate rounding.
        if (!(p.w >= 1.e-12f && p.w < 1.e18f && p.z >= 0.f && p.z <= p.w &&
              all(abs(p.xy) <= 1.5f * p.w))) return int2(invalidGrid);
        float invW = 1.f / p.w;
        float2 ndc = p.xy * invW;
        float2 xy = fma(ndc, c.viewport.zw, c.viewport.xy);
        float2 grid = meshSnapXY(xy, raw, invW, c.viewport, c.raster.grid, c.legacy_profile, c.folded);
        return int2(grid) * c.raster.grid.step;
    }
    inline float2 alphaDepth(float4 p, float2 range) {
        float2 z = projectedDivide(float2(p.z, p.w - p.z), p.w);
        return float2(fma(range.y - range.x, saturate(z.x), range.x), max(0.f, z.y));
    }
    // Both vertex paths quantize colours to 8 bits before interpolation.
    // Cache the integer values and use the space to carry both ends of
    // the depth range, as in rs8_project. Keep the original position
    // for mip group bounds. Apply meshCoverage before clipping and
    // rasterization, matching rs8_prepare_clip.
    inline AlphaVertex alphaVertex(float4 p, float4 diffuse, float4 secondary, float2 u, float2 v,
                                    float2 t, constant RS8MeshState &c) {
        int2 grid = alphaGrid(p, c);
        // Clipping restores all three depths with alphaDepth below.
        // Full-range slopes can use the distance from the far plane.
        float2 z = float2(0);
        if (grid.x != invalidGrid) {
            if (c.folded) {
                float invW = gradientReciprocal(p.w);
                z.x = rs8_legacy_depth(p.z, p.w, invW, c.guard.z, c.guard.w);
                z.y = rs8_legacy_distance(p.z, p.w, invW);
            } else z = alphaDepth(p, c.guard.zw);
        }
        return {p, u, v, t, grid, uchar4(diffuse * 255.f + .5f),
                uchar4(secondary * 255.f + .5f), z};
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
        float4 p = meshCoverage(a.position, c);
        float4 diffuse = float4(a.diffuse) * (1.f/255.f);
        float4 secondary = float4(a.secondary) * (1.f/255.f);
        return {p, diffuse, secondary, diffuse, secondary, a.uv, a.uv1, a.uv2, c.material, c.wide,
                float2(p.z, p.w - p.z), c.guard.zw};
    }

    inline long alphaEdge(int2 a, int2 b) {
        return long(a.x) * b.y - long(a.y) * b.x;
    }
    inline bool alphaSame(uchar4 a, uchar4 b, uchar4 c) {
        return all(a == b) && all(b == c);
    }
    inline float4 alphaColor(uchar4 a, uchar4 b, uchar4 c, float3 w) {
        float4 x = float4(a) * (1.f/255.f);
        if (alphaSame(a, b, c)) return x;
        float4 y = float4(b) * (1.f/255.f);
        float4 z = float4(c) * (1.f/255.f);
        return w.x*x + w.y*y + w.z*z;
    }
    inline float2 alphaUV(float2 a, float2 b, float2 c, float3 w, float4 hi, float4 lo, float inverse,
                          bool refine) {
        float2 uv = w.x*a + w.y*b + w.z*c;
        return refine ? rs8_affine_uv(uv, a, b, c, hi, lo, inverse) : rs8_constant_uv(uv, a, b, c);
    }
    inline float2 alphaProjected(float2 a, float2 b, float2 c, float3 w, float3 rw, float d) {
        // Pixel programs fold RHW into the weights in rs8_ps14_coord.
        // Fixed-function replay multiplies the vertex UVs first.
        float2 uv;
        if (directDXT5) {
            float3 t = w * rw;
            uv = t.x * a + t.y * b + t.z * c;
        } else uv = w.x * (a * rw.x) + w.y * (b * rw.y) + w.z * (c * rw.z);
        return rs8_constant_uv(projectedDivide(uv, d), a, b, c);
    }
    // Clip the same polygon as rs8_clip_polygon, including the order of
    // cuts and the diagonals chosen after snapping. No user planes in
    // the indexed path. Each plane adds at most one corner.
    // For Gouraud draws clip W*C alongside the homogeneous position.
    // Divide only at the surviving corners, even if a cut crosses W=0.
    struct MipColor { float4 diffuse, secondary; };
    struct MipCorner {
        float4 position;
        float2 uv, uv1, uv2;
        int2 grid;
        MipColor color;
    };
    inline MipCorner mipCorner(AlphaVertex a) {
        float4 d = float4(a.diffuse) * (1.f/255.f);
        float4 s = float4(a.secondary) * (1.f/255.f);
        return {a.position, a.uv, a.uv1, a.uv2, a.grid, {d, s}};
    }
    // Carry screen colours multiplied by W through homogeneous cuts.
    // With COLORPERSPECTIVE only the fog factor is screen-linear.
    inline void mipWeight(thread MipCorner &v, uint shade, uint fog) {
        if (shade != RS8_SHADE_PERSPECTIVE) {
            v.color.diffuse *= v.position.w;
            v.color.secondary *= v.position.w;
        } else if (fog == 1) v.color.secondary.w *= v.position.w;
    }
    inline uint mipMask(AlphaVertex v) {
        if (v.grid.x != invalidGrid) return 0;
        float4 p = v.position;
        float b = 1.5f * p.w;
        return uint(p.x < -b) | (uint(p.x > b) << 1) | (uint(p.y < -b) << 2) |
               (uint(p.y > b) << 3) | (uint(p.z < 0.f) << 4) | (uint(p.z > p.w) << 5) |
               (uint(p.w < 1.e-12f) << 6);
    }
    inline float mipDistance(float4 p, uint plane) {
        // Match the single rounding in rs8_clip_distance on arm64.
        if (plane < 4) return fma(1.5f, p.w, (plane & 1) ? -p[plane/2] : p[plane/2]);
        if (plane == 4) return p.z;
        return p.w - (plane == 5 ? p.z : 1.e-12f);
    }
    inline bool mipBefore(MipCorner a, MipCorner b) {
        float2 p = a.position.xy, q = b.position.xy;
        if (abs(p.y) != abs(q.y)) return abs(p.y) > abs(q.y);
        if (p.y != q.y) return p.y < q.y;
        if (abs(p.x) != abs(q.x)) return abs(p.x) > abs(q.x);
        return p.x < q.x;
    }
    inline bool mipOwns(int2 a, int2 b, int2 p) {
        int2 d = b - a;
        long value = alphaEdge(d, p - a);
        return value > 0 || (!value && (d.y < 0 || (!d.y && d.x > 0)));
    }
    )
#define RS8_COVERAGE_CODE(...) MSL8(__VA_ARGS__)
#include "coverage8.h"
#define RS8_CUT_LAYOUT(...) MSL8(__VA_ARGS__)
#include "mesh_cut_layout8.h"
    MSL8(
    // Match rs8_end_cut and rs8_project. Accumulate weights in each
    // corner, but project only the intersections that survive all cuts.
    inline int2 mipCutGrid(RS8CutSource source, float4 weights, float4 viewport, float4 position) {
        float2 base = fma(position.xy * gradientReciprocal(position.w), viewport.zw, viewport.xy);
        if (weights.w == 3.f) {
            float4 p = rs8_cut_position(source, weights);
            if (p.w >= 1.e-12f && p.w < 1.e18f && all(abs(p.xy) <= 1.51f*p.w)) {
                float2 q = mipProduct<float2, uint2>(p.xy, float2(rs8_coverage_reciprocal(p.w)));
                float2 xy = mipProduct<float2, uint2>(q, viewport.zw) + (viewport.xy + .5f);
                if (all(abs(xy - .5f - base) <= 1.f/256.f))
                    return int2(round(xy * 256.f)) - 128;
            }
        }
        return int2(round(base * 256.f));
    }
    inline void mipRestore(thread AlphaVertex &a, MipCorner v, float2 range) {
        a.position = v.position;
        a.uv = v.uv;
        a.uv1 = v.uv1;
        a.uv2 = v.uv2;
        a.grid = v.grid;
        a.depth = alphaDepth(v.position, range);
    }
    enum { maxCorners = 3 + 7 };
    inline uint mipClip(AlphaVertex a, AlphaVertex b, AlphaVertex c, device const RS8MeshState &state,
                        thread MipCorner *v, uint shade, uint fog) {
        a.position = meshCoverage(a.position, state);
        b.position = meshCoverage(b.position, state);
        c.position = meshCoverage(c.position, state);
        uint mask = mipMask(a) | mipMask(b) | mipMask(c);
        if (!mask) return 0;
        bool xy = mask < 16;
        // A convex polygon can gain at most one vertex at each plane.
        // One lookahead preserves the next input when an edge emits
        // both the intersection and its inside endpoint.
        MipCorner first = mipCorner(a), second = mipCorner(b), third = mipCorner(c);
        if (xy) {
            // Keep cyclic order on ties. The edge tests below normalize
            // winding, so the index order needs no further reversal.
            if (mipBefore(second, first) || mipBefore(third, first)) {
                if (mipBefore(third, second)) {
                    first = mipCorner(c); second = mipCorner(a); third = mipCorner(b);
                } else {
                    first = mipCorner(b); second = mipCorner(c); third = mipCorner(a);
                }
            }
            if (mipBefore(third, second)) {
                MipCorner t = second;
                second = third;
                third = t;
            }
        }
        mipWeight(first, shade, fog);
        mipWeight(second, shade, fog);
        mipWeight(third, shade, fog);
        RS8CutSource source = {first.position, second.position, third.position};
        // Drop the temporary weights before storing the completed polygon.
        float4 weights[maxCorners] = {rs8_cut_basis(0), rs8_cut_basis(1), rs8_cut_basis(2)};
        v[0] = first;
        v[1] = second;
        v[2] = third;
        uint n = 3;
        while (mask) {
            uint plane = mask & 15u ? 31u - clz(mask & 15u) : ctz(mask);
            mask &= ~(1u << plane);
            float4 distances = rs8_cut_distances(source, plane);
            uint out = 0;
            MipCorner prev = v[n-1], next = v[0];
            float4 before = weights[n-1], after = weights[0];
            float da = mipDistance(prev.position, plane);
            for (uint i = 0; i < n; ++i) {
                MipCorner curr = next;
                float4 current = after;
                if (i+1 < n) {
                    next = v[i+1];
                    after = weights[i+1];
                }
                float db = mipDistance(curr.position, plane);
                if ((da < 0.f && db > 0.f) || (da > 0.f && db < 0.f)) {
                    if (out == maxCorners) return 0;
                    // Match the endpoint and rounding in rs8_clip_attributes.
                    float inW = da > 0.f ? prev.position.w : curr.position.w;
                    float outW = da > 0.f ? curr.position.w : prev.position.w;
                    bool reverse = max(da, db) > -min(da, db) && abs(outW) < inW;
                    bool swap = (da < 0.f) != reverse;
                    MipCorner from = swap ? curr : prev, to = swap ? prev : curr;
                    float t = projectedDivide(reverse ? -min(da, db) : max(da, db), abs(da - db));
                    float4 pos = fma(to.position - from.position, t, from.position);
                    weights[out] = rs8_cut_weights(before, current, distances);
                    v[out++] = {pos,
                                fma(to.uv - from.uv, t, from.uv),
                                fma(to.uv1 - from.uv1, t, from.uv1),
                                fma(to.uv2 - from.uv2, t, from.uv2), int2(invalidGrid),
                                {fma(to.color.diffuse - from.color.diffuse, t, from.color.diffuse),
                                 fma(to.color.secondary - from.color.secondary, t, from.color.secondary)}};
                }
                if (db >= 0.f) {
                    if (out == maxCorners || out > i+1) return 0;
                    weights[out] = current;
                    v[out++] = curr;
                }
                prev = curr;
                before = current;
                da = db;
            }
            if (out < 3) return 0;
            n = out;
        }
        for (uint i = 0; i < n; ++i) {
            float4 p = v[i].position;
            if (!(p.w >= 1.e-18f && p.w < 1.e18f && all(isfinite(p)) &&
                  all(abs(p.xy) <= 1.51f * p.w))) return 0;
            if (v[i].grid.x != invalidGrid) continue;
            v[i].grid = mipCutGrid(source, weights[i], state.viewport, p);
        }
        // Match rs8_polygon_triangle, including the second fan when
        // the guard planes produce a hexagon or heptagon.
        uint split = xy && n >= 6 ? n - 3 : 0;
        return (split << 4) | n;
    }

    inline void mipBasis(thread AlphaVertex &a, thread AlphaVertex &b, thread AlphaVertex &c) {
        a.uv = float2(1, 0); a.uv1.x = 0;
        b.uv = float2(0, 1); b.uv1.x = 0;
        c.uv = float2(0, 0); c.uv1.x = 1;
    }

    // An optional second compute pass clips each indexed triangle once.
    // A zero entry requests the identical interpolation in the fragment
    // shader if we run out of space. All inputs belong to this pass.
    static_assert(sizeof(MipCorner) == RS8_CUT_STRIDE, "cached clipped vertex");
    kernel void rs8PrepareCuts(uint id [[thread_position_in_grid]],
                               device const AlphaVertex *src [[buffer(0)]],
                               device const RS8MeshState *state [[buffer(1)]],
                               device const uint *indices [[buffer(2)]],
                               device uint *cuts [[buffer(3)]],
                               device const RS8CutGroup *groups [[buffer(4)]]) {
        RS8CutGroup g = groups[id / RS8_CUT_GROUP];
        uint i = g.first + id % RS8_CUT_GROUP;
        if (i >= g.count) return;
        indices += g.indices + 3u*i;
        src += g.vertices;
        AlphaVertex a = src[indices[0]*g.step];
        AlphaVertex b = src[indices[1]*g.step];
        AlphaVertex c = src[indices[2]*g.step];
        bool clipped = any(int3(a.grid.x, b.grid.x, c.grid.x) == invalidGrid);
        uint table = cuts[RS8_CUT_DRAWS + g.material];
        if (g.cull) {
            // A repeated index removes a face without renumbering later
            // primitives. The fragment still uses the original indices.
            // Only reject uncut triangles on the final snapped grid.
            bool remove = false;
            if (!clipped) {
                long area = alphaEdge(b.grid - a.grid, c.grid - a.grid);
                remove = g.cull == 2 ? area > 0 : area < 0;
            }
            device uint *dst = cuts + table + g.count + 3u*i;
            for (uint j = 0; j < 3; ++j) dst[j] = remove ? 0 : indices[j];
        }
        if (!clipped) return;
        device uint &entry = cuts[table + i];
        entry = 0;
        if (mipMask(a) & mipMask(b) & mipMask(c)) return;
        if (g.step == 3) mipBasis(a, b, c);
        MipCorner v[maxCorners];
        uint fan = mipClip(a, b, c, state[g.material], v, g.shade, g.fog);
        if (!fan) return;
        uint n = fan & 15;
        device atomic_uint *cursor = reinterpret_cast<device atomic_uint *>(cuts + RS8_CUT_USED);
        uint offset = atomic_fetch_add_explicit(cursor, n, memory_order_relaxed);
        if (offset + n > cuts[RS8_CUT_CAPACITY]) return;
        device MipCorner *dst = reinterpret_cast<device MipCorner *>(cuts + cuts[RS8_CUT_BASE]);
        for (uint j = 0; j < n; ++j) dst[offset+j] = v[j];
        entry = (offset << 8) | fan;
    }
    template<class Corners>
    inline bool mipFind(thread AlphaVertex &a, thread AlphaVertex &b, thread AlphaVertex &c,
                        float2 range, int2 point, thread MipColor *colors, Corners v, uint fan) {
        uint n = fan & 15, split = (fan >> 4) & 15;
        for (uint i = 2; i < n; ++i) {
            uint j = i < split, k = i == split ? 1 : i-1+j, l = i+j;
            if (alphaEdge(v[k].grid - v[j].grid, v[l].grid - v[j].grid) < 0) {
                uint swap = k;
                k = l;
                l = swap;
            }
            if (!mipOwns(v[j].grid, v[k].grid, point) || !mipOwns(v[k].grid, v[l].grid, point) ||
                !mipOwns(v[l].grid, v[j].grid, point)) continue;
            mipRestore(a, v[j], range);
            mipRestore(b, v[k], range);
            mipRestore(c, v[l], range);
            if (colors) {
                colors[0] = v[j].color;
                colors[1] = v[k].color;
                colors[2] = v[l].color;
            }
            return true;
        }
        return false;
    }
    // Keep polygon scratch storage off the hot path for uncut triangles.
    __attribute__((noinline)) bool mipPolygon(thread AlphaVertex &a, thread AlphaVertex &b,
                                              thread AlphaVertex &c, device const RS8MeshState &state,
                                              float2 range, int2 point, thread MipColor *colors, constant Style &s,
                                              device const uint *cuts, uint material, uint face) {
        if (cuts[RS8_CUT_BASE]) {
            uint fan = cuts[cuts[RS8_CUT_DRAWS + material] + face];
            if (fan) {
                device const MipCorner *v = reinterpret_cast<device const MipCorner *>(cuts + cuts[RS8_CUT_BASE]);
                return mipFind(a, b, c, range, point, colors, v + (fan >> 8), fan);
            }
        }
        MipCorner v[maxCorners];
        uint fan = mipClip(a, b, c, state, v, s.shade, s.fog);
        return mipFind(a, b, c, range, point, colors, v, fan);
    }
    // Return the clipped triangle in positive edge order and share its
    // integer edge tests between depth, fixed stages and ps_1_4.
    inline bool alphaWeights(thread AlphaVertex &a, thread AlphaVertex &b, thread AlphaVertex &c,
                             device const RS8MeshState &state, float2 range, int2 point, constant Material &m,
                             thread uint &depth, bool snappedZ, thread long3 &e,
                             thread float3 &w, thread float &inverse, thread MipColor *colors,
                             device const uint *cuts, uint material, uint face) {
        if (any(int3(a.grid.x, b.grid.x, c.grid.x) == invalidGrid) &&
            !mipPolygon(a, b, c, state, range, point, colors, m.s, cuts, material, face)) return false;
        int2 x = a.grid - point, y = b.grid - point, z = c.grid - point;
        e = long3(alphaEdge(y,z), alphaEdge(z,x), alphaEdge(x,y));
        long area = e.x + e.y + e.z;
        if (!area) return false;
        if (area < 0) {
            area = -area;
            e = -e.xzy;
            AlphaVertex t = b; b = c; c = t;
        }
        inverse = gradientReciprocal(float(area));
        w = float3(e) * inverse;
        if (snappedZ && all(e >= 0)) {
            float3 d = float3(a.depth.x, b.depth.x, c.depth.x);
            bool farZ = m.s.z == 1 && m.s.fog != 2 && range.x == 0.f && range.y == 1.f &&
                        all(d >= .5f) && (d.x != d.y || d.y != d.z) &&
                        (a.depth.y > 0.f || b.depth.y > 0.f || c.depth.y > 0.f);
            if (farZ) d = float3(a.depth.y, b.depth.y, c.depth.y);
            float plane = rs8_depth_plane(d.x, d.y, d.z, w.x, w.y, w.z);
            float dz = depthOffset(m);
            depth = rs8_is_float_z(m.depth) ? rs8_plane32f(plane, dz, farZ) :
                    rs8_is_z32u(m.depth) ? rs8_plane32u(plane, dz, farZ) :
                    rs8_is_z20e4(m.depth) ? rs8_pack20e4(rs8_plane32f(plane, dz, farZ)) :
                    rs8_is_s1(m.depth) ? rs8_plane15(plane, dz, farZ) :
                    farZ && m.depth.d24s8 ? rs8_far24_plane(d.x, d.y, d.z, w.x, w.y, w.z, dz) :
                    rs8_plane_depth(plane, dz, farZ, m.depth.d24s8);
        }
        return true;
    }
    inline uint alphaPass(constant Region &region) {
        return (region.features >> 9) & 8191u;
    }
    // The fan and depth belong to the covered sample, even if the
    // pixel centre falls across a clipped edge. Reuse that triangle
    // for the centre texture coordinates, including extrapolation.
    inline RS8SampleEdge alphaSampleEdge(long e, int2 d) {
        return {int(e >> 16), int(e & 65535L), d.x, d.y};
    }
    inline RS8Interpolants alphaSamples(long3 e, int2 a, int2 b, int2 c, uint pass, float inverse, float4 r) {
        return rs8_interpolants(alphaSampleEdge(e.x, c-b), alphaSampleEdge(e.y, a-c),
                                alphaSampleEdge(e.z, b-a), pass, inverse, r);
    }
    // Use the same corner values and summation order as projected
    // triangles. mipRestore leaves the original bytes in place.
    inline MipColor alphaColors(AlphaVertex a, AlphaVertex b, AlphaVertex c,
                                 thread MipColor *colors, bool clipped, float3 w,
                                 float4 rhw, constant Style &s) {
        bool plane = clipped && !(alphaSame(a.diffuse,b.diffuse,c.diffuse) &&
                                  alphaSame(a.secondary,b.secondary,c.secondary));
        bool perspective = s.shade == RS8_SHADE_PERSPECTIVE;
        if (!plane) {
            if (!perspective || (rhw.x == rhw.y && rhw.x == rhw.z))
                return {alphaColor(a.diffuse,b.diffuse,c.diffuse,w),
                        alphaColor(a.secondary,b.secondary,c.secondary,w)};
            colors[0] = mipCorner(a).color;
            colors[1] = mipCorner(b).color;
            colors[2] = mipCorner(c).color;
        } else for (uint i=0; i<3; ++i) {
            if (!perspective) {
                colors[i].diffuse *= rhw[i];
                colors[i].secondary *= rhw[i];
            } else if (s.fog == 1) colors[i].secondary.w *= rhw[i];
        }
        MipColor x = colors[0], y = colors[1], z = colors[2];
        float4 d = w.x*x.diffuse + w.y*y.diffuse + w.z*z.diffuse;
        float4 v = w.x*x.secondary + w.y*y.secondary + w.z*z.secondary;
        if (perspective && (rhw.x != rhw.y || rhw.x != rhw.z)) {
            float2 t = rs8_color_weights(float4(w,0.f),rhw);
            d = rs8_color_at(t,x.diffuse,y.diffuse,z.diffuse);
            float ramp = !plane && alphaSame(a.secondary,b.secondary,c.secondary) ? x.secondary.w : v.w;
            v = rs8_color_at(t,x.secondary,y.secondary,z.secondary);
            if (s.fog == 1) v.w = ramp;
        }
        return {d,v};
    }
    inline void alphaInterpolate(thread MeshOutput &v, thread Gradients &g, int2 point, uint pass, constant Material &m,
                                  device const AlphaVertex *src, device const uint *indices,
                                  device const RS8MeshState *state, thread uint &depth, bool snappedZ, bool snapColors,
                                  device const uint *cuts, uint face) {
        AlphaVertex a = src[indices[0]], first = src[indices[1]], last = src[indices[2]];
        long3 e;
        float3 w;
        float inverse;
        bool clipped = any(int3(a.grid.x, first.grid.x, last.grid.x) == invalidGrid);
        MipColor colors[3];
        RS8Offset offset = rs8_offset(pass);
        if (!alphaWeights(a, first, last, state[v.material], v.depthRange,
                          point + int2(offset.x, offset.y), m,
                          depth, snappedZ, e, w, inverse, colors, cuts, v.material, face)) return;
        // Subtracting rounded UVs from adjacent fragments loses the
        // small slope of a repeated texture. Differentiate the two
        // independent weights using this face for both lanes.
        float4 rhw = float4(gradientReciprocal(a.position.w), gradientReciprocal(first.position.w),
                            gradientReciprocal(last.position.w), 0.f);
        float3 shade = w;
        bool fixedCenter = pass && !directDXT5 && state[v.material].legacy_profile;
        float4 hi = float4(float3(e >> 16) * 65536.f, 0.f);
        float4 lo = float4(float3(e & 65535L), 0.f);
        if (pass) {
            RS8Interpolants t = alphaSamples(e, a.grid, first.grid, last.grid, pass, inverse, rhw);
            w = t.center.xyz;
            shade = fixedCenter ? w : t.interior.xyz;
            hi = t.high;
            lo = t.low;
        }
        float2 u = float2(first.grid - a.grid) * (1.f / 256.f);
        float2 t = float2(last.grid - a.grid) * (1.f / 256.f);
        bool affine = rhw.x == rhw.y && rhw.x == rhw.z;
        float4 step = affine ? float4(t.y, -u.y, -t.x, u.x) * (65536.f * inverse) :
            rs8_quad_steps(uint(point.x) >> 8, uint(point.y) >> 8, float4(w, 0.f), rhw, u.x, u.y, t.x, t.y,
                           65536.f * inverse);
        if (!affine && !m.program && rs8_mip_extent(m.direct)) {
            float2 base = float2(a.grid) * (1.f / 256.f);
            float2 x = base, y = float2(first.grid) * (1.f / 256.f), z = float2(last.grid) * (1.f / 256.f);
            if (!clipped && state[v.material].raster.grid.step > 1) {
                device const RS8MeshState &s = state[v.material];
                float4 vp = s.viewport;
                x = fma(meshClipPosition(a.position, s).xy * rhw.x, vp.zw, vp.xy);
                y = fma(meshClipPosition(first.position, s).xy * rhw.y, vp.zw, vp.xy);
                z = fma(meshClipPosition(last.position, s).xy * rhw.z, vp.zw, vp.xy);
            }
            uint origin = rs8_legacy_origin(x, y, z, rs8_mip_extent(m.direct));
            step = rs8_coarse_steps(origin, uint(point.x) >> 8, uint(point.y) >> 8, base, rhw,
                                    u.x, u.y, t.x, t.y, 65536.f * inverse);
        }
        // A bump map with just one level can still select a mip on
        // the next stage. Use the same snapped plane for both slopes.
        bool bump1 = !directDXT5 && !tintARGB && (m.s.t.color == 22 || m.s.t.color == 23) &&
                     varyingLod(m.second, m.t1);
        bool bump2 = !directDXT5 && !tintARGB && (m.t1.color == 22 || m.t1.color == 23) &&
                     varyingLod(m.third, m.t2);
        if (directDXT5 || bump1 || (m.image.levels > 1 && (m.s.t.mip & 3u) == 2))
            g.a = rs8_quad_gradient(step, a.uv, first.uv, last.uv);
        if (bump1 || bump2 || (m.second.levels > 1 && (m.t1.mip & 3u) == 2))
            g.b = rs8_quad_gradient(step, a.uv1, first.uv1, last.uv1);
        if (bump2 || (m.third.levels > 1 && (m.t2.mip & 3u) == 2))
            g.c = rs8_quad_gradient(step, a.uv2, first.uv2, last.uv2);
        // Reuse the snapped weights for opaque textures too. Even a
        // one-ULP change in the sample position can cross a rounding
        // threshold. Outside the fan, preserve native interpolation.
        if (any(e < 0)) return;
        if (pass || (!directDXT5 && snapColors && m.s.shade != 1)) {
            MipColor value = alphaColors(a, first, last, colors, clipped, shade, rhw, m.s);
            v.diffuse = v.diffuseP = fixedCenter ? saturate(value.diffuse) : value.diffuse;
            v.secondary = v.secondaryP = fixedCenter ? saturate(value.secondary) : value.secondary;
        }
        // The fixed untextured variant still uses the snapped colour,
        // fog and depth above. No texture coordinate can contribute.
        if (diffuseOnly) return;
        bool second = !tintARGB && !directDXT5 && activeStage(m.second);
        bool third = second && activeStage(m.third);
        if (!affine) {
            float d = w.x * rhw.x + w.y * rhw.y + w.z * rhw.z;
            if (!(d > 0.f)) return;
            v.uv = alphaProjected(a.uv, first.uv, last.uv, w, rhw.xyz, d);
            if (second) v.uv1 = alphaProjected(a.uv1, first.uv1, last.uv1, w, rhw.xyz, d);
            if (third) v.uv2 = alphaProjected(a.uv2, first.uv2, last.uv2, w, rhw.xyz, d);
            return;
        }
        // Pixel programs use their ordinary affine coordinates.
        bool refine = !directDXT5 && m.s.test;
        v.uv = alphaUV(a.uv, first.uv, last.uv, w, hi, lo, inverse, refine);
        if (second) v.uv1 = alphaUV(a.uv1, first.uv1, last.uv1, w, hi, lo, inverse, refine);
        if (third) v.uv2 = alphaUV(a.uv2, first.uv2, last.uv2, w, hi, lo, inverse, refine);
    }
    fragment RasterColor rs8AlphaFragment(MeshInput srcIn [[stage_in]], RasterColor pixel,
                                           bool front [[front_facing]], uint face [[primitive_id]],
                                           MESH_COORDS
                                           device const uchar *ram [[buffer(2)]],
                                           constant Material &m [[buffer(3)]],
                                           device const AlphaVertex *src [[buffer(4)]],
                                           device const uint *indices [[buffer(5)]],
                                           constant Region &region [[buffer(6)]],
                                           constant float2 &shift [[buffer(7)]],
                                           device const RS8MeshState *state [[buffer(8)]],
                                           device const uint *cuts [[buffer(9)]]) {
        if (!MESH_VALID || m.s.cull == (front ? 2u : 3u)) return pixel;
        MeshOutput v = meshFragment(srcIn,shift);
        // Keep native derivatives for continuous filters and for samples
        // outside the snapped fan. Compute before divergent depth tests.
        Gradients g = {gradient(v.uv), gradient(v.uv1), gradient(v.uv2), float4(0.f)};
        uint z = meshDepth(m, v.position.z, v.clipZ, v.depthRange);
        uint pass = alphaPass(region);
        bool snappedZ = m.s.z == 1 && !m.output.slope;
        bool snapColors = snappedZ || (!m.s.z && (m.s.fog == 1 || m.s.fog == RS8_FOG_COLOR));
        int2 point = int2(uint2(v.position.xy))*256;
        alphaInterpolate(v, g, point, pass, m, src, indices + 3u*face, state, z, snappedZ, snapColors, cuts, face);
        // With stencil off, a failed depth test cannot modify either
        // word. Discard the fragment: writing back the fetched pair on
        // this early exit can zero both words on M4 Max. Keep the test
        // here for D16. Account for the stencil bits on packed planes.
        uint depthShift = rs8_is_s1(m.depth) ? 1u : m.depth.d24s8 && !rs8_is_z32u(m.depth) ? 8u : 0u;
        if (m.s.z && (!m.depth.d24s8 || (m.depth.d24s8 == 1 && !m.depth.func)) &&
            !(rs8_is_float_z(m.depth) ? rs8_compare_float_z(m.s.compareZ, z, pixel.value.y) :
              compare(m.s.compareZ, z, pixel.value.y >> depthShift))) {
            discard_fragment();
            return pixel;
        }
        meshColors(v, m.s);
        if (!diffuseOnly && (!all(isfinite(v.uv)) || !all(isfinite(v.uv1)) || !all(isfinite(v.uv2)))) return pixel;
        float4 color;
        if (directDXT5) {
            // The selector proved T0.xy is the only texture input.
            if (!all(abs(v.uv) <= 0x1p27f)) return pixel;
            // Run the same ALU as the ordinary vs_1_1 pixel path.
            device const RS8PSState *ps = reinterpret_cast<device const RS8PSState *>(ram + (m.program - 1));
            float4 tc[4] = {float4(v.uv,0.f,1.f)}, grad[4] = {g.a};
            float4 lod = float4(vsLod(g.a, ps->map[0].face[0], ps->map[0].stage), 0.f, 0.f, 0.f);
            float unused = 0.f;
            color = v.diffuse;
            if (!rs8_ps_pixel(ram, ps, tc, lod, grad, &color, v.secondary, &unused)) return pixel;
        } else color = meshLayers(v.diffuse, v.secondary, v.uv, v.uv1, v.uv2, g, m, ram, uint2(v.position.xy));
        return meshFinish(m, pixel, color, v.secondary, v.position, z, v.wide, !front);
    }

    // All indexed pixel programs share the same D24 plane. In
    // ps_1_4 any of six full coordinates can supply a dependent read.
    // Reuse the fixed-function clipping and depth grid. Keep every
    // component available for the second phase and adjacent lanes.
    struct ProgramVertex {
        AlphaVertex base;
        float4 t[8];
    };
    static_assert(sizeof(ProgramVertex) == 192, "indexed program vertex");
    kernel void rs8PrepareProgram(uint id [[thread_position_in_grid]], device const uint *raw [[buffer(0)]],
                                  constant RS8MeshState &c [[buffer(1)]], constant VSProgram &vs [[buffer(2)]],
                                  device ProgramVertex *dst [[buffer(3)]]) {
        VSOutput v = vsRun(id, raw, c, vs);
        dst[id] = ProgramVertex{alphaOutput(v, c), {v.t0, v.t1, v.t2, v.t3, v.t4, v.t5, v.t6, v.t7}};
    }
    vertex VSOutput rs8ProgramVertex(uint id [[vertex_id]], device const ProgramVertex *src [[buffer(0)]],
                                      constant RS8MeshState &c [[buffer(1)]]) {
        device const ProgramVertex &v = src[id];
        float4 p = meshCoverage(v.base.position, c);
        float4 d = float4(v.base.diffuse) * (1.f/255.f);
        float4 s = float4(v.base.secondary) * (1.f/255.f);
        return {p, d, s, d, s, v.t[0], v.t[1], v.t[2], v.t[3], v.t[4], v.t[5], v.t[6], v.t[7],
                c.material, c.wide, float2(p.z, p.w - p.z), c.guard.zw};
    }
    // Carry the three original corner weights through clipping.
    // Subtract the closest endpoint before blending a short edge.
    inline float4 blend14(float4 a, float4 b, float4 c, float3 k) {
        if (k.x >= k.y && k.x >= k.z) return fma(c-a, k.z, fma(b-a, k.y, a));
        if (k.y >= k.z) return fma(c-b, k.z, fma(a-b, k.x, b));
        return fma(b-c, k.y, fma(a-c, k.x, c));
    }
    inline void sampleProgram(thread RS8PSUV *q, device const RS8PSState *ps, thread uint &depth, thread VSOutput &v,
                         constant Material &m, thread Gradients &g,
                         thread float4 &dzx, thread float4 &dzy, thread float4 &dwx, thread float4 &dwy,
                         device const ProgramVertex *src, device const uint *indices,
                         device const RS8MeshState *state, device const uint *cuts, uint face, uint pass) {
        AlphaVertex a = src[indices[0]].base, b = src[indices[1]].base, c = src[indices[2]].base;
        // Reuse the UV fields for barycentric coordinates in the
        // unclipped triangle. mipPolygon interpolates them at every cut.
        bool clipped = any(int3(a.grid.x, b.grid.x, c.grid.x) == invalidGrid);
        mipBasis(a, b, c);
        RS8Offset offset = rs8_offset(pass);
        int2 point = int2(uint2(v.position.xy)) * 256 + int2(offset.x, offset.y);
        long3 e;
        float3 w;
        float inverse;
        MipColor colors[3];
        if (!alphaWeights(a, b, c, state[v.material], v.depthRange, point, m,
                          depth, m.s.z == 1, e, w, inverse, colors, cuts, v.material, face) || any(e < 0)) return;
        uint coords = state[v.material].sampled;
        float4 r = float4(gradientReciprocal(a.position.w), gradientReciprocal(b.position.w),
                          gradientReciprocal(c.position.w), 0.f);
        if (pass) {
            RS8Interpolants t = alphaSamples(e, a.grid, b.grid, c.grid, pass, inverse, r);
            w = t.center.xyz;
            if (!indexedPS20) {
                bool fixedCenter = state[v.material].legacy_profile && (!ps || !ps->program.count);
                MipColor value = alphaColors(a, b, c, colors, clipped, fixedCenter ? w : t.interior.xyz, r, m.s);
                v.diffuse = fixedCenter ? saturate(value.diffuse) : value.diffuse;
                v.secondary = fixedCenter ? saturate(value.secondary) : value.secondary;
            }
        }
        if (!coords) return;
        float2 u = float2(b.grid - a.grid) * (1.f / 256.f);
        float2 t = float2(c.grid - a.grid) * (1.f / 256.f);
        uint2 xy = uint2(v.position.xy);
        bool affine = r.x == r.y && r.y == r.z;
        bool lanes = indexedPS14 || indexedPS20;
        float4 step = !lanes && affine ? float4(t.y, -u.y, -t.x, u.x) * (65536.f * inverse) :
            rs8_quad_steps(xy.x, xy.y, float4(w, 0.f), r, u.x, u.y, t.x, t.y, 65536.f * inverse);
        if (lanes && (xy.x & 1u)) step.xy = -step.xy;
        if (lanes && (xy.y & 1u)) step.zw = -step.zw;
        if (!affine) w *= r.xyz;
        float d = w.x + w.y + w.z;
        if (!(d > 0.f)) return;
        // Nested derivatives need the opposite corner of the same
        // quad. With perspective its denominator differs from both
        // axial neighbours, including at the projection pole.
        bool diagonal = indexedPS20 &&
            (reinterpret_cast<device const RS8PS20State *>(ps)->helpers & RS8_PS2A_QUAD);
        float2 corner = 0.f;
        if (diagonal)
            corner = affine ? step.xy + step.zw :
                rs8_quad_corner(xy.x, xy.y, float4(w, 0.f), r, u.x, u.y, t.x, t.y, 65536.f * inverse);
        for (uint j = 0; j < (indexedPS20 ? 8u : indexedPS14 ? 6u : 4u); ++j) {
            if (!(coords & (1u << j))) continue;
            float4 v0 = src[indices[0]].t[j], v1 = src[indices[1]].t[j], v2 = src[indices[2]].t[j];
            float4 x = v0, y = v1, z = v2;
            if (clipped) {
                x = blend14(v0, v1, v2, float3(a.uv, a.uv1.x));
                y = blend14(v0, v1, v2, float3(b.uv, b.uv1.x));
                z = blend14(v0, v1, v2, float3(c.uv, c.uv1.x));
            } else if (b.uv.y == 0.f) {
                // alphaWeights swapped the last two corners.
                y = v2;
                z = v1;
            }
            float4 p = w.x * x + w.y * y + w.z * z;
            if (!affine) p = projectedDivide(p, d);
            p = select(p, x, (x == y) & (x == z));
            if (!lanes) {
                // Subtracting rounded samples can change the nearest
                // mip. Derive both axes directly from this triangle.
                float4 grad = rs8_quad_gradient(step, x.xy, y.xy, z.xy);
                // All four components must refer to the same clipped
                // triangle when an address instruction reads Z or W.
                float4 zw = rs8_quad_gradient(step, x.zw, y.zw, z.zw);
                dzx[j] = zw.x;
                dwx[j] = zw.y;
                dzy[j] = zw.z;
                dwy[j] = zw.w;
                if (j == 0) { g.a = grad; v.t0 = p; }
                else if (j == 1) { g.b = grad; v.t1 = p; }
                else if (j == 2) { g.c = grad; v.t2 = p; }
                else { g.d = grad; v.t3 = p; }
                continue;
            }
            // As in rs8_ps14_coord, preserve constant components and
            // derive all helpers from this triangle, even at an edge.
            q[0].t[j] = p;
            q[1].t[j] = p + (step.x * (y-x) + step.y * (z-x));
            q[2].t[j] = p + (step.z * (y-x) + step.w * (z-x));
            if (diagonal) q[3].t[j] = p + (corner.x * (y-x) + corner.y * (z-x));
        }
    }
    )
    @"\n#define PROGRAM_COORDS uint face [[primitive_id, function_constant(cachedProgram)]], "
    @"device const ProgramVertex *vertices [[buffer(4), function_constant(cachedProgram)]], "
    @"device const uint *indices [[buffer(5), function_constant(cachedProgram)]], "
    @"constant Region &region [[buffer(6), function_constant(cachedProgram)]], "
    @"device const RS8MeshState *state [[buffer(8), function_constant(cachedProgram)]], "
    @"device const uint *cuts [[buffer(9), function_constant(cachedProgram)]],\n"
    @"#define PROGRAM_SAMPLE if (cachedProgram) sampleProgram(q, ps, z, v, m, g, dzx, dzy, dwx, dwy, vertices, indices + 3u*face, state, cuts, face, alphaPass(region));\n"
    @"#else\n#define PROGRAM_COORDS\n#define PROGRAM_SAMPLE\n#endif\n"
