// Shader Model 2 and 3 vertex processing. Integer and Boolean registers
// are uniform for the entire draw, including every branch and loop.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "program20.h"

typedef struct {
    unsigned char source[RS8_PS30_INPUTS], mask[RS8_PS30_INPUTS];
    bool active;
} RS8VS30Link;

typedef struct RS8VS20 {
    RS8VS20Program program;
    RS8VS20Header control;
    RS8Vec c[RS8_VS20_CONSTANTS];
    RS8PSMap map[RS8_VS30_SAMPLERS];
    const uint8_t *ram;
    RS8VS30Link link;
} RS8VS20;

// One PS input can have multiple semantics, but all declared components
// must come from one VS output. Conversely a VS output cannot be split.
static bool rs8_vs30_link(RS8VS20 *vs, const RS8PS30Signature *input)
{
    if (vs->program.extended != RS8_VS30_MODE) return false;
    const RS8VS30Signature *out = &vs->program.output;
    RS8VS30Link link = {.active = true};
    unsigned used = 0;
    for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i) {
        for (unsigned j = 0; j < 4; ++j) {
            unsigned id = input->semantic[i][j];
            if (!id) continue;
            unsigned k = 0;
            while (k < RS8_VS30_OUTPUTS && out->semantic[k][j] != id) ++k;
            if (k == RS8_VS30_OUTPUTS || k == out->position || k == out->size ||
                (used & (1u << k)) || (link.mask[i] && link.source[i] != k)) return false;
            link.source[i] = (unsigned char)k;
            link.mask[i] |= 1u << j;
        }
        if (link.mask[i]) used |= 1u << link.source[i];
    }
    vs->link = link;
    return true;
}

static inline RS8Vec rs8_vs20_arg(const RS8VS20 *vs, const RS8Vec *r, const int address[5], unsigned arg)
{
    unsigned reg = arg & 511, relative = (arg >> 10) & 7, mod = arg >> 24;
    RS8Vec v;
    if (reg < RS8_VS_C) {
        if (!relative) v = r[reg];
        else {
            int index = (int)reg - RS8_VS_V + address[relative-1];
            v = (unsigned)index < RS8_VS_INPUTS ? r[RS8_VS_V + index] : (RS8Vec)0;
        }
    } else {
        int index = (int)reg - RS8_VS_C;
        if (relative) index += address[relative-1];
        v = (unsigned)index < RS8_VS20_CONSTANTS ? vs->c[index] : (RS8Vec)0;
    }
    v = rs8_swizzle(v, (arg >> 16) & 255);
    if (mod >= 11) v = __builtin_elementwise_abs(v);
    return mod == 1 || mod == 12 ? -v : v;
}

static inline bool rs8_vs20_cond(const RS8VS20 *vs, unsigned selector)
{
    return ((vs->control.booleans >> (selector & 15)) & 1) != (selector >> 4);
}

// Windows D3D9 software VP rounds the biased TEXLDL level before point
// selection or blending. MIN versus MAG uses that signed level before
// MAXMIPLEVEL. Only positive levels below the chain length need rounding.
static inline RS8Mip rs8_vs_mip(const RS8Stage *s, unsigned levels, float lod)
{
    lod = rs8_biased_lod(s->u, s->mip, lod);
    if (lod > 0.f && lod < (float)levels) lod = rs8_five_bit_position(lod);
    unsigned filter = lod > 0.f ? s->min : s->mag;
    return rs8_select_mip(s->u, s->v, s->mip, filter, filter, levels - 1, lod);
}

// Use five-bit spatial weights independently of the pixel raster profile.
// Decode CxV8U8 per texel so opposite horizontal normals still give zero Z.
static inline RS8Color rs8_vs_filter(const uint8_t *ram, const RS8PSMap *m, unsigned type,
                                      unsigned face, RS8UV uv, float z, float lod)
{
    const RS8Image *im = &m->face[face];
    if (!im->levels) return (RS8Color)0;
    const RS8Stage *s = &m->stage;
    RS8Mip p = rs8_vs_mip(s, im->levels, lod);
    RS8TapMode mode = type == 3 ? RS8_TAP_VERTEX_CUBE : RS8_TAP_VERTEX;
    return m->depth ? rs8_volume_mip(ram, m, uv, z, p, 1)
                    : rs8_filter_levels(ram, im, s, uv, p, mode);
}

