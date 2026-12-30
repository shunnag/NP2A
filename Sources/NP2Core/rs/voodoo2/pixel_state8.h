// CPU / Metal layout for a single ordered draw using a pixel program.
// Extra texture coordinates do not enlarge ordinary RS8Vertex.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "pixel_program8.h"
#include "pixel_program20.h"
typedef struct {
    RS8Image face[6];
    RS8Stage stage;
    float bump[6];
    // Private host layout. The guest descriptor uses full words and is
    // validated before conversion (up to 128 slices, wrap modes 1..5).
    unsigned short depth, address_w;
    unsigned border, sampling;
} RS8PSMap;
typedef struct {
    RS8PSProgram program;
    unsigned cubes, transform[2], model20;
    unsigned texture[2][16];
    RS8PSMap map[RS8_PS14_SAMPLERS];
    // Projection has three bits per stage. The dependent-read mask has
    // one bit per address instruction or fixed stage. Both fit before the constants.
    unsigned projection, legacy_steps;
    RS8Color constants[8];
} RS8PSState;
// Seven and eight fixed stages reuse the wide coordinate and image
// layout with no instructions. The legacy six-stage prefix is unchanged.
enum { RS8_FIXED_WIDE = 3 };
typedef struct {
    RS8PSState base;
    RS8Color constants[RS8_PS20_CONSTANTS];
    RS8PSMap extra[RS8_PS20_SAMPLERS - RS8_PS14_SAMPLERS];
    unsigned texture[2][16], transform[2], helpers, outputs;
    unsigned centroid[2]; // four bits per input in the fixed prefix
    RS8PSInstruction inst[RS8_PS2X_SLOTS];
    RS8Color high[RS8_PS30_EXTRA];
    // Draw-time linkage ends before submission to Metal.
    RS8PS30Signature input;
    RS8PS30Post post;
} RS8PS20State;
typedef struct { RS8Color t[RS8_PS30_INPUTS]; } RS8PSUV;
typedef struct { RS8PSUV v[3]; RS8Color lod; } RS8PSFace;
_Static_assert(sizeof(RS8PSMap) == 612 && sizeof(RS8PSState) == 4864 &&
               __builtin_offsetof(RS8PS20State, inst) == 11648 && __builtin_offsetof(RS8PS20State, input) == 24960 &&
               sizeof(RS8PSFace) == 496,
               "RS3D programmed fragment layout");
static inline unsigned rs8_ps_bytes(const RS8PSState *s)
{
    if (!s->model20) return sizeof(*s);
    if (s->model20 == 2) return __builtin_offsetof(RS8PS20State, input);
    // Only copy the occupied slots. The following per-face data is
    // aligned for float4 reads on both CPU and Metal.
    unsigned count = (s->program.count + 3u) & ~3u;
    return __builtin_offsetof(RS8PS20State, inst) + count * sizeof(RS8PSInstruction);
}

static inline const RS8PSMap *rs8_ps_map(const RS8PSState *s, unsigned i)
{
    return i < RS8_PS14_SAMPLERS ? s->map + i :
        ((const RS8PS20State *)s)->extra + (i - RS8_PS14_SAMPLERS);
}

static inline RS8PSMap *rs8_ps_mutable(RS8PSState *s, unsigned i)
{
    return i < RS8_PS14_SAMPLERS ? s->map + i :
        ((RS8PS20State *)s)->extra + (i - RS8_PS14_SAMPLERS);
}
#include "gradient8.h"
#include "aniso8.h"

static inline RS8Color rs8_filter_grad(const uint8_t *ram, const RS8Image *im, const RS8Stage *s,
                                       RS8UV uv, float lod, RS8Color gradient, float bias)
{
    if (s->min > 3 && im->levels) {
        RS8AnisoSpan span = rs8_aniso_span(gradient, im->width, im->height, s->min - 2);
        if (span.taps > 1) {
            RS8Mip p = rs8_choose_mip(s->u, s->v, s->mip, 2, 2, im->levels - 1, span.lod + bias);
            return rs8_complete_sample(im->format, rs8_average_span(ram, im, s, uv, span, p));
        }
    }
    return rs8_filter(ram, im, s, uv, lod + bias);
}

#include "pixel_math8.h"

// Bits name address instructions, not texture units. A tex instruction
// and a later dependent read may write the same register. Only schedule
// neighbours for reads whose mip level or min/mag choice can vary.
static inline unsigned rs8_legacy_steps(const RS8PSState *ps)
{
    if (ps->model20 && ps->model20 != RS8_FIXED_WIDE) return 0;
    unsigned mask = 0;
    if (!ps->program.count) {
        // Cascades have no program. Mark each bump source that can
        // change the LOD or min/mag filter of the following sampler.
        for (unsigned j = 0; j + 1 < ps->program.addressing; ++j)
            if (rs8_bump(rs8_ps_map(ps, j)->stage.color) && rs8_ps14_vary(rs8_ps_map(ps, j+1)))
                mask |= 1u << j;
        return mask;
    }
    if (ps->program.phase14) return 0;
    for (unsigned k = 0; k < ps->program.addressing; ++k) {
        const RS8PSInstruction *i = ps->program.inst + k;
        unsigned j = (i->dst & 255) - 2;
        if (i->op > 66 && i->op < 84 && i->op != 71 && i->op != 73 &&
            j < 4 && rs8_ps14_vary(ps->map + j)) mask |= 1u << k;
    }
    return mask;
}
