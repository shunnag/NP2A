// Shader Model 1.1. Read a bounded instruction stream once per draw;
// worker threads execute only decoded instructions and immutable constants.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <float.h>
#include "vertex_layout8.h"

_Static_assert(RS8_MAX_STRIDE <= 256, "vertex input byte offsets");
static bool rs8_vs_inputs(RS8VS *vs, const RS8VSCode *code, unsigned stride)
{
    if (!stride || stride > RS8_MAX_STRIDE) return false;
    vs->extended = NULL;
    vs->inputs = vs->count = 0;
    for (unsigned i = 0; i < RS8_VS_INPUTS; ++i) {
        unsigned field = code->input[i];
        if (!field) continue;
        unsigned offset = field >> 8, type = (field & 255) - 1;
        unsigned bytes = rs8_vs_width9(type);
        if (!bytes || offset + bytes > stride) return false;
        unsigned k = vs->inputs++;
        vs->input[k].offset = (uint8_t)offset;
        vs->input[k].type = (uint8_t)type;
        vs->input[k].target = RS8_VS_V + i;
    }
    return vs->inputs != 0;
}

static bool rs8_vs_compile(RS8VS *vs, const RS8VSCode *code, unsigned stride)
{
    if (code->size > RS8_VS_WORDS || !rs8_vs_inputs(vs, code, stride)) return false;
    unsigned position = 0;
    for (unsigned pc = 0; pc < code->size;) {
        if (vs->count == RS8_VS_SLOTS) return false;
        RS8VSInstruction *i = &vs->instruction[vs->count++];
        if (!rs8_vs_decode(i, code->code + pc, code->size - pc)) return false;
        if (i->result == RS8_VS_POS) position |= i->mask;
        pc += 2 + rs8_vs_sources(i->op);
    }
    return position == 15;
}

// Expand binary16 directly, including signed zero and subnormals. A
// declaration may be unaligned and must not require a native half type.
static inline float rs8_half(uint16_t h)
{
    unsigned sign = (h & 0x8000u) << 16, exponent = h >> 10 & 31;
    unsigned fraction = h & 1023;
    if (!exponent) return (float)fraction * (sign ? -0x1p-24f : 0x1p-24f);
    unsigned e = exponent == 31 ? 255 : exponent + 112;
    return rs8_float(sign | (e << 23) | (fraction << 13));
}

static inline RS8Vec rs8_vs_element(const uint8_t *p, unsigned type)
{
    if (type <= 3) return rs8_vector(p, (type + 1) * 4, 1);
    if (type == 4) {
        uint32_t color;
        memcpy(&color, p, sizeof color);
        return rs8_rgba(color);
    }
    if (type == 5 || type == RS8_UBYTE4N) {
        RS8Vec v = {p[0], p[1], p[2], p[3]};
        return type == 5 ? v : v / 255.f;
    }
    RS8Vec v = {0, 0, 0, 1};
    if (type == RS8_UDEC3 || type == RS8_DEC3N) {
        uint32_t packed;
        memcpy(&packed, p, sizeof packed);
        for (unsigned i = 0; i < 3; ++i) {
            int n = (packed >> (10 * i)) & 1023;
            v[i] = type == RS8_UDEC3 ? n : fmaxf(-1.f, ((n ^ 512) - 512) / 511.f);
        }
        return v;
    }
    unsigned bytes = rs8_vs_width9(type);
    uint16_t words[4];
    memcpy(words, p, bytes);
    for (unsigned i = 0; i < bytes / 2; ++i) {
        if (type >= RS8_FLOAT16_2) v[i] = rs8_half(words[i]);
        else if (type >= RS8_USHORT2N) v[i] = words[i] / 65535.f;
        else if (type >= RS8_SHORT2N) v[i] = fmaxf(-1.f, (int16_t)words[i] / 32767.f);
        else v[i] = (int16_t)words[i];
    }
    return v;
}

static inline RS8Vec rs8_swizzle(RS8Vec v, unsigned sw)
{
    if (sw == 0xe4) return v;
    if (!(sw % 85)) return (RS8Vec)v[sw & 3];
    return (RS8Vec){v[sw & 3], v[(sw >> 2) & 3], v[(sw >> 4) & 3], v[(sw >> 6) & 3]};
}

