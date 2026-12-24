// Shader Model 1.1. Read a bounded instruction stream once per draw;
// worker threads execute only decoded instructions and immutable constants.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <float.h>
#include "program8.h"

_Static_assert(RS8_MAX_STRIDE <= 256, "vertex input byte offsets");
struct RS8VS {
    RS8Vec c[RS8_VS_CONSTANTS];
    RS8VSInstruction instruction[RS8_VS_SLOTS];
    struct { uint8_t offset, type, target; } input[RS8_VS_INPUTS];
    unsigned count, inputs;
};

#ifdef RS8_METAL
// Keep the validated CPU decoder and Metal input layout in lockstep.
_Static_assert(sizeof(RS8VSInstruction) == 16 && sizeof(RS8VS) == 3648 &&
               __builtin_offsetof(RS8VS, input) == 3584 &&
               __builtin_offsetof(RS8VS, count) == 3632 && RS8_VS_V == 12 &&
               RS8_VS_POS == 28 && RS8_VS_FOG == 29 && RS8_VS_COLOR == 31 &&
               RS8_VS_UV == 33 && RS8_VS_ADDR == 41 && RS8_VS_C == 128,
               "Metal vertex program layout");
#endif

static bool rs8_vs_compile(RS8VS *vs, const RS8VSCode *code, unsigned stride)
{
    if (!stride || stride > RS8_MAX_STRIDE || code->size > RS8_VS_WORDS) return false;
    vs->inputs = vs->count = 0;
    for (unsigned i = 0; i < RS8_VS_INPUTS; ++i) {
        unsigned field = code->input[i];
        if (!field) continue;
        unsigned offset = field >> 8, type = (field & 255) - 1;
        unsigned bytes = rs8_vs_width(type);
        if (!bytes || offset + bytes > stride) return false;
        unsigned k = vs->inputs++;
        vs->input[k].offset = (uint8_t)offset;
        vs->input[k].type = (uint8_t)type;
        vs->input[k].target = RS8_VS_V + i;
    }
    unsigned position = 0;
    for (unsigned pc = 0; pc < code->size;) {
        if (vs->count == RS8_VS_SLOTS) return false;
        RS8VSInstruction *i = &vs->instruction[vs->count++];
        if (!rs8_vs_decode(i, code->code + pc, code->size - pc)) return false;
        if (i->result == RS8_VS_POS) position |= i->mask;
        pc += 2 + rs8_vs_sources(i->op);
    }
    return vs->inputs && position == 15;
}

// Program and constant pages belong to the display driver. The only
// supported operation on them is a fixed-size read through ND2. They are
// not execute buffers, cannot supply host pointers and never enter a cache.
static bool rs8_vs_open(ND2 *d, const RS8VSBinding *b, unsigned stride, RS8VS *vs)
{
    ND2 cmd = *d;
    RS8VSCode code;
    cmd.state.address = b->program;
    if (!nd2_request(&cmd, &code, sizeof code) || !rs8_vs_compile(vs, &code, stride)) return false;
    cmd.state.address = b->constants;
    _Static_assert(sizeof(vs->c) == sizeof(RS8VSConstants), "vertex constants");
    return nd2_request(&cmd, vs->c, sizeof vs->c);
}

static inline RS8Vec rs8_vs_element(const uint8_t *p, unsigned type)
{
    if (type <= 3) return rs8_vector(p, (type + 1) * 4, 1);
    if (type == 4) {
        uint32_t color;
        memcpy(&color, p, sizeof color);
        return rs8_rgba(color);
    }
    if (type == 5) return (RS8Vec){p[0], p[1], p[2], p[3]};
    int16_t s[4] = {0, 0, 0, 1};
    memcpy(s, p, type == 6 ? 4 : 8);
    return (RS8Vec){s[0], s[1], s[2], s[3]};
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

static bool rs8_vs_evaluate(const RS8VS *vs, const uint8_t *src, RS8Clip *out, bool fog,
                            RS8PSUV *uv, float *size)
{
    RS8Vec r[RS8_VS_ADDR] = {0};
    int address = 0;
    if (size) r[RS8_VS_SIZE].x = *size;
    r[RS8_VS_COLOR] = r[RS8_VS_FOG] = (RS8Vec)1.f;
    for (unsigned j = 0; j < vs->inputs; ++j)
        r[vs->input[j].target] = rs8_vs_element(src + vs->input[j].offset, vs->input[j].type);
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
    if (fog) out->secondary.w = fminf(1, fmaxf(0, r[RS8_VS_FOG].x));
    out->uv = (RS8Vec){r[RS8_VS_UV].x, r[RS8_VS_UV].y, r[RS8_VS_UV + 1].x, r[RS8_VS_UV + 1].y};
    out->uv2 = r[RS8_VS_UV + 2].xy;
    if (uv) for (unsigned i = 0; i < 4; ++i) uv->t[i] = r[RS8_VS_UV + i];
    return rs8_finite(out->uv) && isfinite(out->uv2.x) && isfinite(out->uv2.y);
}

static bool rs8_vs_attributes(const RS8VS *vs, const uint8_t *src, RS8Clip *out, bool fog,
                              RS8PSUV *uv)
{
    return rs8_vs_evaluate(vs, src, out, fog, uv, NULL);
}

static bool rs8_vs_run(const RS8VS *vs, const uint8_t *src, RS8Clip *out, bool fog)
{
    return rs8_vs_attributes(vs, src, out, fog, NULL);
}
