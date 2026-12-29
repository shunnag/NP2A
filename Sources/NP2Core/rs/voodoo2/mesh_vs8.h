// Shader Model 1.1 vertex execution on the GPU. The host checks all
// register spans, operand counts and element ranges before copying the
// fixed-size snapshot. No guest text or native code enters the compiler.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
    MSL8(
    struct VSOp { uchar op, result, mask, rows; uint a, b, c; };
    struct VSField { uchar offset, type, target; };
    struct VSProgram {
        float4 constants[96];
        VSOp op[128];
        VSField fields[16];
        uint count, inputs;
    };
    static_assert(sizeof(VSProgram) == 3648, "vertex program snapshot");
    template<class UV> struct VSVaryings {
        float4 position [[position]];
        float4 diffuse [[center_no_perspective]];
        float4 secondary [[center_no_perspective]];
        UV diffuseP, secondaryP;
        UV t0, t1, t2, t3, t4, t5, t6, t7;
        uint material [[flat]];
        uint wide [[flat]];
        float2 clipZ;
        float2 depthRange [[flat]];
    };
    using VSOutput = VSVaryings<float4>;
    using VSInput = VSVaryings<interpolant<float4, interpolation::perspective>>;
    inline float4 vsElement(device const uint *p, uint type) {
        if (type < 4) {
            float4 v = float4(as_type<float>(p[0]), 0, 0, 1);
            if (type > 0) v.y = as_type<float>(p[1]);
            if (type > 1) v.z = as_type<float>(p[2]);
            if (type > 2) v.w = as_type<float>(p[3]);
            return v;
        }
        if (type == 4) return rgba(p[0]);
        if (type == 5 || type == 8) {
            float4 v = float4(as_type<uchar4>(p[0]));
            return type == 5 ? v : v / 255.f;
        }
        // UDEC3 / DEC3N. The two high bits are padding.
        if (type == 13 || type == 14) {
            int3 n = int3((uint3(p[0]) >> uint3(0, 10, 20)) & 1023u);
            if (type == 13) return float4(float3(n), 1);
            return float4(max(-1.f, float3((n ^ 512) - 512) / 511.f), 1);
        }
        // SHORT, SHORTN, USHORTN and FLOAT16. Never fetch past a pair.
        uint2 u = uint2(p[0], 0);
        bool four = type == 7 || type == 10 || type == 12 || type == 16;
        if (four) u.y = p[1];
        float4 v;
        if (type >= 15) v = float4(as_type<half4>(u));
        else if (type >= 11) v = float4(as_type<ushort4>(u)) / 65535.f;
        else {
            v = float4(as_type<short4>(u));
            if (type >= 9) v = max(-1.f, v / 32767.f);
        }
        if (!four) v.w = 1.f;
        return v;
    }
    inline float4 vsRead(constant VSProgram &vs, thread const float4 *r, int addr, uint source) {
        uint reg = source & 255;
        float4 v;
        if (reg < 128) v = r[reg];
        else {
            int index = int(reg - 128) + ((source & 8192) ? addr : 0);
            v = uint(index) < 96 ? vs.constants[index] : float4(0.f);
        }
        uint s = source >> 16;
        if ((s & 255) != 228) v = float4(v[s & 3], v[(s >> 2) & 3], v[(s >> 4) & 3], v[(s >> 6) & 3]);
        return (source >> 24) ? -v : v;
    }
    inline float4 vsMath(uint op, float x) {
        float a = abs(x);
        if (op == 6) return float4(x != 0.f ? 1.f/x : copysign(FLT_MAX, x));
        if (op == 7) return float4(a != 0.f ? 1.f/sqrt(a) : FLT_MAX);
        if (op == 14) return float4(exp2(x));
        if (op == 15) return float4(a != 0.f ? log2(a) : -FLT_MAX);
        if (op == 78) return float4(exp2(floor(x)), x-floor(x), exp2(x), 1.f);
        if (a == 0.f) return float4(-FLT_MAX, 1.f, -FLT_MAX, 1.f);
        int e = 0;
        float m = frexp(a, e);
        return float4(float(e - 1), m * 2.f, log2(a), 1.f);
    }
    inline float vsDot(float4 a, float4 b) {
        return meshDot(a.xyz, b.xyz);
    }
    inline void vsStep(thread float4 *r, thread int &addr, constant VSProgram &vs, VSOp i) {
        float4 a = vsRead(vs, r, addr, i.a);
        float4 b = vsRead(vs, r, addr, i.b);
        float4 v;
        switch (i.op) {
        case 1: v = a; break;
        case 2: v = a + b; break;
        case 3: v = a - b; break;
        case 4: v = a * b + vsRead(vs, r, addr, i.c); break;
        case 5: v = a * b; break;
        case 6: case 7: case 14: case 15: case 78: case 79:
            v = vsMath(i.op, a.w); break;
        case 8: v = float4(vsDot(a,b)); break;
        case 9: v = float4(vsDot(a,b) + a.w*b.w); break;
        case 10: v = min(a,b); break;
        case 11: v = max(a,b); break;
        case 12: v = select(float4(0.f), float4(1.f), a < b); break;
        case 13: v = select(float4(0.f), float4(1.f), a >= b); break;
        case 16: {
            float exponent = clamp(a.w, -127.99609375f, 127.99609375f);
            float spec = a.x > 0.f && a.y > 0.f ? pow(a.y, exponent) : 0.f;
            v = float4(1.f, max(a.x, 0.f), spec, 1.f);
            break;
        }
        case 17: v = float4(1.f, a.y * b.y, a.z, b.w); break;
        case 19: v = a - floor(a); break;
        default:
            v = float4(0.f);
            for (uint j = 0; j < i.rows; ++j) {
                if (j) b = vsRead(vs, r, addr, i.b + j);
                v[j] = vsDot(a,b) + (i.op < 22 ? a.w*b.w : 0.f);
            }
        }
        if (i.result == 41) addr = abs(v.x) <= 256.f ? int(rint(v.x)) : 257;
        else if (i.mask == 15) r[i.result] = v;
        else r[i.result] = select(r[i.result], v, (uint4(i.mask) & uint4(1,2,4,8)) != 0);
    }
    inline VSOutput vsExit(thread const float4 *r, constant RS8MeshState &c) {
        float4 secondary = saturate(r[32]);
        if (c.fog_mode) secondary.a = saturate(r[29].x);
        // A NaN position discards its whole primitive in the rasterizer.
        float4 p = all(isfinite(r[28])) ? r[28] : float4(as_type<float>(0x7fc00000u));
        float4 a = floor(saturate(r[31])*255.f + .5f)*(1.f/255.f);
        float4 b = floor(secondary*255.f + .5f)*(1.f/255.f);
        return {p, a, b, a, b,
                r[33], r[34], r[35], r[36], r[37], r[38], r[39], r[40], c.material, c.wide,
                float2(p.z, p.w - p.z), c.guard.zw};
    }
    inline VSOutput vsRun(uint id, device const uint *raw, constant RS8MeshState &c,
                          constant VSProgram &vs) {
        float4 r[41] = {};
        int addr = 0;
        r[29] = r[31] = float4(1.f);
        device const uint *base = raw + id * c.stride;
        for (uint j = 0; j < vs.inputs; ++j) {
            VSField f = vs.fields[j];
            r[f.target] = vsElement(base + (f.offset >> 2), f.type);
        }
        for (uint pc = 0; pc < vs.count; ++pc) vsStep(r, addr, vs, vs.op[pc]);
        return vsExit(r, c);
    }
    inline VSOutput vsRaster(VSOutput v, constant RS8MeshState &c) {
        v.position = meshCoverage(v.position, c);
        return v;
    }
    vertex VSOutput rs8VSVertex(uint id [[vertex_id]], device const uint *raw [[buffer(0)]],
                                 constant RS8MeshState &c [[buffer(1)]],
                                 constant VSProgram &vs [[buffer(2)]]) {
        return vsRaster(vsRun(id, raw, c, vs), c);
    }
    )

