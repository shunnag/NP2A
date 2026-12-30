// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Direct3D WRAPn chooses the path between coordinates. Do this per
// primitive, on a copy of the transformed attributes, before clipping.
// Addressing and filtering still operate on the interpolated result.
#pragma once

_Static_assert(RS8_PS20_SAMPLERS == 16 && RS8_PS30_INPUTS <= 16,
               "One wrap bit per semantic or input lane");

static inline unsigned rs8_wrap_layers(const RS8Packet *q, const RS8Layer *second, const RS8Layer *third)
{
    // Only U and V reach the fixed 2D interpolator. In particular, an
    // old runtime may clear these bits while leaving Z and W set. Let
    // those draws keep their indexed mesh path.
    unsigned flags = rs8_wrap_flags(&q->style.stage) | (second ? rs8_wrap_flags(&second->stage) << 4 : 0) |
                     (third ? rs8_wrap_flags(&third->stage) << 8 : 0);
    return flags & 0x333u;
}

static inline uint64_t rs8_wrap_inputs(const RS8PSState *ps)
{
    // A shader model 3 signature can reference TEXCOORD0..15, in any
    // of the ten input registers, even with no bound texture sampler.
    uint64_t mask = 0;
    unsigned count = ps->model20 == 2 ? RS8_PS20_SAMPLERS : ps->model20 ? RS8_PS20_COORDS :
                     ps->program.phase14 ? RS8_PS14_SAMPLERS : RS8_PS_SAMPLERS;
    for (unsigned i = 0; i < count; ++i)
        mask |= (uint64_t)rs8_wrap_flags(&rs8_ps_map(ps, i)->stage) << (4*i);
    if (!mask || ps->model20 != 2) return mask;
    // SM3 packs different semantics into individual input lanes.
    const RS8PS30Signature *s = &((const RS8PS20State *)ps)->input;
    uint64_t lanes = 0;
    for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i)
        for (unsigned j = 0; j < 4; ++j) {
            unsigned id = s->semantic[i][j], set = id >> 4;
            if ((id & 15) == RS8_SEM_TEX && (mask & (UINT64_C(1) << (4*set+j))))
                lanes |= UINT64_C(1) << (4*i+j);
        }
    return lanes;
}

// Cut the unit circle in the largest empty interval. Prefer the original
// interval on ties and leave out-of-domain input alone. No dependence on
// vertex order, including for a line represented by a repeated endpoint.
static RS8Color rs8_unwrap(float x, float y, float z)
{
    RS8Color p = {x,y,z,0};
    if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1 && z >= 0 && z <= 1)) return p;
    float lo = fminf(x,y), hi = fmaxf(x,y), mid = fminf(hi, fmaxf(lo,z));
    lo = fminf(lo,z);
    hi = fmaxf(hi,z);
    float gap = 1.f - (hi-lo);
    if (hi-lo <= .5f || fmaxf(mid-lo,hi-mid) <= gap) return p;
    float cut = mid-lo >= hi-mid ? lo : mid;
    return p + (RS8Color){x <= cut, y <= cut, z <= cut, 0};
}

static inline void rs8_wrap_axis(float *x, float *y, float *z)
{
    RS8Color p = rs8_unwrap(*x, *y, *z);
    *x = p.x;
    *y = p.y;
    *z = p.z;
}

static void rs8_wrap_screen(unsigned mask, RS8Vertex *v)
{
    if (mask & 0x001) rs8_wrap_axis(&v[0].u,  &v[1].u,  &v[2].u);
    if (mask & 0x002) rs8_wrap_axis(&v[0].v,  &v[1].v,  &v[2].v);
    if (mask & 0x010) rs8_wrap_axis(&v[0].u1, &v[1].u1, &v[2].u1);
    if (mask & 0x020) rs8_wrap_axis(&v[0].v1, &v[1].v1, &v[2].v1);
    if (mask & 0x100) rs8_wrap_axis(&v[0].u2, &v[1].u2, &v[2].u2);
    if (mask & 0x200) rs8_wrap_axis(&v[0].v2, &v[1].v2, &v[2].v2);
}

static void rs8_wrap_attributes(uint64_t mask, RS8PSUV *v, unsigned count)
{
    while (mask) {
        unsigned bit = __builtin_ctzll(mask), i = bit / 4, j = bit % 4;
        RS8Color p = rs8_unwrap(v[0].t[i][j], v[1].t[i][j], v[count-1].t[i][j]);
        for (unsigned k = 0; k < count; ++k) v[k].t[i][j] = p[k];
        mask &= mask - 1;
    }
}
