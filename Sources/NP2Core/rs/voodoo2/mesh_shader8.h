// The guest stream is copied, validated and rebased before these draws.
// Fixed-function lighting matches lighting8.h. Metal performs indexed
// vertex reuse, homogeneous clipping and perspective interpolation.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#define RS8_LIGHT_POWER(...) MSL8(__VA_ARGS__)
#include "light_power8.h"
#define RS8_CAMERA_POSITION(...) MSL8(__VA_ARGS__)
#include "position8.h"
    // Adjacent indexed triangles can share UVs on their common edge,
    // yet require very different derivatives. Request per-triangle
    // barycentrics on supporting devices and reject invalid planes.
    // On Apple GPUs this keeps helper lanes on their own primitive.
    @"\n#ifdef RS8_BARYCENTRICS\n"
    @"#define MESH_COORDS float3 bary [[barycentric_coord, center_no_perspective]],\n"
    @"#define MESH_VALID all(isfinite(bary))\n"
    @"#else\n"
    @"#define MESH_COORDS\n"
    @"#define MESH_VALID true\n"
    @"#endif\n"
    MSL8(typedef float4 MeshVec;)
#define RS8_MESH_TYPES(...) MSL8(__VA_ARGS__)
#include "mesh_layout8.h"
    MSL8(
    static_assert(sizeof(RS8MeshState) == 1552, "indexed uniforms");
    template<class UV> struct MeshVaryings {
        float4 position [[position]];
        float4 diffuse [[center_no_perspective]];
        float4 secondary [[center_no_perspective]];
        float4 diffuseP, secondaryP;
        UV uv, uv1, uv2;
        uint material [[flat]];
        uint wide [[flat]];
        float2 clipZ;
        float2 depthRange [[flat]];
    };
    using MeshOutput = MeshVaryings<float2>;
    using MeshInput = MeshVaryings<interpolant<float2, interpolation::perspective>>;
    // Each pass moves the viewport to one coverage location. Fetch
    // the attributes at the original pixel centre for every pass.
    // Metal accepts offsets from the upper-left on a 1/16 pixel grid.
    template<class T> inline T meshTexture(interpolant<T, interpolation::perspective> uv,
                                           float2 shift) {
        return any(shift != 0.f) ? uv.interpolate_at_offset(.5f-shift) : uv.interpolate_at_center();
    }
    inline MeshOutput meshFragment(MeshInput v, float2 shift) {
        return {v.position, v.diffuse, v.secondary, v.diffuseP, v.secondaryP,
                meshTexture(v.uv,shift), meshTexture(v.uv1,shift), meshTexture(v.uv2,shift),
                v.material, v.wide, v.clipZ, v.depthRange};
    }
    // Use native perspective interpolation through the clipper. The
    // standard vertex fog ramp still uses screen weights.
    template<class T> inline void meshColors(thread T &v, constant Style &s) {
        if (s.shade == RS8_SHADE_PERSPECTIVE) {
            v.diffuse = v.diffuseP;
            float fog = v.secondary.w;
            v.secondary = v.secondaryP;
            if (s.fog == 1) v.secondary.w = fog;
        }
    }

    inline float4 meshMap(float4 v, constant float4 *m) {
        return v.x*m[0] + v.y*m[1] + v.z*m[2] + v.w*m[3];
    }
    // Match rs8_dot and rs8_unit before conversion to 8-bit colours.
    // A fused dot or a single rsqrt can move an entire highlight.
    inline float meshDot(float3 a, float3 b) {
        return a.x*b.x + a.y*b.y + a.z*b.z;
    }
    inline float3 meshUnit(float3 v) {
        float n = meshDot(v, v);
        return n > 0 && isfinite(n) ? v * gradientReciprocal(precise::sqrt(n)) : float3(0.f);
    }
    inline float4 meshSource(uint source, float4 material, float4 a, float4 b) {
        return source == 1 ? a : source == 2 ? b : material;
    }
    inline MeshOutput meshAttributes(uint id, device const uint *raw,
                                     constant RS8MeshState &c, thread float4 &eyePosition) {
        device const uint *p = raw + id * c.stride;
        device const float *v = reinterpret_cast<device const float *>(p);
        float4 model = float4(v[0], v[1], v[2], 1.f);
        float4 pos = rs8_camera_position(model, c.camera);
        eyePosition = pos;
        MeshOutput out;
        out.position = c.folded ? rs8_legacy_spans(model, c.projection) : rs8_clip_position(pos, c.projection);
        out.clipZ = float2(out.position.z, out.position.w - out.position.z);
        out.depthRange = c.guard.zw;
        out.material = c.material;
        out.wide = c.wide;
        float3 n = float3(0.f);
        if (c.fvf & 16) {
            n = meshMap(float4(v[3], v[4], v[5], 0.f), c.normal).xyz;
            if (c.normalize_normal) n = meshUnit(n);
        }
        uint a = (c.fvf & 16 ? 6 : 3) + uint(bool(c.fvf & 32));
        float4 diffuse = float4(1.f), second = float4(1.f);
        if (c.fvf & 64) diffuse = rgba(p[a++]);
        if (c.fvf & 128) second = rgba(p[a]);
        if (c.lighting) {
            float4 kd = meshSource(c.kd, c.diffuse, diffuse, second);
            float4 ks = meshSource(c.ks, c.specular, diffuse, second);
            float4 ka = meshSource(c.ka, c.ambient, diffuse, second);
            float4 ke = meshSource(c.ke, c.emissive, diffuse, second);
            float3 eye = c.local_viewer ? -meshUnit(pos.xyz) : float3(0,0,-1);
            diffuse = ke + ka * c.global;
            second = float4(0.f);
            for (uint i=0; i<c.count; ++i) {
                constant RS8MeshLight &l = c.lamps[i];
                float3 dir = l.direction.xyz;
                float intensity = 1.f;
                if (l.cone.w != 3.f) {
                    dir = l.position.xyz - pos.xyz;
                    float square = meshDot(dir, dir), dist = precise::sqrt(square);
                    if (dist > l.attenuation.w) continue;
                    float att = l.attenuation.x + dist*l.attenuation.y + square*l.attenuation.z;
                    if (!(att > 0)) continue;
                    intensity = isfinite(att) ? gradientReciprocal(att) : 0.f;
                    if (dist > 0) dir *= gradientReciprocal(dist);
                    if (l.cone.w == 2.f) {
                        float angle = meshDot(dir, l.direction.xyz);
                        if (angle < l.cone.y) continue;
                        if (angle < l.cone.x)
                            intensity *= rs8_light_power((angle-l.cone.y)/(l.cone.x-l.cone.y),l.cone.z);
                    }
                }
                float nl = max(meshDot(n, dir), 0.f);
                diffuse += intensity * (ka * l.ambient + nl * kd * l.diffuse);
                if (c.specular_on && nl > 0.f) {
                    float nh = max(0.f, meshDot(n, meshUnit(dir + eye)));
                    second += intensity * rs8_light_power(nh, c.fog.w) * ks * l.specular;
                }
            }
            diffuse.w = kd.w;
            second.w = 1.f;
        }
        if (c.fog_mode) {
            float dist = c.range_fog ? precise::sqrt(meshDot(pos.xyz, pos.xyz)) : abs(pos.z);
            if (c.fog_mode == 3) {
                float range = c.fog.y - c.fog.x;
                second.w = range ? (c.fog.y-dist) / range : float(dist < c.fog.y);
            } else {
                float t = c.fog.z * dist;
                second.w = rs8_fog_exp(c.fog_mode == 2 ? t*t : t);
            }
        }
        float rounding = c.legacy_profile ? 0.f : .5f;
        out.diffuse = floor(saturate(diffuse)*255.f + rounding) * (1.f/255);
        out.secondary = floor(saturate(second)*255.f + rounding) * (1.f/255);
        out.diffuseP = out.diffuse;
        out.secondaryP = out.secondary;
        float2 coords[3] = {};
        for (unsigned j = 0; j < 3; ++j) {
            if (!(c.sampled & (1u << j))) continue;
            constant RS8MeshCoord &slot = c.slot[j];
            float4 tc;
            if (!slot.generate && !slot.components) {
                tc = float4(0, 0, 1, 0);
            } else if (!slot.generate) {
                tc = float4(v[slot.coord], 1, 0, 0);
                if (slot.components > 1) tc.yz = float2(v[slot.coord + 1], 1.f);
                if (slot.components > 2) tc.zw = float2(v[slot.coord + 2], 1.f);
                if (slot.components > 3) tc.w = v[slot.coord + 3];
            } else {
                float3 incident = meshUnit(pos.xyz);
                float3 uv = slot.generate == 1 ? n : slot.generate == 2 ? pos.xyz : incident - 2.f*meshDot(incident,n)*n;
                tc = float4(uv, 1.f);
            }
            if (slot.transform) tc = meshMap(tc, slot.texture);
            coords[j] = tc.xy;
        }
        out.uv = coords[0];
        out.uv1 = coords[1];
        out.uv2 = coords[2];
        return out;
    }

    // Folded draws keep the original spans for meshSnapXY. Recover
    // homogeneous coordinates only for clipping and mip group bounds.
    template<class State> inline float4 meshClipPosition(float4 p, State &c) {
        if (c.folded == RS8_FOLD_SCALE) p.xy *= c.guard.xy;
        if (c.folded) p.xy -= p.ww;
        return p;
    }

    // Quantize coverage and interpolation together. The legacy viewport
    // uses the lower left of clip space. See rs8_legacy_viewport.
    inline float2 meshSnapXY(float2 xy, float4 p, float invW, float4 viewport, RS8MeshGrid grid,
                             bool legacy, uint folded) {
        if (!legacy || grid.step == 1) return round(xy * grid.scale);
        float r = rs8_legacy_reciprocal(p.w, invW);
        float2 base = viewport.xy - viewport.zw + 1.e-6f;
        float2 span = folded ? p.xy : p.xy + p.ww;
        float2 offset = span * r;
        if (folded != RS8_FOLD_SCALE) offset *= viewport.zw;
        return rint((base + offset) * grid.scale);
    }

    // The hardware perspective divide can land on the other side of a
    // 1/256 px rounding boundary from rs8_project. Only move coordinates
    // within 1/8 subpixel of a midpoint, by at most 1/2048 px. Snapping
    // all the way to the grid would move intersections during clipping.
    // In four-bit mode move all the way to the coarser grid, including
    // before clipping. Match rs8_coverage_vertex. Points are separate.
    template<class State> inline float4 meshCoverage(float4 raw, State &c) {
        float4 p = meshClipPosition(raw, c);
        bool2 inside = abs(p.xy) <= 1.5f * p.w;
        bool outside = !all(inside);
        RS8MeshGrid grid = c.raster.grid;
        if (p.w >= 1.e-12f && p.w < 1.e18f && p.z >= 0.f && p.z <= p.w &&
            (!outside || (c.legacy_profile && grid.step > 1))) {
            float invW = 1.f / p.w;
            float2 ndc = p.xy * invW;
            float2 xy = fma(ndc, c.viewport.zw, c.viewport.xy);
            if (outside && !all(abs(xy) <= 8192.f)) return p;
            float2 snap = meshSnapXY(xy, raw, invW, c.viewport, grid, c.legacy_profile, c.folded);
            float2 d = snap * grid.inverse - xy;
            float2 shift = d - clamp(d, -grid.tolerance, grid.tolerance);
            float2 adjusted = fma(shift * c.guard.xy, float2(p.w), p.xy);
            if (!outside || all((abs(adjusted) <= 1.5f * p.w) == inside)) p.xy = adjusted;
        }
        return p;
    }

    vertex MeshOutput rs8MeshVertex(uint id [[vertex_id]], device const uint *raw [[buffer(0)]],
                                    constant RS8MeshState &c [[buffer(1)]]) {
        float4 eye;
        MeshOutput v = meshAttributes(id, raw, c, eye);
        v.position = meshCoverage(v.position, c);
        return v;
    }
    struct PointOutput {
        float4 position [[position]];
        float size [[point_size]];
        float4 diffuse;
        float4 secondary;
        float2 uv;
        uint material [[flat]];
        uint wide [[flat]];
        uint sprite [[flat]];
        float4 center [[flat]];
    };
    vertex PointOutput rs8PointVertex(uint id [[vertex_id]], device const uint *raw [[buffer(0)]],
                                      constant RS8MeshState &c [[buffer(1)]],
                                      constant float2 &shift [[buffer(7)]]) {
        MeshOutput v;
        float size = c.raster.point.x, depth;
        float2 xy;
        if ((c.fvf & 14) == 4) {
            device const uint *p = raw + id * c.stride;
            xy = float2(as_type<float>(p[0]), as_type<float>(p[1]));
            depth = as_type<float>(p[2]);
            uint at = 4;
            if (c.fvf & 32) size = as_type<float>(p[at++]);
            size = clamp(size, c.raster.point.y, c.raster.point.z);
            if (depth < c.guard.z || depth > c.guard.w) size = 0.f;
            // The fragment uses the original Z. Keep rasterizer Z in
            // the clip range and ignore RHW, constant across the sprite.
            v.position = float4(0.f,0.f,.5f,1.f);
            v.diffuse = c.fvf & 64 ? rgba(p[at++]) : float4(1.f);
            v.secondary = c.fvf & 128 ? rgba(p[at]) : float4(0,0,0,1);
            v.uv = float2(0.f);
            v.material = c.material;
            v.wide = c.wide;
        } else {
            float4 eye;
            v = meshAttributes(id, raw, c, eye);
            if (c.fvf & 32) size = as_type<float>(raw[id * c.stride + ((c.fvf & 16) ? 6 : 3)]);
            if (c.attenuation.w > 0) {
                float d2 = dot(eye.xyz, eye.xyz);
                float q = c.attenuation.x + c.attenuation.y * sqrt(d2) + c.attenuation.z * d2;
                size = q > 0.f ? c.attenuation.w * size / sqrt(q) : c.raster.point.z;
            }
            size = clamp(size, c.raster.point.y, c.raster.point.z);
            float3 ndc = v.position.xyz / v.position.w;
            xy = (c.viewport.xy - .5f) + (float2(ndc.x,-ndc.y) + 1.f) * c.viewport.zw;
            depth = fma(c.guard.w - c.guard.z, saturate(ndc.z), c.guard.z);
        }
        // Treat a sprite as a square on the D3D sample grid. Compute
        // the half-open range of covered pixels for this sample, then
        // put Metal's edges safely between adjacent pixel centres.
        // The two spans differ by at most one, so their mean diameter
        // leaves a margin of at least 1/4 pixel on both axes.
        // Round the four edges only once. TwoSum recovers the low
        // bits when adding the radius first rounded to a grid tie.
        float4 a = xy.xyxy * 256.f, b = size * float4(-128,-128,128,128);
        float4 edge = a + b, addend = edge - a;
        float4 residual = (a - (edge - addend)) + (b - addend);
        float4 grid = round(edge), delta = edge - grid;
        grid += select(float4(0.f), 2.f * delta, (abs(delta) == .5f) & (residual * delta > 0.f));
        float4 bounds = ceil(grid * (1.f / 256.f) - shift.xyxy);
        float2 from = bounds.xy, to = bounds.zw;
        float2 span = to - from;
        float2 center = (from + to) * .5f + shift - c.viewport.xy;
        v.position.xy = (center - c.viewport.zw) * c.guard.xy * v.position.w;
        if (!(size > 0) || any(span <= 0.f) || !all(isfinite(v.position)) || v.position.w <= 0.f)
            v.position = float4(0,0,-1,1);
        return {v.position, max(1.f, (span.x + span.y) * .5f), v.diffuse, v.secondary, v.uv,
                v.material, v.wide, uint(c.raster.point.w), float4(xy, size > 0.f ? 1.f/size : 0.f, depth)};
    }
    // Interpolate Z and W-Z in homogeneous space. The common perspective
    // divisor cancels, even on a triangle with a vertex on the eye plane.
    // Measure from the nearer endpoint to retain low bits at both ends.
    // Keep the rasterizer plane for slope bias and for constant depth
    // with varying W, where interpolation can break a later EQUAL test.
    // With constant Z and W the rasterizer's viewport conversion can
    // differ by two D24 codes. Use the CPU's division and viewport FMA.
    inline uint meshDepth(constant Material &m, float z, float2 clipZ, float2 depthRange) {
        float dz = depthOffset(m);
        // A single float step can also cross a D16 rounding threshold.
        bool projected = m.s.z == 1 || m.depth.d24s8;
        if (m.output.slope || projected) {
            float slope = max(abs(dfdx(z)), abs(dfdy(z)));
            if (m.output.slope) dz += as_type<float>(m.output.slope) * slope;
            float w = clipZ.x + clipZ.y;
            float dw = max(abs(dfdx(w)), abs(dfdy(w)));
            float dtail = max(abs(dfdx(clipZ.y)), abs(dfdy(clipZ.y)));
            if (projected && w > 0.f && isfinite(w)) {
                float range = depthRange.y - depthRange.x;
                // A distant ramp can be shallower than one step of the
                // hardware depth plane. Adding Z and W-Z to recover W
                // may itself round by one float step between lanes.
                bool shallow = clipZ.y < clipZ.x && (dtail > 0.f || dw > 0.f) &&
                               dw <= w * 0x1p-23f;
                if (slope > 0.f || shallow) {
                    if (m.s.z == 1 && clipZ.x >= clipZ.y && depthRange.x == 0.f &&
                        depthRange.y == 1.f && m.s.fog != 2) {
                        float farDepth = saturate(projectedDivide(clipZ.y, w));
                        if (rs8_is_float_z(m.depth)) return rs8_plane32f(farDepth, dz, true);
                        if (rs8_is_z32u(m.depth)) return rs8_plane32u(farDepth, dz, true);
                        if (rs8_is_z20e4(m.depth)) return rs8_pack20e4(rs8_plane32f(farDepth, dz, true));
                        return rs8_is_s1(m.depth) ? rs8_plane15(farDepth, dz, true) :
                               rs8_plane_depth(farDepth, dz, true, m.depth.d24s8);
                    }
                    z = clipZ.x < clipZ.y ? depthRange.x + range * saturate(clipZ.x / w)
                                          : depthRange.y - range * saturate(clipZ.y / w);
                } else if (dw == 0.f) {
                    z = fma(range, saturate(clipZ.x / w), depthRange.x);
                }
            }
        }
        if (rs8_is_z32u(m.depth)) return rs8_plane32u(z, dz, false);
        return encodeDepth(m, z + dz);
    }
    inline RasterColor meshFinish(constant Material &m, RasterColor pixel, float4 src, float4 second,
                                  float4 position, uint z, uint wide, bool back) {
        constant Style &s = m.s;
        if (s.test && !rs8_alpha_test(s.cmp, src.w, s.reference,
                                      !m.program && (m.direct & RS8_FILTER_5))) return pixel;
        uint depth = pixel.value.y;
        bool visible = depthRejection(m, z, depth, back, 0u) == 0;
        pixel.value.y = depth;
        if (!visible) return pixel;
        if (s.specular) src.rgb = saturate(src.rgb + second.rgb);
        if (s.fog) {
            float3 fog = rgba(s.fogColor).rgb;
            float factor = (s.fog & 8u) ? rs8_pixel_fog(s.fog, m.fogTable[1], m.fogTable[2],
                                                         m.fogTable[3], position.z, position.w) : second.w;
            src.rgb = fog + (src.rgb - fog) * factor;
        }
        pixel.value.x = finishColor(m, src, pixel.value.x, wide, uint2(position.xy));
        return pixel;
    }
    // Derivatives require the entire fragment quad, including helpers
    // at triangle boundaries. Capture them before the first depth,
    // alpha or texture-dependent branch, then scale to the chosen mip.
    struct Gradients { float4 a, b, c, d; };
    inline float4 gradient(float2 uv) { return float4(dfdx(uv), dfdy(uv)); }
    template<class I, class S>
    inline float vsLod(float4 g, I &im, S &s, bool legacy = false) {
        if (!rs8_lod_varies(im.levels, s.mip, s.minFilter, s.mag)) return 0.f;
        return legacy ? rs8_legacy_lod(g, im.width, im.height) : rs8_gradient_lod(g, im.width, im.height);
    }
    inline float4 meshLayers(float4 diffuse, float4 second, float2 uv, float2 uv1, float2 uv2,
                             Gradients g, constant Material &m, device const uchar *ram, uint2 xy) {
        constant Style &s = m.s;
        float4 src = diffuse;
        if (diffuseOnly || !activeStage(m.image) || s.t.color == 1) return src;
        float4 factor = rgba(s.factor);
        float4 temp = 0.f;
        bool legacy = !m.program && rs8_mip_extent(m.direct);
        bool fiveBits = !m.program && (m.direct & RS8_FILTER_5);
        float lod1 = vsLod(g.b, m.second, m.t1, legacy), lod2 = vsLod(g.c, m.third, m.t2, legacy);
        float lod = vsLod(g.a, m.image, s.t, legacy);
        float4 t = filteredGrad(ram, m.image, s.t, uv, lod, g.a, 0.f, fiveBits);
        if (tintARGB) {
            float4 c = t * diffuse;
            if (s.t.alpha == 2) c.w = t.w;
            return saturate(c);
        }
        float light = 1.f;
        if (s.t.color == 22 || s.t.color == 23) {
            if (varyingLod(m.second, m.t1)) {
                g.b = bumpGradient(ram, m.image, s.t, m, xy, uv, t, lod, g.a, g.b);
                lod1 = rs8_gradient_lod(g.b, m.second.width, m.second.height);
            }
            uv1.x += t.x*m.bump[0] + t.y*m.bump[2];
            uv1.y += t.x*m.bump[1] + t.y*m.bump[3];
            if (s.t.color == 23) light = saturate(t.z*m.bump[4] + m.bump[5]);
        } else src = rs8_cascade(s.t, factor, diffuse, src, t, second, &temp, 0);
        if (baseOnly || variant == 6 || !activeStage(m.second)) return src;
        float4 other = filteredGrad(ram, m.second, m.t1, uv1, lod1, g.b, 0.f, fiveBits);
        other.rgb *= light;
        light = 1.f;
        if (m.t1.color == 22 || m.t1.color == 23) {
            if (varyingLod(m.third, m.t2)) {
                g.c = bumpGradient(ram, m.second, m.t1, m, xy, uv1, other, lod1, g.b, g.c);
                lod2 = rs8_gradient_lod(g.c, m.third.width, m.third.height);
            }
            uv2.x += other.x*m.bump[0] + other.y*m.bump[2];
            uv2.y += other.x*m.bump[1] + other.y*m.bump[3];
            if (m.t1.color == 23) light = saturate(other.z*m.bump[4] + m.bump[5]);
        } else src = rs8_cascade(m.t1, factor, diffuse, src, other, second, &temp,
                                  m.second.levels ? rs8_premod(s.t) : 0u);
        if (activeStage(m.third)) {
            float4 last = filteredGrad(ram, m.third, m.t2, uv2, lod2, g.c, 0.f, fiveBits);
            last.rgb *= light;
            src = rs8_cascade(m.t2, factor, diffuse, src, last, second, &temp,
                              m.third.levels ? rs8_premod(m.t1) : 0u);
        }
        return src;
    }
    inline RasterColor meshShade(MeshOutput v, RasterColor pixel,
                                 constant Material &m, device const uchar *ram, bool back,
                                 float inverse_size = 0.f) {
        constant Style &s = m.s;
        meshColors(v, s);
        Gradients g = {gradient(v.uv), gradient(v.uv1), gradient(v.uv2), float4(0.f)};
        if (inverse_size > 0.f) g.a = rs8_sprite_gradient(inverse_size);
        uint z = meshDepth(m, v.position.z, v.clipZ, v.depthRange);
        if (!all(isfinite(v.uv)) || !all(isfinite(v.uv1)) || !all(isfinite(v.uv2))) return pixel;
        if (!m.depth.d24s8 && s.z && !compare(s.compareZ, z, pixel.value.y)) return pixel;
        float4 second = v.secondary;
        float4 src = meshLayers(v.diffuse, second, v.uv, v.uv1, v.uv2, g, m, ram, uint2(v.position.xy));
        return meshFinish(m, pixel, src, second, v.position, z, v.wide, back);
    }
    fragment RasterColor rs8MeshFragment(MeshInput v [[stage_in]], RasterColor pixel,
                                          constant float2 &shift [[buffer(7)]],
                                          bool front [[front_facing]],
                                          MESH_COORDS
                                          constant Material &m [[buffer(3)]],
                                          device const uchar *ram [[buffer(2)]]) {
        if (!MESH_VALID || m.s.cull == (front ? 2u : 3u)) return pixel;
        return meshShade(meshFragment(v,shift), pixel, m, ram, !front);
    }
    fragment RasterColor rs8PointFragment(PointOutput point [[stage_in]],
                                            RasterColor pixel,
                                            constant Material &m [[buffer(3)]],
                                            device const uchar *ram [[buffer(2)]]) {
        // Native point_coord loses enough precision at exactly 0.5
        // to select the preceding texel on odd-sized sprites.
        float2 uv = rs8_sprite_uv(point.position.xy - .5f, point.center.xy, point.center.z);
        MeshOutput v = {point.position, point.diffuse, point.secondary,
                        point.diffuse, point.secondary,
                        point.sprite ? uv : point.uv, float2(0.f), float2(0.f), point.material, point.wide,
                        float2(0.f), float2(0.f)};
        // The hardware viewport can round D24 differently from Z/W.
        // A whole point has the depth computed at its original center.
        v.position.z = point.center.w;
        return meshShade(v, pixel, m, ram, false, point.sprite ? point.center.z : 0.f);
    }
    )
#include "mesh_vs8.h"
