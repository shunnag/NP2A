// CPU / Metal layout for a single ordered draw using a pixel program.
// Four float4 texture coordinates do not enlarge ordinary RS8Vertex.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "pixel_program8.h"
typedef struct {
    RS8Image face[6];
    RS8Stage stage;
    float bump[6];
} RS8PSMap;
typedef struct {
    RS8PSProgram program;
    unsigned cubes, reserved[3];
    RS8PSMap map[4];
    RS8Color constants[8];
} RS8PSState;
typedef struct { RS8Color t[4]; } RS8PSUV;
typedef struct { RS8PSUV v[3]; RS8Color lod; } RS8PSFace;
_Static_assert(sizeof(RS8PSMap) == 600 && sizeof(RS8PSState) == 2960 &&
               sizeof(RS8PSFace) == 208, "RS3D programmed fragment layout");
#include "gradient8.h"
#include "pixel_math8.h"
