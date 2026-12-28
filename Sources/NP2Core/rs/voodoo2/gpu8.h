// Fixed-size, host-owned input and output buffers. No CPU mapping, guest
// address, PCI state or OS handle crosses the compute interface.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "stream.h"
#include <stdint.h>
#include <stdbool.h>

enum {
    RS8_GRID = 256, RS8_UNIT_AREA = RS8_GRID * RS8_GRID,
    RS8_GROUP = 32768,
    RS8_MATERIALS = 1024,
    RS8_COLUMNS = 1024 / 16, RS8_TILES = RS8_COLUMNS * (768 / 16),
    RS8_REFS = 1 << 20, RS8_BINS = 4 * RS8_TILES + 1 + RS8_REFS,
    RS8_PIXELS = 1024 * 768,
    RS8_SNAPSHOT = 64 * 1024 * 1024,
    RS8_METRICS = 6
};

// Coordinates follow the Direct3D convention (pixel centres at integers).
typedef struct {
    float x, y, z, rw;
    uint32_t diffuse, secondary;
    float u, v, u1, v1, u2, v2;
    // Separate fog and projected D24 complements are mutually exclusive.
    // Screen-space inputs without separate fog initialise this to zero.
    union { float fog; float far_z; };
} RS8Vertex;

// The low 27 bits store three 9-bit remainders. Preserve winding
// alongside coverage so each projected face still takes 192 bytes.
enum { RS8_BACK_FACE = 1u << 27, RS8_FAR_PLANE = 1u << 28, RS8_CLIP_Z = 1u << 29 };
typedef struct {
    int32_t offset[3];
    uint32_t remainder;
} RS8Edges;

typedef struct {
    RS8Vertex v[3];
    unsigned material;
    float inverse, lod, lod1, lod2;
    RS8Edges edges;
} RS8Face;

typedef struct {
    RS8Image image;
    RS8Style style;
    RS8Layer next, third;
    float bump[6];
    // Zero for the fixed pipeline. Otherwise an offset + 1 into the
    // immutable texture snapshot and this command's first face.
    unsigned program, first;
    // Host-only sampler hint. Never populated from the wire packet.
    unsigned direct_dxt5;
    RS8Output9 output;
    RS8Depth9 depth;
    // The two APIs never fog the same draw. Both snapshots fit in
    // the 16 words already reserved for Glide's table on the GPU.
    union { uint8_t fog_table[64]; RS8PixelFog pixel_fog; };
} RS8Material;

typedef struct {
    // tiled is zero for a flat list or log2(tile width) for a grid.
    unsigned left, top, width, height, cards, faces, tiled, features;
    RS8Rect scissor; // Absolute coordinates. Zero right edge disables the test.
    unsigned blend[3], mask; // Colour outputs 1..3, synchronous compute only.
} RS8Region;
enum { RS8_NEEDS_DXT = 1, RS8_NEEDS_LEVELS = 2, RS8_NEEDS_LAYERS = 4, RS8_NON_565 = 8, RS8_PIXEL_PROGRAM = 16,
       RS8_WIDE_TARGET = 32, RS8_RENDER = 64, RS8_PIXEL_PROGRAM20 = 128, RS8_WIDE_DEPTH = 256,
       RS8_POSITION_SHIFT = 9, RS8_POSITION_MASK = 7u << RS8_POSITION_SHIFT };

// Offset from the D3D integer pixel centre in 1/256 pixel units.
// A diagonal pair and a rotated grid. Halfway points on shared edges
// keep the top-left rule. Only the host sets the position of a pass.
typedef struct { int x, y; } RS8Offset;
static inline RS8Offset rs8_offset(unsigned position)
{
    static const RS8Offset pattern[8] = {
        {0, 0}, {64, 64}, {-64, -64},
        {-32, -96}, {96, -32}, {-96, 32}, {32, 96}, {0, 0}
    };
    return pattern[position & 7];
}

static inline unsigned rs8_position(unsigned aa, unsigned sample)
{
    return (aa & RS8_AA_CENTER) ? 0 : sample + (aa & RS8_AA2 ? 1 : 3);
}

typedef struct {
    RS8Face *faces;
    RS8Material *materials;
    uint8_t *textures;
    uint32_t *plane, *bins;
} RS8Workspace;

_Static_assert(sizeof(RS8Vertex) == 52 && sizeof(RS8Face) == 192 &&
               sizeof(RS8Material) == 624 && sizeof(RS8Region) == 64, "Metal draw layout");

// CPU owns these mappings outside GPU execution. The RGB and
// auxiliary planes remain untouched if a submission needs CPU replay.
bool rs8_metal_map(RS8Workspace *);
uint32_t *rs8_metal_outputs(void);
bool rs8_metal_triangles(const RS8Region *);
bool rs8_metal_run(const RS8Region *, uint32_t counters[RS8_METRICS]);

// Raw, immutable object-space draws for the integrated device. These
// buffers are not mapped into guest memory and are never serialized.
typedef float MeshVec __attribute__((ext_vector_type(4)));
#define RS8_MESH_TYPES(...) __VA_ARGS__
#include "mesh_layout8.h"
_Static_assert(sizeof(RS8MeshState) == 1552, "indexed uniforms");
typedef struct {
    unsigned data, indices, count, cull;
    unsigned x, y, width, height;
    float near_z, far_z;
    unsigned program; // byte offset + 1 into the checked mesh arena
    bool ps14, ps20;
    unsigned vertices; // number of complete records in the rebased span
} RS8MeshDraw;
typedef struct {
    unsigned char *bytes;
    RS8MeshState *uniforms;
    bool points, programs, ps14, ps20;
} RS8MeshArena;
enum { RS8_MESH_BYTES = 40 * 1024 * 1024 };
bool rs8_metal_mesh_map(RS8MeshArena *);
bool rs8_metal_mesh_run(const RS8MeshDraw *, unsigned, const RS8Region *);

// On success the complete arena stays pinned until rs8_metal_complete.
// A null draw list selects expanded triangles. Compute is synchronous.
bool rs8_metal_submit(const RS8MeshDraw *, unsigned, const RS8Region *);
bool rs8_metal_busy(void);
bool rs8_metal_complete(void);

// Optional observer, owned by the serial bus thread through reset.
typedef struct {
    uint64_t commands, measured, encoding, waiting, gpu;
} RS8MetalTiming;
void rs8_metal_measure(RS8MetalTiming *);
void rs8_metal_warm(void);
void rs8_metal_close(void);