static inline RS8Vec rs8_vs20_math(const RS8VS20 *vs, const RS8VSInstruction *i,
                                   const RS8Vec *r, const int address[5])
{
    // Preserve the same rounding across shader models for shared ops.
#pragma clang fp contract(off)
    unsigned n = rs8_vs_sources_mode(i->op, vs->program.extended);
    RS8Vec a = rs8_vs20_arg(vs, r, address, i->arg[0]);
    if (i->op == 95) {
        unsigned reg = i->arg[1], unit = reg & 3;
        const RS8PSMap *m = vs->map + unit;
        unsigned type = vs->program.output.sampler[unit];
        if (type == 2) a.z = 0.f; // 2D TEXLDL uses XY and the level in W.
        if (!rs8_finite(a)) return (RS8Vec)0;
        RS8UV uv = a.xy;
        unsigned face = type == 3 ? rs8_ps_cube(a, &uv) : 0;
        RS8Color texel = rs8_vs_filter(vs->ram, m, type, face, uv, a.z, a.w);
        return rs8_swizzle(texel, reg >> 16);
    }
    RS8Vec b = n >= 2 ? rs8_vs20_arg(vs, r, address, i->arg[1]) : (RS8Vec)0;
    switch (i->op) {
    case 1: case 46: return a;
    case 2: return a + b;
    case 3: return a - b;
    case 4: return a * b + rs8_vs20_arg(vs, r, address, i->arg[2]);
    case 5: return a * b;
    case 6: case 7: case 14: case 15: return rs8_vs_scalar(i->op, a.x);
    case 8: return (RS8Vec)rs8_dot(a, b);
    case 9: return (RS8Vec)(rs8_dot(a, b) + a.w * b.w);
    case 10: return __builtin_elementwise_min(a, b);
    case 11: return __builtin_elementwise_max(a, b);
    case 12: return __builtin_convertvector(-(a < b), RS8Vec);
    case 13: return __builtin_convertvector(-(a >= b), RS8Vec);
    case 16: {
        float exponent = fminf(127.99609375f, fmaxf(-127.99609375f, a.w));
        float spec = a.x > 0 && a.y > 0 ? powf(a.y, exponent) : 0;
        return (RS8Vec){1, fmaxf(0, a.x), spec, 1};
    }
    case 17: return (RS8Vec){1, a.y * b.y, a.z, b.w};
    case 18: return a * b + (1.f - a) * rs8_vs20_arg(vs, r, address, i->arg[2]);
    case 19: return a - __builtin_elementwise_floor(a);
    case 32: return (RS8Vec)powf(fabsf(a.x), b.x);
    case 33: return (RS8Vec){a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x, 0};
    case 34: return __builtin_convertvector((a < 0.f) - (a > 0.f), RS8Vec);
    case 35: return __builtin_elementwise_abs(a);
    case 36: {
        float length = rs8_dot(a, a);
        return a * (length ? 1.f / sqrtf(length) : FLT_MAX);
    }
    case 37: return (RS8Vec){cosf(a.x), sinf(a.x), 0, 0};
    // Unlike vs_1_1 these return a single replicated result.
    case 78: case 79: return rs8_vs_scalar(i->op - 64, a.x);
    default: { // m4x4, m4x3, m3x4, m3x3, m3x2
        RS8Vec v = (RS8Vec)0;
        for (unsigned row = 0; row < i->rows; ++row) {
            if (row) b = rs8_vs20_arg(vs, r, address, i->arg[1] + row);
            v[row] = rs8_dot(a, b) + (i->op < 22 ? a.w * b.w : 0.f);
        }
        return v;
    }
    }
}

static inline unsigned rs8_vs2x_mask(unsigned pred, unsigned p0)
{
    unsigned sw = pred & 7;
    if (!sw) return 15;
    if (pred & 8) p0 ^= 15;
    return sw == 5 ? p0 : (p0 >> (sw-1) & 1) * 15;
}

