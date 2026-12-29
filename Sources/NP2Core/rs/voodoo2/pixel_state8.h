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
    unsigned depth, address_w, border;
} RS8PSMap;
typedef struct {
    RS8PSProgram program;
    unsigned cubes, transform[2], model20;
    unsigned texture[2][16];
    RS8PSMap map[RS8_PS14_SAMPLERS];
    // Three bits per stage in the padding before the vector constants.
    unsigned projection;
    RS8Color constants[8];
} RS8PSState;
// Only ps_2_0 and later pay for the larger register file, instructions and
// independent samplers. Keep the old prefix for geometry and replay.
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
