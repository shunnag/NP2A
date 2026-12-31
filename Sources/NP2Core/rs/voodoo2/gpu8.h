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
    // Host-only. In this legacy mode the vertex fog factor travels
    // with the alpha of the perspective-corrected specular colour.
    RS8_FOG_COLOR = 16,
    RS8_MATERIALS = 1024,
    RS8_ROWS = 1024, RS8_COLUMNS = 1024 / 16, RS8_TILES = RS8_COLUMNS * (RS8_ROWS / 16),
    RS8_REFS = 1 << 20, RS8_BINS = 16 * RS8_TILES + 1 + RS8_REFS,
    RS8_PIXELS = 1024 * RS8_ROWS,
    RS8_LARGE = 2048, RS8_LARGE_PIXELS = RS8_LARGE * RS8_LARGE,
    RS8_SNAPSHOT = 64 * 1024 * 1024,
    RS8_METRICS = 6, RS8_STAT_BINS = 256, RS8_STAT_EVENTS = 5
};

static inline bool rs8_vertex_fog(unsigned fog)
{
    return fog == 1 || fog == RS8_FOG_COLOR;
}

// Coordinates follow the Direct3D convention (pixel centres at integers).
typedef struct {
    float x, y, z, rw;
    uint32_t diffuse, secondary;
    // For a single-stage sprite, (u1,v1) is its original centre and
    // u2 the reciprocal size. UV0 still records the corner coordinates.
    float u, v, u1, v1, u2, v2;
    // Separate fog and projected depth complements are mutually exclusive.
    // Screen-space inputs without separate fog initialise this to zero.
    union { float fog; float far_z; };
} RS8Vertex;

// The low 27 bits store three 9-bit remainders. Preserve winding
// alongside coverage so each projected face still takes 192 bytes.
// Bits 31:30 are 0 for ordinary triangles (including MSAA), 1 for
// diamond ties, 2 or 3 for ties plus a suppressed column or row.
enum { RS8_BACK_FACE = 1u << 27, RS8_FAR_PLANE = 1u << 28, RS8_CLIP_Z = 1u << 29,
       RS8_LINE_SHIFT = 30, RS8_LINE_COLUMN = 2, RS8_LINE_ROW = 3,
       RS8_LINE_TIES = 1u << RS8_LINE_SHIFT, RS8_SKIP_LAST = 1u << 31 };
typedef struct {
    int32_t offset[3];
    uint32_t remainder;
} RS8Edges;

_Static_assert(RS8_MATERIALS <= UINT16_MAX, "face material index");
typedef struct {
    RS8Vertex v[3];
    uint16_t material, origin;
    float inverse, lod, lod1;
    // Programs and fixed draws without a third texture use this
    // slot for a byte offset into the snapshot, zero for RGBA8.
    union { float lod2; unsigned colors; };
    RS8Edges edges;
} RS8Face;

enum { RS8_DXT5_DIRECT = 1, RS8_DXT5_XY };
typedef struct {
    RS8Image image;
    RS8Style style;
    RS8Layer next, third;
    float bump[6];
    // Zero for the fixed pipeline. Otherwise an offset + 1 into the
    // immutable texture snapshot and this command's first face.
    unsigned program, first;
    // Host-only sampler hint. Never populated from the wire packet.
    // RS8_DXT5_XY needs only T0.xy and can use the clipped vertex cache.
    // Fixed sampling is zero normally, one for generated sprite UVs,
    // or the target extent for legacy mip selection with a separate
    // high bit for five-bit bilinear weights.
    union { unsigned direct_dxt5; unsigned fixed_sampling; };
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
    unsigned blend[3], mask; // Secondary blends, then the four compute outputs.
    unsigned formats[4]; // Zero for integer colour. RT0 is here only for FP.
    unsigned stippled, stipple, reserved[2]; // Padded to the Metal uint4 alignment.
} RS8Region;
enum { RS8_NEEDS_EXTENDED = 1, RS8_NEEDS_LEVELS = 2, RS8_NEEDS_LAYERS = 4, RS8_NON_565 = 8, RS8_PIXEL_PROGRAM = 16,
       RS8_WIDE_TARGET = 32, RS8_RENDER = 64, RS8_PIXEL_PROGRAM20 = 128, RS8_WIDE_DEPTH = 256,
       RS8_POSITION_SHIFT = 9, RS8_POSITION_MASK = 8191u << RS8_POSITION_SHIFT,
       RS8_PIXEL_STATS = 1u << 22, RS8_LEGACY_MSAA = 1u << 23 };

static inline unsigned rs8_region_pass(const RS8Region *r)
{
    return (r->features & RS8_POSITION_MASK) >> RS8_POSITION_SHIFT;
}

// Share the DXT pipelines with floating-point and high-precision vector
// textures. Keep their decoders out of the common 8-bit colour paths.
static inline bool rs8_extended_format(unsigned format)
{
    // 64-bit UNORM and SNORM use the same packed pitch scale as FP16x4.
    return rs8_block_bytes(format) || rs8_float_bytes(format) || rs8_snorm_bytes(format) ||
           rs8_index_bytes(format) || rs8_pair_format(format) || format == RS8_ABGR16;
}