// Specialize only the validated declaration and the decoded operands.
// Constants set by the game stay in the ordinary per-draw uniform buffer.
// Short programs may then use registers instead of a dynamically indexed
// array. The ordinary path remains available while compiling or on failure.
#define RS8_FIELDS(F) F(0) F(1) F(2) F(3) F(4) F(5) F(6) F(7) F(8) F(9) F(10) F(11) F(12) F(13) F(14) F(15)
#define RS8_OPS(F) RS8_FIELDS(F) \
    F(16) F(17) F(18) F(19) F(20) F(21) F(22) F(23) F(24) F(25) F(26) F(27) F(28) F(29) F(30) F(31) \
    F(32) F(33) F(34) F(35) F(36) F(37) F(38) F(39) F(40) F(41) F(42) F(43) F(44) F(45) F(46) F(47) \
    F(48) F(49) F(50) F(51) F(52) F(53) F(54) F(55) F(56) F(57) F(58) F(59) F(60) F(61) F(62) F(63)
#define RS8_DECLARE_FIELD(N) MSL8(constant uint vsField##N [[function_constant(16 + N)]];)
#define RS8_DECLARE_OP(N) MSL8(constant uint4 vsOp##N [[function_constant(64 + N)]];)
    RS8_FIELDS(RS8_DECLARE_FIELD)
    RS8_OPS(RS8_DECLARE_OP)