static inline RS8Vec rs8_vs_arg(const RS8VS *vs, const RS8Vec *r, int address, unsigned src)
{
    unsigned reg = src & 255;
    RS8Vec v;
    if (reg < RS8_VS_C) v = r[reg];
    else {
        int index = (int)(reg - RS8_VS_C) + ((src & 0x2000) ? address : 0);
        v = (unsigned)index < RS8_VS_CONSTANTS ? vs->c[index] : (RS8Vec)0;
    }
    v = rs8_swizzle(v, (src >> 16) & 255);
    return (src >> 24) ? -v : v;
}

static inline void rs8_write_mask(RS8Vec *reg, RS8Vec v, unsigned mask)
{
    if (mask == 15) *reg = v;
    else {
        if (mask & 1) reg->x = v.x;
        if (mask & 2) reg->y = v.y;
        if (mask & 4) reg->z = v.z;
        if (mask & 8) reg->w = v.w;
    }
}

static inline RS8Vec rs8_vs_scalar(unsigned op, float x)
{
    float a = fabsf(x);
    switch (op) {
    case 6: return (RS8Vec)(x ? 1.f / x : copysignf(FLT_MAX, x));
    case 7: return (RS8Vec)(a ? 1.f / sqrtf(a) : FLT_MAX);
    case 14: return (RS8Vec)exp2f(x);
    case 15: return (RS8Vec)(a ? log2f(a) : -FLT_MAX);
    case 78: return (RS8Vec){exp2f(floorf(x)), x - floorf(x), exp2f(x), 1};
    default: {
        // DX8 LOGP exposes exponent and significand in x and y.
        if (!a) return (RS8Vec){-FLT_MAX, 1, -FLT_MAX, 1};
        int e = 0;
        float m = frexpf(a, &e);
        return (RS8Vec){(float)(e - 1), 2.f * m, log2f(a), 1};
    }
    }
}

#include "vertex_program20.h"

// The guest pages supply bounded synchronous reads through ND2. Indexed
// Metal submissions support only vs_1_1 and pass no extended storage.
static bool rs8_vs_open(ND2 *d, const RS8VSBinding *b, unsigned stride, RS8VS *vs, RS8VS20 *extra)
{
    ND2 cmd = *d;
    RS8VSCode code;
    cmd.state.address = b->program;
    if (!nd2_request(&cmd, &code, sizeof code)) return false;
    if (code.size == RS8_VS20 || code.size == RS8_VS2X || code.size == RS8_VS30)
        return rs8_vs_inputs(vs, &code, stride) && rs8_vs20_read(&cmd, b, &code, vs, extra);
    if (!rs8_vs_compile(vs, &code, stride)) return false;
    cmd.state.address = b->constants;
    _Static_assert(sizeof(vs->c) == sizeof(RS8VSConstants), "vertex constants");
    return nd2_request(&cmd, vs->c, sizeof vs->c);
}