#include "centroid8.h"

// The decoded AA word has nine spare low bits, separate from the
// operation code. Keep the two legacy masks in their original slots.
static inline unsigned rs8_sample_mask(unsigned aa)
{
    if (aa & RS8_AA9) return aa & 511u;
    unsigned mask = (aa & RS8_AA_MASK) >> RS8_AA_SHIFT;
    // H5 selects two bits by chip parity. The second pair of chips
    // sees the same four T-buffer enables as the first.
    return (aa & RS8_H5_AA8) == RS8_H5_AA8 ? mask * 0x11u : mask;
}

static inline unsigned rs8_position(unsigned aa, unsigned sample)
{
    if (aa & RS8_AA_CENTER) return 0;
    if ((aa & RS8_H5_AA8) == RS8_H5_AA8) return RS8_GLIDE_SS | sample;
    // H5 numbers its rotated grid in the opposite order to D3D.
    // The first sample is observable through the auxiliary buffer.
    if ((aa & (RS8_GLIDE_SS | RS8_AA4)) == (RS8_GLIDE_SS | RS8_AA4)) sample = 3 - sample;
    unsigned first = aa & RS8_AA9 ? 7 : aa & RS8_AA2 ? 1 : 3;
    return (sample + first) | (rs8_sample_mask(aa) << 4);
}

// H5 four-chip 8x grid, gpci.c table 9. Raster offsets translate
// geometry, hence the sample point is (8 - offset) / 16. These
// positions are consumed on the host before Metal interpolation.
static inline RS8Offset rs8_shading_offset(unsigned position)
{
    if (!(position & RS8_GLIDE_SS)) return rs8_offset(position);
    static const RS8Offset h5[8] = {
        {32, 96}, {64, 32}, {-96, 32}, {-32, 64},
        {96, -32}, {-64, -32}, {-32, -96}, {32, -64}
    };
    return h5[position & 7];
}

typedef struct {
    RS8Face *faces;
    RS8Material *materials;
    uint8_t *textures;
    uint32_t *plane, *bins, *stats;
} RS8Workspace;

_Static_assert(sizeof(RS8Vertex) == 52 && sizeof(RS8Face) == 192 &&
               sizeof(RS8Material) == 624 && sizeof(RS8Region) == 96, "Metal draw layout");

// Tile lists index absolute coordinates. Compute planes instead pack
// just the affected rectangle, including any alignment at its origin.
static inline bool rs8_large_region(const RS8Region *r)
{
    return r->width > 1024 || r->left > 1024 - r->width ||
           r->height > RS8_ROWS || r->top > RS8_ROWS - r->height;
}

static inline unsigned rs8_depth_offset(const RS8Region *r)
{
    return r->width * r->height > RS8_PIXELS ? RS8_LARGE_PIXELS : RS8_PIXELS;
}

// Synchronous compute outputs are packed one active surface at a time.
// Use one uint for 16/32-bit texels and two or four for wider formats.
// The guest never supplies these offsets or this buffer's length.
static inline unsigned rs8_output_bytes(const RS8Region *r)
{
    if (!r->mask || r->mask > 15 || !r->width || r->width > RS8_LARGE || !r->height || r->height > RS8_LARGE ||
        !!(r->mask & 1) != !!r->formats[0]) return 0;
    unsigned bytes = 0;
    for (unsigned k = 0; k < 4; ++k) if (r->mask & (1u << k)) {
        unsigned step = rs8_target_bytes(r->formats[k]);
        if (r->formats[k] && !step) return 0;
        bytes += step > 4 ? step : 4;
    }
    return bytes * r->width * r->height;
}

// CPU owns these mappings outside GPU execution. The RGB and
// auxiliary planes remain untouched if a submission needs CPU replay.
bool rs8_metal_map(RS8Workspace *);
bool rs8_metal_pixel_pending(void);
bool rs8_metal_specializing(void);
uint32_t *rs8_metal_outputs(const RS8Region *);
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
    bool ps14, ps20, needs_cache;
    unsigned vertices; // number of complete records in the rebased span
    RS8Rect scissor; // guest rectangle for this draw, including projected runs
} RS8MeshDraw;
typedef struct {
    unsigned char *bytes;
    RS8MeshState *uniforms;
    bool points, programs, ps14, ps20, cache_available;
} RS8MeshArena;
enum { RS8_MESH_BYTES = 40 * 1024 * 1024 };
// The transformed vertices live in a separate, lazily grown Metal
// buffer. A pixel program can need all eight texture coordinates.
enum { RS8_ALPHA_STRIDE = 64, RS8_ALPHA_PROGRAM_SLOTS = 3,
       RS8_ALPHA_LIMIT = RS8_MESH_BYTES / RS8_ALPHA_STRIDE };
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
    // Observations on the serial map path, never written by a compiler worker.
    uint64_t pending_maps, first_pending, first_map;
} RS8MetalTiming;
void rs8_metal_measure(RS8MetalTiming *);
void rs8_metal_warm(void);
void rs8_metal_close(void);