#define RS8_FETCH(N) MSL8(if (vsField##N != 0) { \
    uint f = vsField##N; \
    r[f >> 16] = vsElement(base + ((f & 255) >> 2), (f >> 8) & 255); \
})
#define RS8_STEP(N) MSL8(if (vsOp##N.x != 0) { \
    uint4 t = vsOp##N; \
    vsStep(r, addr, vs, VSOp{uchar(t.x), uchar(t.x >> 8), uchar(t.x >> 16), uchar(t.x >> 24), t.y, t.z, t.w}); \
})
    MSL8(
    inline VSOutput vsFast(uint id, device const uint *raw, constant RS8MeshState &c,
                           constant VSProgram &vs) {
        float4 r[41] = {};
        int addr = 0;
        r[29] = r[31] = float4(1.f);
        device const uint *base = raw + id * c.stride;
    )
        RS8_FIELDS(RS8_FETCH)
        RS8_OPS(RS8_STEP)
#undef RS8_FETCH
#undef RS8_STEP
#undef RS8_DECLARE_FIELD
#undef RS8_DECLARE_OP
#undef RS8_FIELDS
#undef RS8_OPS
    MSL8(
        return vsExit(r, c);
    }
    vertex VSOutput rs8FastVertex(uint id [[vertex_id]], device const uint *raw [[buffer(0)]],
                                 constant RS8MeshState &c [[buffer(1)]],
                                 constant VSProgram &vs [[buffer(2)]]) {
        return vsRaster(vsFast(id, raw, c, vs), c);
    }
    // For A/R with R = 1/W, the difference to a lane across R = 0
    // is singular. Match rs8_quad_steps and rs8_quad_corner by taking
    // the derivative at the centre. Sample 1/16 pixel in the opposite
    // direction, so R stays positive even at a pole exactly one pixel
    // away. Multiply the difference by (R - dR/16) / (-R/16).
    inline void vsLocalStep(thread RS8PSUV &dest, thread const RS8PSUV &origin, VSInput v,
                            float2 shift, float2 direction, float r, float delta,
                            thread float4 &dc, thread float4 &ds, thread const VSOutput &center,
                            constant Style &style) {
        float2 p = shift + direction * (1.f/16.f);
        RS8PSUV sample = {{meshTexture(v.t0,p), meshTexture(v.t1,p),
                           meshTexture(v.t2,p), meshTexture(v.t3,p),
                           meshTexture(v.t4,p), meshTexture(v.t5,p),
                           meshTexture(v.t6,p), meshTexture(v.t7,p)}};
        float scale = delta / r - 16.f;
        for (uint j = 0; j < (indexedPS20 ? 8u : 6u); ++j)
            dest.t[j] = origin.t[j] + scale * (sample.t[j] - origin.t[j]);
        if (indexedPS20 && style.shade == RS8_SHADE_PERSPECTIVE) {
            dc = scale * (meshTexture(v.diffuseP, p) - center.diffuseP);
            float fog = ds.w;
            ds = scale * (meshTexture(v.secondaryP, p) - center.secondaryP);
            if (style.fog == 1) ds.w = fog;
        }
    }
    )