static inline unsigned rs8_vs2x_compare(const RS8VS20 *vs, const RS8VSInstruction *i,
                                       const RS8Vec *r, const int address[5])
{
    RS8Vec a = rs8_vs20_arg(vs, r, address, i->arg[0]);
    RS8Vec b = rs8_vs20_arg(vs, r, address, i->arg[1]);
    unsigned bits = 0;
    for (unsigned k = 0; k < 4; ++k) {
        bool pass;
        switch (i->result) {
        case 1: pass = a[k] > b[k]; break;
        case 2: pass = a[k] == b[k]; break;
        case 3: pass = a[k] >= b[k]; break;
        case 4: pass = a[k] < b[k]; break;
        case 5: pass = a[k] != b[k]; break;
        default: pass = a[k] <= b[k]; break;
        }
        bits |= (unsigned)pass << k;
    }
    return bits;
}

// For vs_2_0 a dry run (r == NULL) can check the entire uniform path.
// With vs_2_x the path and predicate are local to each vertex. Keep
// execution limits active even when a branch or a call is taken late.
static bool rs8_vs20_run(const RS8VS20 *vs, RS8Vec *r)
{
    typedef struct { int saved, step; unsigned left, end; } Loop;
    Loop loops[RS8_VS20_DEPTH];
    unsigned back[RS8_VS20_DEPTH], depth = 0, calls = 0, budget = RS8_VS20_EXEC, p0 = 0;
    int address[5] = {0};
    const RS8VS20Program *p = &vs->program;
    if (p->extended && !r) return false;
    for (unsigned pc = 0; pc < p->count;) {
        unsigned pred = p->predicate[pc];
        const RS8VSInstruction *i = &p->instruction[pc++];
        unsigned cost = i->op == 95 ? i->arg[2] + !!pred :
                        rs8_vs20_cost(i->op) + (pred && rs8_vs20_sources(i->op));
        if (budget < cost) return false;
        budget -= cost;
        switch (i->op) {
        case 0: case 43: break;
        case 25: case 26:
            if (i->op == 26 && !(pred ? rs8_vs2x_mask(pred, p0) : rs8_vs20_cond(vs, i->arg[1]))) break;
            if (calls == RS8_VS20_DEPTH) return false;
            back[calls++] = pc;
            pc = i->arg[0];
            break;
        case 28:
            if (!calls) return !depth;
            pc = back[--calls];
            break;
        case 27: case 38: {
            const unsigned *v = vs->control.integers[i->arg[0]];
            if (!v[0]) { pc = i->arg[1]; break; }
            if (v[0] > 255 || depth == RS8_VS20_DEPTH) return false;
            Loop *loop = &loops[depth++];
            *loop = (Loop){address[4], 0, v[0], i->arg[1]};
            if (i->op == 27) {
                if (v[1] > 255 || v[2] + 128u > 255) return false;
                address[4] = (int)v[1];
                loop->step = (int32_t)v[2];
            }
            break;
        }
        case 29: case 39:
            if (!depth) return false;
            if (--loops[depth-1].left) {
                address[4] += loops[depth-1].step;
                pc = i->arg[0];
            } else address[4] = loops[--depth].saved;
            break;
        case 40:
            if (!(pred ? rs8_vs2x_mask(pred, p0) : rs8_vs20_cond(vs, i->arg[0]))) pc = i->arg[2];
            break;
        case 41:
            if (!(rs8_vs2x_compare(vs, i, r, address) & 1)) pc = i->arg[2];
            break;
        case 42: pc = i->arg[2]; break;
        case 44: case 45: case 96:
            if (i->op == 45 && !(rs8_vs2x_compare(vs, i, r, address) & 1)) break;
            if (i->op == 96 && !rs8_vs2x_mask(pred, p0)) break;
            if (!depth) return false;
            pc = loops[--depth].end;
            address[4] = loops[depth].saved;
            break;
        case 94: {
            unsigned value = rs8_vs2x_compare(vs, i, r, address);
            p0 = (p0 & ~i->mask) | (value & i->mask);
            break;
        }
        default:
            if (r) {
                unsigned mask = i->mask & rs8_vs2x_mask(pred, p0);
                if (!mask) break;
                RS8Vec v = rs8_vs20_math(vs, i, r, address);
                unsigned dst = i->result;
                if (i->mask & RS8_VS30_INDEX) {
                    unsigned k = dst - RS8_VS30_O + (unsigned)address[4];
                    if (!rs8_vs30_indexable(&p->output, k) || (mask & ~p->output.mask[k])) return false;
                    dst = RS8_VS30_O + k;
                }
                if (i->mask & RS8_VS30_SAT) v = rs8_normalize(v);
                if (dst != RS8_VS_ADDR) rs8_write_mask(r + dst, v, mask);
                else for (unsigned j = 0; j < 4; ++j) if (mask & (1u << j)) {
                    // No legal base constant can offset a larger index.
                    address[j] = fabsf(v[j]) <= 256.f ? (int)__builtin_roundevenf(v[j]) : 257;
                }
            }
        }
    }
    return !calls && !depth;
}