static bool rs8_vs_evaluate(const RS8VS *vs, const uint8_t *src, RS8Clip *out, unsigned fog,
                            RS8PSUV *uv, float *size)
{
    // Match vsStep for mad and the last component of dp4 and matrices.
#pragma clang fp contract(off)
    RS8Vec r[RS8_VS30_END];
    memset(r, 0, sizeof(*r) * RS8_VS_ADDR);
    if (vs->extended && vs->extended->program.extended)
        memset(r + RS8_VS2X_R, 0, sizeof(*r) * (RS8_VS30_END - RS8_VS2X_R));
    int address = 0;
    if (size) r[RS8_VS_SIZE].x = *size;
    r[RS8_VS_COLOR] = r[RS8_VS_FOG] = (RS8Vec)1.f;
    for (unsigned j = 0; j < vs->inputs; ++j)
        r[vs->input[j].target] = rs8_vs_element(src + vs->input[j].offset, vs->input[j].type);
    if (vs->extended) {
        if (!rs8_vs20_run(vs->extended, r)) return false;
        if (vs->extended->program.extended == RS8_VS30_MODE)
            rs8_vs30_outputs(&vs->extended->program.output, r);
    }
    for (unsigned pc = 0; pc < vs->count; ++pc) {
        const RS8VSInstruction *i = &vs->instruction[pc];
        RS8Vec a = rs8_vs_arg(vs, r, address, i->arg[0]), b = (RS8Vec)0, v;
        if (rs8_vs_sources(i->op) >= 2) b = rs8_vs_arg(vs, r, address, i->arg[1]);
        switch (i->op) {
        case 1: v = a; break;
        case 2: v = a + b; break;
        case 3: v = a - b; break;
        case 4: v = a * b + rs8_vs_arg(vs, r, address, i->arg[2]); break;
        case 5: v = a * b; break;
        case 6: case 7: case 14: case 15: case 78: case 79:
            v = rs8_vs_scalar(i->op, a.w); break;
        case 8: v = (RS8Vec)rs8_dot(a, b); break;
        case 9: v = (RS8Vec)(rs8_dot(a, b) + a.w * b.w); break;
        case 10: v = __builtin_elementwise_min(a, b); break;
        case 11: v = __builtin_elementwise_max(a, b); break;
        case 12: v = __builtin_convertvector(-(a < b), RS8Vec); break;
        case 13: v = __builtin_convertvector(-(a >= b), RS8Vec); break;
        case 16: {
            float exponent = fminf(127.99609375f, fmaxf(-127.99609375f, a.w));
            float spec = a.x > 0 && a.y > 0 ? powf(a.y, exponent) : 0;
            v = (RS8Vec){1, fmaxf(0, a.x), spec, 1};
            break;
        }
        case 17: v = (RS8Vec){1, a.y * b.y, a.z, b.w}; break;
        case 19: v = a - __builtin_elementwise_floor(a); break;
        default:
            v = (RS8Vec)0;
            for (unsigned row = 0; row < i->rows; ++row) {
                if (row) b = rs8_vs_arg(vs, r, address, i->arg[1] + row);
                v[row] = rs8_dot(a, b) + (i->op < 22 ? a.w * b.w : 0.f);
            }
        }
        if (i->result == RS8_VS_ADDR) {
            // No legal relative operand can bring a larger displacement
            // into range. Avoid converting infinity or NaN to an integer.
            address = fabsf(v.x) <= 256 ? (int)__builtin_roundevenf(v.x) : 257;
        } else rs8_write_mask(r + i->result, v, i->mask);
    }
    if (size) *size = r[RS8_VS_SIZE].x;
    out->p = r[RS8_VS_POS];
    if (!rs8_finite(out->p)) {
        // A bad oPos is a clipping result, not a failed DP2 buffer.
        // Keep checked fetch, index and program errors separate.
        *out = (RS8Clip){.outside=RS8_CLIP_NONFINITE};
        return true;
    }
    out->outside = rs8_outside(out->p);
    out->diffuse = rs8_normalize(r[RS8_VS_COLOR]);
    out->secondary = rs8_normalize(r[RS8_VS_COLOR + 1]);
    out->fog = fog == RS8_FOG_FACTOR ? r[RS8_VS_FOG].x : 0.f;
    if (!isfinite(out->fog)) return false;
    if (fog == 1) out->secondary.w = fminf(1, fmaxf(0, r[RS8_VS_FOG].x));
    out->uv = (RS8Vec){r[RS8_VS_UV].x, r[RS8_VS_UV].y, r[RS8_VS_UV + 1].x, r[RS8_VS_UV + 1].y};
    out->uv2 = r[RS8_VS_UV + 2].xy;
    if (uv && vs->extended && vs->extended->link.active) {
        // Interpolate signed float outputs, including COLOR, before
        // clamping. Packed D3DCOLOR is only for the fixed-function path.
        const RS8VS30Link *link = &vs->extended->link;
        for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i) {
            RS8Vec value = {0,0,0,1};
            for (unsigned j = 0; j < 4; ++j)
                if (link->mask[i] & (1u << j)) value[j] = r[RS8_VS30_O + link->source[i]][j];
            uv->t[i] = value;
        }
    } else if (uv) for (unsigned i = 0; i < RS8_PS20_COORDS; ++i) uv->t[i] = r[RS8_VS_UV + i];
    return rs8_finite(out->uv) && isfinite(out->uv2.x) && isfinite(out->uv2.y);
}

static bool rs8_vs_attributes(const RS8VS *vs, const uint8_t *src, RS8Clip *out, unsigned fog,
                              RS8PSUV *uv)
{
    return rs8_vs_evaluate(vs, src, out, fog, uv, NULL);
}

static bool rs8_vs_run(const RS8VS *vs, const uint8_t *src, RS8Clip *out, unsigned fog)
{
    return rs8_vs_attributes(vs, src, out, fog, NULL);
}