#include "mesh_alpha8.h"
    MSL8(
    fragment RasterColor rs8VSFragment(VSInput srcIn [[stage_in]], RasterColor pixel,
                                        constant float2 &shift [[buffer(7)]],
                                        bool front [[front_facing]],
                                        MESH_COORDS
                                        PROGRAM_COORDS
                                        constant Material &m [[buffer(3)]],
                                        device const uchar *ram [[buffer(2)]]) {
        if (!MESH_VALID || m.s.cull == (front ? 2u : 3u)) return pixel;
        // Shader model 2 derivatives use the pixel centre across
        // shifted coverage passes, just like texture coordinates.
        float2 colorShift = indexedPS20 ? shift : float2(0.f);
        VSOutput v = {srcIn.position, srcIn.diffuse, srcIn.secondary,
                      meshTexture(srcIn.diffuseP,colorShift), meshTexture(srcIn.secondaryP,colorShift),
                      meshTexture(srcIn.t0,shift), meshTexture(srcIn.t1,shift),
                      meshTexture(srcIn.t2,shift), meshTexture(srcIn.t3,shift),
                      meshTexture(srcIn.t4,shift), meshTexture(srcIn.t5,shift),
                      meshTexture(srcIn.t6,shift), meshTexture(srcIn.t7,shift),
                      srcIn.material, srcIn.wide, srcIn.clipZ, srcIn.depthRange};
        constant Style &s = m.s;
        meshColors(v, s);
        Gradients g = {gradient(v.t0.xy), gradient(v.t1.xy), gradient(v.t2.xy), gradient(v.t3.xy)};
        float4 third = float4(v.t0.z, v.t1.z, v.t2.z, v.t3.z);
        float4 dzx = dfdx(third), dzy = dfdy(third);
        float4 fourth = float4(v.t0.w, v.t1.w, v.t2.w, v.t3.w);
        float4 dwx = dfdx(fourth), dwy = dfdy(fourth);
        // Capture adjacent lanes before any per-pixel rejection. Both
        // shader versions can derive coordinates from earlier samples.
        // ps_2_0 also allows the two input colors to feed a texture read.
        RS8PSUV q[4];
        RS8PS20Steps colors = {};
        if (indexedPS14 || indexedPS20) {
            q[0] = RS8PSUV{{v.t0, v.t1, v.t2, v.t3, v.t4, v.t5, v.t6, v.t7}};
            float2 sign = select(float2(1.f), float2(-1.f), (uint2(v.position.xy) & 1u) != 0);
            for (uint j = 0; j < (indexedPS20 ? 8u : 6u); ++j) {
                float4 t = q[0].t[j];
                q[1].t[j] = t + sign.x * dfdx(t);
                q[2].t[j] = t + sign.y * dfdy(t);
                if (indexedPS20) q[3].t[j] = quad_shuffle_xor(t, 3);
            }
            if (indexedPS20) {
                colors.dx = sign.x * dfdx(v.diffuse);
                colors.dy = sign.y * dfdy(v.diffuse);
                colors.sx = sign.x * dfdx(v.secondary);
                colors.sy = sign.y * dfdy(v.secondary);
                colors.dxy = quad_shuffle_xor(v.diffuse, 3) - v.diffuse;
                colors.sxy = quad_shuffle_xor(v.secondary, 3) - v.secondary;
                colors.phase = (uint(v.position.x) & 1) | ((uint(v.position.y) & 1) << 1);
            }
            float2 dw = float2(dfdx(v.position.w), dfdy(v.position.w));
            float r = v.position.w - dot(dw, shift);
            float2 delta = sign * dw;
            if (r > 0.f) {
                if (r + delta.x <= 0.f)
                    vsLocalStep(q[1], q[0], srcIn, shift, float2(sign.x,0.f), r, delta.x,
                                colors.dx, colors.sx, v, s);
                if (r + delta.y <= 0.f)
                    vsLocalStep(q[2], q[0], srcIn, shift, float2(0.f,sign.y), r, delta.y,
                                colors.dy, colors.sy, v, s);
                if (indexedPS20 && r + (delta.x + delta.y) <= 0.f)
                    vsLocalStep(q[3], q[0], srcIn, shift, sign, r, delta.x + delta.y,
                                colors.dxy, colors.sxy, v, s);
            }
        }
        device const RS8PSState *ps = (variant == 1 || directDXT5 || indexedPS14 || indexedPS20) && m.program ?
            reinterpret_cast<device const RS8PSState *>(ram + (m.program - 1)) : nullptr;
        uint z = meshDepth(m, v.position.z, v.clipZ, v.depthRange);
        PROGRAM_SAMPLE
        if (!m.depth.d24s8 && s.z && !(ps && ps->program.writes_depth) &&
            !compare(s.compareZ, z, pixel.value.y)) return pixel;
        if (!all(isfinite(v.t0.xy)) || !all(isfinite(v.t1.xy)) || !all(isfinite(v.t2.xy))) return pixel;
        float4 src;
        if (ps) {
            src = v.diffuse;
            float shaderDepth = 0.f;
            if (indexedPS20) {
                for (uint j = 0; j < 8; ++j)
                    if ((ps->program.coords & (1u << j)) && !all(abs(q[0].t[j]) <= 0x1p27f)) return pixel;
                auto state = reinterpret_cast<device const RS8PS20State *>(ps);
                if (!rs8_ps20_fragment(ram, state, q, float4(0.f), &src, v.secondary, 0,
                                       float4(0.f), &shaderDepth, colors)) return pixel;
            } else if (indexedPS14) {
                for (uint j = 0; j < 6; ++j)
                    if ((ps->program.coords & (1u << j)) && !all(abs(q[0].t[j]) <= 0x1p27f)) return pixel;
                if (ps->program.count) {
                    if (!rs8_ps14_fragment(ram, ps, q, float4(0.f), &src, v.secondary, 0,
                                           float4(0.f), &shaderDepth, rs8_phase(uint(v.position.x), uint(v.position.y)))) return pixel;
                } else {
                    float4 levels = 0.f, grad[6] = {};
                    float2 upper = 0.f;
                    for (uint j = 0; j < ps->program.addressing; ++j) {
                        device const RS8PSMap &map = ps->map[j];
                        if (!rs8_ps14_vary(&map)) continue;
                        float lod;
                        if (rs8_direct_cube(ps, j)) {
                            float4 t = q[0].t[j];
                            lod = rs8_direction_lod(&map, t, q[1].t[j] - t, q[2].t[j] - t, grad + j);
                        } else {
                            if (map.stage.minFilter > 3)
                                grad[j] = rs8_quad_gradient(float4(1,0,0,1), q[0].t[j].xy, q[1].t[j].xy, q[2].t[j].xy);
                            lod = rs8_ps_lod(&map, float4(1,0,0,1), q[0].t[j], q[1].t[j], q[2].t[j]);
                        }
                        if (j < 4) levels[j] = lod;
                        else upper[j-4] = lod;
                    }
                    rs8_ps_cascade(ram, ps, q[0].t, levels, grad, upper, &src, v.secondary, q[1].t, q[2].t);
                }
            } else {
                float4 tc[4] = {v.t0, v.t1, v.t2, v.t3};
                float4 grad[4] = {g.a, g.b, g.c, g.d};
                float4 lod = float4(0.f);
                for (uint j = 0; j < 4; ++j) {
                    if (!all(abs(tc[j]) <= 0x1p27f)) return pixel;
                    if (!(ps->program.samples & (1u << j))) continue;
                    device const RS8PSMap &map = ps->map[j];
                    if (rs8_direct_cube(ps, j) && rs8_ps14_vary(&map)) {
                        float4 dx = float4(grad[j].xy, dzx[j], 0.f);
                        float4 dy = float4(grad[j].zw, dzy[j], 0.f);
                        lod[j] = rs8_direction_lod(&map, tc[j], dx, dy, grad + j);
                    } else lod[j] = map.depth ? rs8_volume_lod(&map, grad[j], dzx[j], dzy[j]) :
                                               vsLod(grad[j], map.face[0], map.stage);
                }
                if (!directDXT5 && ps->legacy_steps) {
                    RS8LegacyCoords adj[2];
                    float2 sign = select(float2(1.f), float2(-1.f), (uint2(v.position.xy) & 1u) != 0);
                    float4 slopes[4] = {g.a, g.b, g.c, g.d};
                    for (uint j = 0; j < 4; ++j) {
                        adj[0].t[j] = tc[j] + sign.x * float4(slopes[j].xy, dzx[j], dwx[j]);
                        adj[1].t[j] = tc[j] + sign.y * float4(slopes[j].zw, dzy[j], dwy[j]);
                    }
                    if (!rs8_ps_pixel_lanes(ram, ps, tc, lod, grad, &src, v.secondary, &shaderDepth, adj)) return pixel;
                } else if (!rs8_ps_pixel(ram, ps, tc, lod, grad, &src, v.secondary, &shaderDepth)) return pixel;
            }
            if (s.z && ps->program.writes_depth) {
                z = encodeDepth(m, shaderDepth);
                if (!m.depth.d24s8 && !compare(s.compareZ, z, pixel.value.y)) return pixel;
            }
        } else src = meshLayers(v.diffuse, v.secondary, v.t0.xy, v.t1.xy, v.t2.xy, g, m, ram, uint2(v.position.xy));
        return meshFinish(m, pixel, src, v.secondary, v.position, z, v.wide, !front);
    }
    )
