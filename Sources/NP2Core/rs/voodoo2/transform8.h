// Optional fixed-function vertex pipeline for the RS3D accelerator.
// This is an RS extension, not a register of the SST-2. The NT5 display
// driver copies binary32 values as words without touching the x87 state.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "stream.h"

enum {
    RS8_MODEL = 4, RS8_MODEL_PROBE = 5,
    RS8_DUAL = 6, RS8_DUAL_MODEL, RS8_DUAL_PROBE,
    RS8_ENV = 9, RS8_ENV_MODEL, RS8_EFFECTS_PROBE, RS8_DXT_PROBE,
    RS8_TRIPLE = 13, RS8_TRIPLE_MODEL, RS8_TRIPLE_PROBE, RS8_WIDE_PROBE, RS8_COLOR_PROBE,
    RS8_STREAM_PROBE,
    RS8_LIGHTS = 8, RS8_LIGHT_HANDLES = 256
};

typedef struct {
    unsigned kind, diffuse[4], specular[4], ambient[4];
    unsigned position[3], direction[3], range, falloff, attenuation[3], theta, phi;
} RS8Light;

typedef struct {
    unsigned diffuse[4], ambient[4], specular[4], emissive[4], power;
} RS8SurfaceMaterial;

typedef struct {
    unsigned x, y, width, height, near_z, far_z;
    unsigned world[16], view[16], projection[16], texture[16];
    unsigned transform, lighting, ambient, color_vertex, local_viewer, normalize;
    unsigned diffuse, specular, ambient_source, emissive;
    unsigned fog_mode, fog_start, fog_end, density, range_fog;
    RS8SurfaceMaterial surface;
    unsigned count;
    RS8Light lights[RS8_LIGHTS];
} RS8Transform;

// The first word block is exactly the regular RS3D packet. The additional
// state is consumed only for a model-space draw.
typedef struct {
    RS8Packet packet;
    RS8Transform tl;
} RS8Model;

// XYZRHW and model-space draws use the same offset. Ignore the
// model data for XYZRHW as Direct3D has already transformed it.
typedef struct {
    RS8Layer layer;
    unsigned transform, texture[16];
} RS8Second;
typedef struct {
    RS8Model model;
    RS8Second second;
} RS8Dual;
// M00, M01, M10, M11, luminance scale and offset, as binary32 bits.
// Keep the complete two-stage message as a prefix of the third.
typedef struct {
    RS8Dual dual;
    unsigned bump[6];
} RS8Environment;
typedef struct {
    RS8Environment env;
    RS8Second third;
    unsigned middle_bump[6];
} RS8Triple;
_Static_assert(sizeof(RS8Triple) == sizeof(RS8Environment) + sizeof(RS8Second) + 24 &&
               sizeof(RS8Triple) <= 4096, "RS3D third stage layout");
_Static_assert(sizeof(RS8Environment) == sizeof(RS8Dual) + 24 &&
               sizeof(RS8Environment) <= 4096, "RS3D environment draw layout");
_Static_assert(sizeof(RS8Dual) == sizeof(RS8Model) + sizeof(RS8Second) &&
               sizeof(RS8Dual) <= 4096, "RS3D dual draw layout");
_Static_assert(sizeof(RS8Light) == 104 && sizeof(RS8SurfaceMaterial) == 68 &&
               sizeof(RS8Model) == sizeof(RS8Packet) + sizeof(RS8Transform) &&
               sizeof(RS8Model) <= 4096, "RS3D model draw layout");
