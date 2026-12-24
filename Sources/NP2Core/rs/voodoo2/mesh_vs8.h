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
    struct VSOutput {
        float4 position [[position]];
        float4 diffuse [[center_no_perspective]];
        float4 secondary [[center_no_perspective]];
        float4 t0, t1, t2, t3;
        uint material [[flat]];
        uint wide [[flat]];
    };
    inline float4 vsElement(device const uint *p, uint type) {
        if (type < 4) {
            float4 v = float4(as_type<float>(p[0]), 0, 0, 1);
            if (type > 0) v.y = as_type<float>(p[1]);
            if (type > 1) v.z = as_type<float>(p[2]);
            if (type > 2) v.w = as_type<float>(p[3]);
            return v;
        }
        if (type == 4) return rgba(p[0]);
        if (type == 5) return float4(as_type<uchar4>(p[0]));
        float4 v = float4(float2(as_type<short2>(p[0])), 0, 1);
        if (type == 7) v.zw = float2(as_type<short2>(p[1]));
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
        return a.x*b.x + a.y*b.y + a.z*b.z;
    }
    vertex VSOutput rs8VSVertex(uint id [[vertex_id]], device const uint *raw [[buffer(0)]],
                                 constant RS8MeshState &c [[buffer(1)]],
                                 constant VSProgram &vs [[buffer(2)]]) {
        float4 r[41] = {};
        int addr = 0;
        r[29] = r[31] = float4(1.f);
        device const uint *base = raw + id * c.stride;
        for (uint j = 0; j < vs.inputs; ++j) {
            VSField f = vs.fields[j];
            r[f.target] = vsElement(base + (f.offset >> 2), f.type);
        }
        for (uint pc = 0; pc < vs.count; ++pc) {
            VSOp i = vs.op[pc];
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
        float4 secondary = saturate(r[32]);
        if (c.fog_mode) secondary.a = saturate(r[29].x);
        // A NaN position discards its whole primitive in the rasterizer.
        float4 p = all(isfinite(r[28])) ? r[28] : float4(as_type<float>(0x7fc00000u));
        return {p, floor(saturate(r[31])*255.f + .5f)*(1.f/255.f),
                floor(secondary*255.f + .5f)*(1.f/255.f),
                r[33], r[34], r[35], r[36], c.material, c.wide};
    }
    inline float vsLod(float2 uv, device const Image &im) {
        float2 t = uv * float2(im.width, im.height);
        float2 dx = dfdx(t), dy = dfdy(t);
        return .5f * log2(max(1.e-20f, max(dot(dx,dx), dot(dy,dy))));
    }
    inline float4 vsLayer(VSOutput v, device const Material &m, device const uchar *ram) {
        device const Style &s = m.s;
        float4 src = v.diffuse;
        if (!activeStage(m.image) || s.t.color == 1) return src;
        float2 uv = v.t0.xy, uv1 = v.t1.xy, uv2 = v.t2.xy;
        float4 factor = rgba(s.factor);
        float lod1 = vsLod(uv1, m.second), lod2 = vsLod(uv2, m.third);
        float4 t = filtered(ram, m.image, s.t, uv, vsLod(uv, m.image));
        float light = 1.f;
        if (s.t.color == 22 || s.t.color == 23) {
            uv1.x += t.x*m.bump[0] + t.y*m.bump[2];
            uv1.y += t.x*m.bump[1] + t.y*m.bump[3];
            if (s.t.color == 23) light = saturate(t.z*m.bump[4] + m.bump[5]);
        } else src = combine(s.t, factor, v.diffuse, src, t, v.secondary);
        if (!activeStage(m.second)) return src;
        float4 other = filtered(ram, m.second, m.t1, uv1, lod1);
        other.rgb *= light;
        light = 1.f;
        if (m.t1.color == 22 || m.t1.color == 23) {
            uv2.x += other.x*m.bump[0] + other.y*m.bump[2];
            uv2.y += other.x*m.bump[1] + other.y*m.bump[3];
            if (m.t1.color == 23) light = saturate(other.z*m.bump[4] + m.bump[5]);
        } else src = combine(m.t1, factor, v.diffuse, src, other, v.secondary);
        if (activeStage(m.third)) {
            float4 last = filtered(ram, m.third, m.t2, uv2, lod2);
            last.rgb *= light;
            src = combine(m.t2, factor, v.diffuse, src, last, v.secondary);
        }
        return src;
    }
    fragment RasterColor rs8VSFragment(VSOutput v [[stage_in]], RasterColor pixel,
                                        device const Material *materials [[buffer(1)]],
                                        device const uchar *ram [[buffer(2)]]) {
        device const Material &m = materials[v.material];
        device const Style &s = m.s;
        uint z = uint(saturate(v.position.z - float(as_type<int>(s.bias))*(1.f/65535)) * 65535.f + .5f);
        if (s.z && !compare(s.compareZ, z, pixel.value.y)) return pixel;
        if (!all(isfinite(v.t0.xy)) || !all(isfinite(v.t1.xy)) || !all(isfinite(v.t2.xy))) return pixel;
        float4 src;
        if (m.program) {
            device const RS8PSState *ps = reinterpret_cast<device const RS8PSState *>(ram + (m.program-1));
            float4 tc[4] = {v.t0, v.t1, v.t2, v.t3};
            float4 lod = float4(0.f);
            for (uint j = 0; j < 4; ++j) {
                if (!all(abs(tc[j]) <= 0x1p27f)) return pixel;
                if (ps->program.samples & (1u << j)) lod[j] = vsLod(tc[j].xy, ps->map[j].face[0]);
            }
            src = v.diffuse;
            if (!rs8_ps_pixel(ram, ps, tc, lod, &src, v.secondary)) return pixel;
        } else src = vsLayer(v, m, ram);
        return meshFinish(s, pixel, src, v.secondary, v.position.xy, z, v.wide);
    }
    )