// Match the pre-SM3 registers used by clipping, point size and the fixed
// pixel pipeline. Do not assume the position is the first declaration.
static inline void rs8_vs30_outputs(const RS8VS30Signature *sig, RS8Vec *r)
{
    for (unsigned i = 0; i < RS8_VS30_OUTPUTS; ++i) {
        if (!sig->mask[i]) continue;
        for (unsigned j = 0; j < 4; ++j) {
            unsigned id = sig->semantic[i][j], reg;
            if (!id) continue;
            unsigned usage = (id - 1) % 16 + 1, index = (id - 1) / 16;
            if (id == RS8_SEM_POSITION) reg = RS8_VS_POS;
            else if (id == RS8_SEM_SIZE) reg = RS8_VS_SIZE;
            else if (id == RS8_SEM_FOG) reg = RS8_VS_FOG;
            else if (usage == RS8_SEM_COLOR && index < 2) reg = RS8_VS_COLOR + index;
            else if (usage == RS8_SEM_TEX && index < 8) reg = RS8_VS_UV + index;
            else continue;
            r[reg][j] = r[RS8_VS30_O + i][j];
        }
    }
}

static bool rs8_vs20_read(ND2 *cmd, const RS8VSBinding *binding, const RS8VSCode *code,
                           RS8VS *vs, RS8VS20 *extended)
{
    if (!cmd->gpu || !extended) return false;
    extended->link.active = false;
    bool sm3 = code->size == RS8_VS30;
    RS8VS30Header full;
    RS8VS20Header *h = &extended->control;
    if (sm3) {
        memcpy(&full, code->code, sizeof full);
        *h = full.base;
    } else memcpy(h, code->code, sizeof *h);
    if (!h->words || h->words > (sm3 ? RS8_VS30_WORDS : RS8_VS20_WORDS) ||
        h->booleans > 65535) return false;
    unsigned words[RS8_VS30_WORDS], used = 0;
    for (unsigned j = 0; j < vs->inputs; ++j) used |= 1u << (vs->input[j].target - RS8_VS_V);
    for (unsigned k = 0; k < h->words; k += RS8_VS20_PAGE) {
        unsigned page = k / RS8_VS20_PAGE;
        cmd->state.address = page < 2 ? h->address[page] : full.more[page-2];
        unsigned n = h->words - k;
        if (n > RS8_VS20_PAGE) n = RS8_VS20_PAGE;
        if (!nd2_request(cmd, words + k, 4*n)) return false;
    }
    int mode = sm3 ? RS8_VS30_MODE : code->size == RS8_VS2X;
    if (!rs8_vs20_decode_mode(&extended->program, words, h->words, used, mode) ||
        (!mode && !rs8_vs20_run(extended, NULL)))
        return false;
    if (sm3) {
        extended->ram = (const uint8_t *)cmd->pixels;
        for (unsigned i = 0; i < RS8_VS30_SAMPLERS; ++i) {
            unsigned type = (extended->program.output.sampled >> (4*i)) & 15;
            if (!type) continue;
            RS8PSMap *m = extended->map + i;
            m->stage = full.stages[i];
            cmd->state.address = full.maps[i];
            if (!extended->ram || m->stage.min > 2 || rs8_tmu_active(m->stage.color) ||
                !rs8_program_map(cmd, m, type == 3 ? 6 : 1, type == 4) ||
                rs8_shadow_format(m->face[0].format)) return false;
        }
    }
    cmd->state.address = binding->constants;
    _Static_assert(sizeof extended->c == sizeof(RS8VS20Constants), "vertex 2.0 constants");
    if (!nd2_request(cmd, extended->c, sizeof extended->c)) return false;
    vs->extended = extended;
    return true;
}
