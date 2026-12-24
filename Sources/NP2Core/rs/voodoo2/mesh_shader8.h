// The guest stream is copied, validated and rebased before these draws.
// Fixed-function lighting matches lighting8.h. Metal performs indexed
// vertex reuse, homogeneous clipping and perspective interpolation.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
    MSL8(typedef float4 MeshVec;)
#define RS8_MESH_TYPES(...) MSL8(__VA_ARGS__)
#include "mesh_layout8.h"
    MSL8(
    static_assert(sizeof(RS8MeshState) == 1392, "indexed uniforms");
    struct MeshOutput {
        float4 position [[position]];
        float4 diffuse [[center_no_perspective]];
        float4 secondary [[center_no_perspective]];
        float2 uv;
        uint material [[flat]];
        uint wide [[flat]];
    };
    inline float4 meshMap(float4 v, constant float4 *m) {
        return v.x*m[0] + v.y*m[1] + v.z*m[2] + v.w*m[3];
    }
    inline float3 meshUnit(float3 v) {
        float n = dot(v, v);
        return n > 0 && isfinite(n) ? v * rsqrt(n) : float3(0.f);
    }
    inline float4 meshSource(uint source, float4 material, float4 a, float4 b) {
        return source == 1 ? a : source == 2 ? b : material;
    }
    inline MeshOutput meshAttributes(uint id, device const uint *raw,
                                     constant RS8MeshState &c, thread float4 &eyePosition) {
        device const uint *p = raw + id * c.stride;
        device const float *v = reinterpret_cast<device const float *>(p);
        float4 pos = meshMap(float4(v[0], v[1], v[2], 1.f), c.camera);
        eyePosition = pos;
        MeshOutput out;
        out.position = meshMap(pos, c.projection);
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
                    float square = dot(dir,dir), dist = sqrt(square);
                    if (dist > l.attenuation.w) continue;
                    float att = l.attenuation.x + dist*l.attenuation.y + square*l.attenuation.z;
                    if (!(att > 0)) continue;
                    intensity = 1.f / att;
                    if (dist > 0) dir *= 1.f / dist;
                    if (l.cone.w == 2.f) {
                        float angle = dot(dir, l.direction.xyz);
                        if (angle < l.cone.y) continue;
                        if (angle < l.cone.x)
                            intensity *= pow((angle-l.cone.y)/(l.cone.x-l.cone.y),l.cone.z);
                    }
                }
                float nl = max(dot(n, dir), 0.f);
                diffuse += intensity * (ka * l.ambient + nl * kd * l.diffuse);
                if (c.specular_on && nl > 0.f) {
                    float nh = max(0.f, dot(n, meshUnit(dir + eye)));
                    second += intensity * (c.fog.w == 0 ? 1.f : pow(nh, c.fog.w)) * ks * l.specular;
                }
            }
            diffuse.w = kd.w;
            second.w = 1.f;
        }
        if (c.fog_mode) {
            float dist = c.range_fog ? length(pos.xyz) : abs(pos.z);
            if (c.fog_mode == 3) {
                float range = c.fog.y - c.fog.x;
                second.w = range ? (c.fog.y-dist) / range : float(dist < c.fog.y);
            } else {
                float t = c.fog.z * dist;
                second.w = exp(c.fog_mode == 2 ? -t*t : -t);
            }
        }
        out.diffuse = floor(saturate(diffuse)*255.f + 0.5f) * (1.f/255);
        out.secondary = floor(saturate(second)*255.f + 0.5f) * (1.f/255);
        out.uv = float2(0.f);
        if (c.sampled) {
            float4 tc;
            if (!c.generate) {
                tc = float4(v[c.coord], 1, 0, 0);
                if (c.components > 1) tc.yz = float2(v[c.coord + 1], 1.f);
                if (c.components > 2) tc.zw = float2(v[c.coord + 2], 1.f);
                if (c.components > 3) tc.w = v[c.coord + 3];
            } else {
                float3 incident = meshUnit(pos.xyz);
                float3 uv = c.generate == 1 ? n : c.generate == 2 ? pos.xyz : incident - 2.f*dot(incident,n)*n;
                tc = float4(uv, 1.f);
            }
            if (c.transform) tc = meshMap(tc, c.texture);
            out.uv = tc.xy;
        }
        return out;
    }

    vertex MeshOutput rs8MeshVertex(uint id [[vertex_id]], device const uint *raw [[buffer(0)]],
                                    constant RS8MeshState &c [[buffer(1)]]) {
        float4 eye;
        return meshAttributes(id, raw, c, eye);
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
        float3 center [[flat]];
    };
    vertex PointOutput rs8PointVertex(uint id [[vertex_id]], device const uint *raw [[buffer(0)]],
                                      constant RS8MeshState &c [[buffer(1)]]) {
        float4 eye;
        MeshOutput v = meshAttributes(id, raw, c, eye);
        float size = c.point.x;
        if (c.fvf & 32) size = as_type<float>(raw[id * c.stride + ((c.fvf & 16) ? 6 : 3)]);
        if (c.attenuation.w > 0) {
            float d2 = dot(eye.xyz, eye.xyz);
            float q = c.attenuation.x + c.attenuation.y * sqrt(d2) + c.attenuation.z * d2;
            size = q > 0.f ? c.attenuation.w * size / sqrt(q) : c.point.z;
        }
        size = clamp(size, c.point.y, c.point.z);
        // The viewport includes a 128 px guard on each side. Clip
        // only behind the eye or past near/far, then scissor the square.
        float2 ndc = v.position.xy / v.position.w;
        float2 center = c.viewport.xy + (float2(ndc.x,-ndc.y) + 1.f) * c.viewport.zw;
        v.position.xy *= c.guard.xy;
        if (!(size > 0) || !all(isfinite(v.position)) || v.position.w <= 0.f)
            v.position = float4(0,0,-1,1);
        return {v.position, max(1.f/16, size), v.diffuse, v.secondary, v.uv,
                v.material, v.wide, uint(c.point.w), float3(center, size > 0.f ? 1.f/size : 0.f)};
    }
    inline RasterColor meshFinish(device const Style &s, RasterColor pixel, float4 src, float4 second,
                                  float2 position, uint z, uint wide) {
        if (s.test && !compare(s.cmp, uint(src.w * 255.f + .5f), s.reference)) return pixel;
        if (s.z && s.writeZ) pixel.value.y = z;
        if (s.specular) src.rgb = saturate(src.rgb + second.rgb);
        if (s.fog) {
            float3 fog = rgba(s.fogColor).rgb;
            src.rgb = fog + (src.rgb - fog) * second.w;
        }
        if (s.blend) {
            float4 dst = wide ? rgba(pixel.value.x | 0xff000000u) : expand(pixel.value.x, 1);
            src = src * weight(s.source, src, dst) + dst * weight(s.destination, src, dst);
        }
        if (wide) {
            uint3 col = uint3(saturate(src.rgb)*255.f + 0.5f);
            pixel.value.x = (col.x << 16) | (col.y << 8) | col.z;
        } else pixel.value.x = encode(src, uint2(position), s.dither);
        return pixel;
    }
    inline RasterColor meshShade(MeshOutput v, RasterColor pixel,
                                 device const Material *materials, device const uchar *ram) {
        device const Material &m = materials[v.material];
        device const Style &s = m.s;
        float2 uv = select(float2(0.f), v.uv, isfinite(v.uv));
        float2 texels = uv * float2(m.image.width, m.image.height);
        float2 dx = dfdx(texels), dy = dfdy(texels);
        uint z = uint(saturate(v.position.z - float(as_type<int>(s.bias))*(1.f/65535)) * 65535.f + .5f);
        if (s.z && !compare(s.compareZ, z, pixel.value.y)) return pixel;
        float4 src = v.diffuse, second = v.secondary;
        if (activeStage(m.image) && s.t.color != 1) {
            float lod = .5f * log2(max(1.e-20f, max(dot(dx,dx), dot(dy,dy))));
            float4 t = filtered(ram, m.image, s.t, uv, lod);
            src = combine(s.t, rgba(s.factor), src, src, t, second);
        }
        return meshFinish(s, pixel, src, second, v.position.xy, z, v.wide);
    }
    fragment RasterColor rs8MeshFragment(MeshOutput v [[stage_in]], RasterColor pixel,
                                          device const Material *materials [[buffer(1)]],
                                          device const uchar *ram [[buffer(2)]]) {
        return meshShade(v, pixel, materials, ram);
    }
    fragment RasterColor rs8PointFragment(PointOutput point [[stage_in]],
                                            RasterColor pixel,
                                            device const Material *materials [[buffer(1)]],
                                            device const uchar *ram [[buffer(2)]]) {
        // Native point_coord loses enough precision at exactly 0.5
        // to select the preceding texel on odd-sized sprites.
        float2 uv = (point.position.xy - point.center.xy) * point.center.z + .5f;
        MeshOutput v = {point.position, point.diffuse, point.secondary,
                        point.sprite ? uv : point.uv, point.material, point.wide};
        return meshShade(v, pixel, materials, ram);
    }
    )
#include "mesh_vs8.h"
