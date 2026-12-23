// Optional fixed-function vertex pipeline for the RS3D accelerator.
// This is an RS extension, not a register of the SST-2. The NT5 display
// driver copies binary32 values as words without touching the x87 state.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "stream.h"

enum {
    RS8_MODEL = 4, RS8_MODEL_PROBE = 5, RS8_LIGHTS = 8, RS8_LIGHT_HANDLES = 256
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
_Static_assert(sizeof(RS8Light) == 104 && sizeof(RS8SurfaceMaterial) == 68 &&
               sizeof(RS8Model) == sizeof(RS8Packet) + sizeof(RS8Transform) &&
               sizeof(RS8Model) <= 4096, "RS3D model draw layout");
