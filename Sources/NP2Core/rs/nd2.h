// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Windows 2000 linear display protocol documented in NP21/W's
// wab/npdisp2k/npdisp_w2k.h. The device has no host graphics or CPU ABI.
#ifndef NP2A_RS_ND2_H
#define NP2A_RS_ND2_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "nd2_lfb.h"
#include "nd2_modes.h"
#include "stipple.h"

#define ND2_BASE 0xc0000000u
#define ND2_CONTROL 0xefff0000u
enum { ND2_SIZE = 64 * 1024 * 1024, ND2_PAGE = 4096 };

// NPDISP 0.4 reserves the last 32 MiB of a 256 MiB aperture for
// device bitmaps. Scanout, targets and private samples stay in the
// original 64 MiB. Only texture storage can extend past that boundary.
enum {
    ND2_APERTURE = 0x10000000, ND2_DDB_FIRST = 0x0e000000,
    ND2_TEXTURE_END = 192 * 1024 * 1024,
    ND2_EXTRA_PAGES = (ND2_APERTURE - ND2_SIZE) / ND2_PAGE
};
typedef struct { uint64_t bits[ND2_EXTRA_PAGES / 64]; } ND2VramPages;

// Explicit opt-in to page flipping. Keep public NPDISP modes unchanged.
enum {
    ND2_RGB565 = 0x565, ND2_XRGB = 0x888,
    ND2_SCAN = 0x44, ND2_HAS_565 = 0x48, ND2_HAS_XRGB = 0x4c,
    ND2_HAS_GPU = 0x50, ND2_GPU_STATE = 0x54, ND2_GPU_FEATURES = 0x58,
    ND2_RASTER_STATUS = 0x5c, ND2_RASTER_POLL = 0x60, ND2_FLIP_POLL = 0x64,
    ND2_QUEUE_FLIP = 0x68, ND2_QUEUE_V1 = 0x46504c51,
    ND2_RASTER_POSITION = 0x6c, // high half is X instead of the frame sequence
    ND2_GPU_FEATURES2 = 0x70, ND2_GPU_WAIT = 0x74, ND2_GPU_IDLE = 0x454c4449,
    // Keep 0x78 clear so even a misaligned GPU_WAIT poll remains zero.
    ND2_GPU_FEATURES3 = 0x7c, ND2_GPU_FEATURES4 = 0x80,
    ND2_SWAP_CONTROL = 0x84, ND2_SWAP_HISTORY = 0x88,
    ND2_HISTORY_START = 0x48535431, ND2_HISTORY_STOP = 0x48535430,
    ND2_STATS_CONTROL = 0x8c, ND2_PIXELS_IN = 0x90, ND2_CHROMA_FAIL = 0x94,
    ND2_Z_FAIL = 0x98, ND2_ALPHA_FAIL = 0x9c, ND2_PIXELS_OUT = 0xa0,
    ND2_STATS_START = 0x50585331, ND2_STATS_STOP = 0x50585330,
    // A tagged control read also negotiates support. Available only
    // while the fullscreen Glide pixel counters own an RGB565 target.
    ND2_STIPPLE_CONTROL = 0xa4, ND2_STIPPLE_DATA = 0xa8,
    ND2_STIPPLE_TAG = 0x53335400,
    ND2_GPU_FEATURES5 = 0xac, ND2_GPU_FEATURES6 = 0xb0,
    ND2_STAMP_LO = 0xb4, ND2_STAMP_HI = 0xb8,
    ND2_EPOCH_LO = 0xbc, ND2_EPOCH_HI = 0xc0, ND2_STAMP_HZ = 1000000000,
    ND2_GPU_FEATURES7 = 0xc4, ND2_RECT_SUBMIT = 0xc8, ND2_GPU_FEATURES8 = 0xcc,
    // RS-GPU only. Write a packet address, read the tagged result.
    // These ports do not overlap NPDISP 0.4's optional submit window.
    ND2_BLIT_PORT = 0xd0, ND2_OUTPUT_PORT = 0xd4, ND2_GDI_PORT = 0xd8, ND2_RECT_PORT = 0xdc,
    ND2_GDI_RESULT = 0x47444900,
    ND2_GPU_FEATURES9 = 0xe0,
    ND2_GPU_V1 = 0x31554752, ND2_GPU_PITCH = 1024,
    ND2_GPU_ROWS = 768, ND2_GPU_WORDS = ND2_GPU_PITCH * ND2_GPU_ROWS, ND2_GPU_BYTES = 8 * ND2_GPU_WORDS,
    // Single-sample targets can borrow part of the second sample allocation.
    ND2_GPU_MAX_ROWS = 1024, ND2_GPU_MAX_WORDS = ND2_GPU_PITCH * ND2_GPU_MAX_ROWS,
    ND2_GPU_LARGE_EDGE = 2048, ND2_GPU_LARGE_WORDS = ND2_GPU_LARGE_EDGE * ND2_GPU_LARGE_EDGE
};

// Off-screen single-sample targets reuse idle multisample storage.
// Keep both older strides and all legacy plane offsets unchanged.
typedef enum {
    ND2_GPU_STANDARD, ND2_GPU_TALL, ND2_GPU_LARGE
} ND2Layout;

static inline ND2Layout nd2_layout(unsigned width, unsigned height)
{
    if (width > ND2_GPU_PITCH || height > ND2_GPU_MAX_ROWS) return ND2_GPU_LARGE;
    return height > ND2_GPU_ROWS ? ND2_GPU_TALL : ND2_GPU_STANDARD;
}

static inline unsigned nd2_plane_pitch(ND2Layout layout)
{
    return layout == ND2_GPU_LARGE ? ND2_GPU_LARGE_EDGE : ND2_GPU_PITCH;
}

static inline unsigned nd2_plane_words(ND2Layout layout)
{
    return layout == ND2_GPU_LARGE ? ND2_GPU_LARGE_WORDS :
           layout == ND2_GPU_TALL ? ND2_GPU_MAX_WORDS : ND2_GPU_WORDS;
}

// Newer RS-GPU capabilities can be read without submitting an unknown
// rendering command to older hosts. Reject zero and open-bus values.
enum {
    ND2_FEATURE_TAG = 0x52530000, ND2_D24S8 = 1,
    ND2_ARGB_TARGET = 2, ND2_SEPARATE_ALPHA = 4, ND2_TWO_SIDED = 8, ND2_ADDRESS_MODES = 16,
    ND2_GLIDE_DEPTH = 32, ND2_CHANNEL_TEXTURES = 64, ND2_SRGB = 128, ND2_DISPLAY_RAMP = 256,
    ND2_SAMPLER_LOD = 512, ND2_GLIDE_MIPS = 1024, ND2_ANISOTROPY = 2048,
    ND2_RASTER = 4096, ND2_WAIT_FLIP = 8192, ND2_USER_CLIP = 16384, ND2_FRONT_565 = 32768
};

// A different high word also rejects a mirror of the first, now full,
// capabilities register. Old hosts return zero for unassigned offsets.
enum { ND2_FEATURE_TAG2 = 0x52320000, ND2_VERTEX_FORMATS = 1,
       ND2_QUERY_EVENT = 2, ND2_QUERY_OCCLUSION = 4, ND2_MRT = 8, ND2_PIXEL_PIPE = 16,
       ND2_MULTISAMPLE = 32, ND2_GAME_MODES = 64, ND2_LFB_READBACK = 128, ND2_VOLUME = 256,
       ND2_GLIDE_TMU = 512, ND2_AUTOGEN = 1024, ND2_VOLUME_FORMATS = 2048, ND2_VS2X = 4096,
       ND2_GLIDE_FOG = 8192, ND2_TABLE_FOG = 16384, ND2_PS2B = 32768 };

static inline bool nd2_features2(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG2 && (value & bits) == bits;
}

// The first two feature words are full. Use a new signature so a
// mirrored register cannot enable an extended shader instruction.
enum { ND2_FEATURE_TAG3 = 0x52330000, ND2_PS2A = 1, ND2_PS2_STATIC = 2, ND2_PS2_DYNAMIC = 4,
       ND2_SMOOTH_565 = 8, ND2_ANISOTROPY16 = 16, ND2_TEXTURE_4K = 32, ND2_PROJECTED = 64, ND2_SM30 = 128,
       ND2_FLOAT_TEXTURES = 256, ND2_FLOAT_TARGETS = 512, ND2_MIXED_TARGETS = 1024, ND2_GLIDE_DITHER = 2048,
       ND2_LINES = 4096, ND2_POLYGON_FILL = 8192, ND2_SMOOTH_LINES = 16384, ND2_PAGE_CURSOR = 32768 };

static inline bool nd2_features3(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG3 && (value & bits) == bits;
}

// A fourth independent word. Old adapters may return zero, all ones
// or mirror earlier offsets. None may enable an auxiliary write.
enum { ND2_FEATURE_TAG4 = 0x52340000, ND2_GLIDE_AUX_ALPHA = 1,
       ND2_MATRIX_PALETTE = 2, ND2_VERTEX_TWEEN = 4, ND2_TEXTURE_BLEND = 8,
       ND2_TEXTURE_INPUTS = 16, ND2_PREMODULATE = 32, ND2_WIDE_UNORM = 64, ND2_WIDE_SNORM = 128,
       ND2_GLIDE_RANGE = 256, ND2_CXV8U8 = 512, ND2_GLIDE_HISTORY = 1024,
       ND2_TEXTURE_PALETTE = 2048, ND2_GLIDE_STATS = 4096, ND2_YUV_BLIT = 8192,
       ND2_VOLUME_NPOT = 16384, ND2_CUBE_NPOT = 32768 };

static inline bool nd2_features4(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG4 && (value & bits) == bits;
}

// Negotiate each texture shape separately. Older hosts may support
// 2D gradients alone, or both 2D and cube gradients without volumes.
enum { ND2_FEATURE_TAG5 = 0x52350000, ND2_CUBE_ANISOTROPY = 1, ND2_VOLUME_ANISOTROPY = 2, ND2_COORD_WRAP = 4,
       ND2_COORD_WRAP_SM3 = 8, ND2_GLIDE_COMBINE = 16, ND2_FIXED8 = 32, ND2_TEXTURE_422 = 64,
       ND2_PACKED_RGB = 128, ND2_SRGB_CHANNELS = 256, ND2_FRONT_8888 = 512, ND2_GLIDE_Z24 = 1024,
       ND2_GLIDE_PREFOG = 2048, ND2_GLIDE_LFB32 = 4096, ND2_D24X4S4 = 8192,
       ND2_GLIDE_BIG = 16384, ND2_DEPTH_COPY = 32768 };

static inline bool nd2_features5(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG5 && (value & bits) == bits;
}

enum { ND2_FEATURE_TAG6 = 0x52360000, ND2_TALL_TARGETS = 1, ND2_QUERY_TIME = 2,
       ND2_INDEX32 = 4, ND2_OPAQUE_BLIT = 8, ND2_UNORM_TARGETS = 16, ND2_VERTEX_CXV8U8 = 32,
       ND2_GLIDE_1555 = 64, ND2_MULTISAMPLE9 = 128, ND2_GLIDE_SS2 = 256, ND2_GLIDE_SS2A1 = 512,
       ND2_GLIDE_SS2A8 = 1024, ND2_GLIDE_SS4 = 2048, ND2_TEXTURE_HEAP = 4096,
       ND2_LARGE_TARGETS = 8192, ND2_GLIDE_SS8 = 16384, ND2_GLIDE_EQ = 32768 };

static inline bool nd2_features6(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG6 && (value & bits) == bits;
}

enum { ND2_FEATURE_TAG7 = 0x52370000, ND2_DEPTH_TEXTURES = 1, ND2_TEXT_ADVANCE = 2,
       ND2_DD_SOURCE_KEY = 4, ND2_OVAL_ROWS = 8, ND2_BOX_STROKE = 16, ND2_GLIDE_RAW32 = 32,
       ND2_D15S1 = 64, ND2_DD_SUBMIT = 128, ND2_GLIDE_RAW_Z32 = 256, ND2_PACKED_SHADOWS = 512,
       ND2_FLOAT_DEPTH = 1024, ND2_FLOAT_SHADOW = 2048, ND2_DD_MIRROR = 4096,
       ND2_DD_STRETCH = 8192, ND2_D24FS8 = 16384, ND2_D24FS8_SHADOW = 32768 };

// RS-GPU only. Keep NPDISP's direct glyph flag in bit zero so that a
// decoder without the extension rejects the request before painting.
// The driver's synchronous call keeps the guest array alive throughout.
enum { ND2_TEXT_POSITIONED = 3, ND2_TEXT_HORIZONTAL = 2, ND2_TEXT_VERTICAL = 4, ND2_TEXT_REVERSED = 8 };

static inline bool nd2_features7(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG7 && (value & bits) == bits;
}

enum { ND2_FEATURE_TAG8 = 0x52380000, ND2_D24FS8_MS = 1, ND2_D32 = 2,
       ND2_D32_SHADOW = 4, ND2_GLIDE_WINDOW_PIPE = 8, ND2_GLIDE_WINDOW565 = 16,
       ND2_SIGNED_VOLUMES = 32, ND2_DD_DEST_KEY = 64, ND2_DD_DUAL_KEY = 128, ND2_AUTOGEN_16 = 256,
       ND2_AUTOGEN_CHANNELS = 512, ND2_AUTOGEN_UNORM = 1024, ND2_GDI_SUBMIT = 2048,
       ND2_AUTOGEN_FLOAT = 4096, ND2_DD_REPLY = 8192, ND2_AUTOGEN_SIGNED = 16384,
       ND2_OFFSCREEN_565 = 32768 };

static inline bool nd2_features8(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG8 && (value & bits) == bits;
}

enum { ND2_FEATURE_TAG9 = 0x52390000, ND2_OFFSCREEN_565_MS = 1, ND2_GLIDE_EYE_FOG = 2,
       ND2_GDI_LINE_MIX = 4, ND2_GDI_BOX_MIX = 8, ND2_MRT_SRGB = 16, ND2_GDI_OVAL_MIX = 32,
       ND2_DD_OVERLAY = 64 };

static inline bool nd2_features9(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG9 && (value & bits) == bits;
}

// Restrict the fast path to equal foreground and background mixes.
// ROP2 - 1 is a four-bit table indexed by (pen, destination). Resolve
// both possible results once per primitive, including the high byte.
// The pixel operation becomes (destination & keep) ^ colour.
static inline bool nd2_solid_rop2(uint32_t mix, bool brush, uint32_t *colour, uint32_t *keep)
{
    unsigned mode = mix & 255;
    if (!mode || mode > 16 || (mix >> 8) != mode) return false;
    unsigned op = mode - 1;
    if ((op & 3) != (op >> 2) && !brush) return false;
    uint32_t p = *colour;
    uint32_t zero = (~p & (0u - (op & 1))) | (p & (0u - ((op >> 2) & 1)));
    uint32_t one = (~p & (0u - ((op >> 1) & 1))) | (p & (0u - (op >> 3)));
    *keep = zero ^ one;
    *colour = zero;
    return true;
}

// The high word counts starts of active scanout modulo 65536. Lines
// include the vertical porch and sync pulse. Only full DWORD reads of
// POLL may yield the remainder of a short CPU slice to the next event.
enum { ND2_LINE = 0x3fff, ND2_RASTER_VALID = 0x4000, ND2_VBLANK = 0x8000 };

// One packed 4:2:2 video plane. Addresses are byte offsets in the
// DirectDraw heap. The crop is relative to the unscaled source. The
// signed destination is clipped after mapping to the source rectangle.
enum { ND2_SET_OVERLAY = 0x31564f53, ND2_HIDE_OVERLAY = 0x31564f48,
       ND2_OVERLAY_DEST_KEY = 1, ND2_OVERLAY_EDGE = 2048 };
typedef struct {
    uint32_t size, format, base, pitch, width, height;
    uint32_t left, top, columns, rows;
    int32_t x, y;
    uint32_t dest_width, dest_height, flags, key;
} ND2Overlay;
_Static_assert(sizeof(ND2Overlay) == 64, "RS-GPU video overlay packet");

// The display driver passes the three 256-WORD arrays from NT5.
// Only the upper eight bits of each entry reach the virtual DAC.
enum { ND2_SET_RAMP = 0x39504d47 };
// RS-GPU uses the NPDISP 0.3 shape format on the paged display.
enum { ND2_SET_POINTER = 0x52554350 };
typedef struct { uint8_t red[256], green[256], blue[256]; } ND2Ramp;

static inline bool nd2_features(uint32_t value, uint32_t bits)
{
    return (value & 0xffff0000u) == ND2_FEATURE_TAG && (value & bits) == bits;
}

// The runtime validates the pair of Shader Model 3 versions together
// with its fixed-function prerequisites. Never infer those prerequisites
// from an isolated new feature bit or a mirrored capabilities register.
static inline bool nd2_sm30(uint32_t first, uint32_t second, uint32_t third)
{
    return nd2_features(first, ND2_D24S8 | ND2_TWO_SIDED | ND2_USER_CLIP |
                       ND2_ADDRESS_MODES | ND2_SAMPLER_LOD | ND2_ANISOTROPY) &&
           nd2_features2(second, ND2_VERTEX_FORMATS | ND2_VOLUME | ND2_VS2X | ND2_PS2B) &&
           nd2_features3(third, ND2_PS2A | ND2_PS2_STATIC | ND2_PS2_DYNAMIC |
                         ND2_ANISOTROPY16 | ND2_TEXTURE_4K | ND2_PROJECTED | ND2_SM30);
}

// Aligned, read-only status. A queued offscreen transfer can accept
// a flip to that same page without waiting for the GPU.
enum { ND2_GPU_DRAW = 1u << 26, ND2_GPU_IMAGE = 1u << 27, ND2_GPU_FLIP = 1u << 28 };

static inline bool nd2_paged(uint32_t kind)
{
    return kind == ND2_RGB565 || kind == ND2_XRGB;
}

typedef struct {
    uint32_t active, mode, address, status;
    uint32_t width, height, depth, stride;
} ND2State;

// One scheduled page change. scan_base remains the actual visible page.
// A zero request means idle. Target page zero is a valid primary.
typedef struct { uint32_t target, request; } ND2Swap;
typedef struct { uint32_t packed, retrace; } ND2History;

// Voodoo2 FBI statistics, sections 5.35 to 5.39. Only triangles
// contribute to the first counter. A fast fill can increase the last.
typedef struct { uint32_t input, chroma, depth, alpha, output; } ND2PixelStats;
enum { ND2_PIXEL_MASK = 0x00ffffffu };

static inline bool nd2_stats_valid(ND2PixelStats p)
{
    return (p.input | p.chroma | p.depth | p.alpha | p.output) <= ND2_PIXEL_MASK;
}

static inline void nd2_count_pixels(ND2PixelStats *p, unsigned input, unsigned chroma,
                                    unsigned depth, unsigned alpha, unsigned output)
{
    p->input = (p->input + input) & ND2_PIXEL_MASK;
    p->chroma = (p->chroma + chroma) & ND2_PIXEL_MASK;
    p->depth = (p->depth + depth) & ND2_PIXEL_MASK;
    p->alpha = (p->alpha + alpha) & ND2_PIXEL_MASK;
    p->output = (p->output + output) & ND2_PIXEL_MASK;
}

typedef struct {
    uint16_t x, y;
    uint16_t hot_x, hot_y, width, height, pitch, format;
} ND2Pointer;

// Only the bus owner sets this fence. A page may become the logical
// front before its pixels can be consumed by the CPU or a host scan.
// Leave the old page on screen while the driver waits for the planes.
// A flip may cross at most one core boundary per submitted or queued
// sample pass (one to four). Never retain the host sink.
typedef struct {
    uint32_t base, previous;
    bool image, flipped, polled;
    uint8_t carried, extra_passes;
    bool (*busy)(void);
} ND2Fence;

// Optional, synchronous extensions of the command register. The portable
// device keeps returning unsupported until the host binds a handler.
enum { ND2_OK = 1, ND2_INVALID, ND2_UNSUPPORTED };
// Optional host observer. Only full-screen updates can present a
// completed 3D image. Counters and callbacks are outside the saved state.
enum { ND2_DISPLAY_MODE, ND2_DISPLAY_FLIP, ND2_DISPLAY_COPY, ND2_DISPLAY_RENDER,
       ND2_CORE_ENTER, ND2_CORE_LEAVE };
// In 9x mode the guest owns three planes per allocation. The same
// offsets select two more triplets in private memory. No new guest
// address range, PCI mapping or change to the ordinary video heap.
// Glide stores the first two colour and auxiliary samples here.
// Four-sample chains add another pair. Eight-sample chains also
// need four more planes. Allocate these sets only on first use.
enum { ND2_BANK_WORDS = ND2_SIZE / ND2_PAGE / 64 };
typedef struct {
    uint64_t bits[ND2_BANK_WORDS];
    uint8_t data[2][ND2_SIZE];
} ND2Banks9;
typedef struct {
    uint64_t bits[ND2_BANK_WORDS];
    uint8_t data[4][ND2_SIZE];
} ND2Banks8;

typedef struct ND2 {
    ND2State state;
    // Private colour and depth storage of the integrated adapter. Neither
    // plane aliases the guest-visible heap or a PCI aperture.
    uint16_t *gpu; // RGB565, Z16 and X8R8G8B8 planes in that order
    // Units of ND2_GPU_BYTES. Zero for a legacy, single-sample allocation.
    unsigned gpu_capacity, gpu_samples;
    ND2Banks9 *banks9, *banks4;
    ND2Banks8 *banks8;
    void (*gpu_warm)(void);
    void (*gpu_finish)(void);
    // The host execution timeline stays outside the saved guest.
    uint64_t (*gpu_clock)(void);
    uint64_t gpu_epoch;
    ND2Fence *fence;
    bool gpu_used;
    bool gpu_aa565; // packed samples behind a 32-bit scan page
    ND2Layout gpu_layout;
    bool sync_status; // host test policy, outside ND2State
    // Optional synchronous sink, borrowed for a single core call.
    uint64_t render_id, render_ends; // Only meaningful on flips counted by the timing sink.
    void (*present)(void *, const uint32_t *, uint32_t, uint32_t, uint64_t, uint64_t);
    void *present_context;
    void (*display_event)(struct ND2 *, unsigned kind, uint32_t source);
    unsigned (*extension)(struct ND2 *, uint32_t op);
    uint32_t (*audio)(unsigned offset, bool write, uint32_t value);
    uint64_t (*display_clock)(uint32_t *hz, unsigned wait_ns);
    // Only ordinary memory on the calling CPU. The page callback never
    // walks a device or exposes a guest pointer as a host address.
    uint8_t *(*page)(void *context, uint32_t linear, bool write);
    // Optional read-only mapping for consecutive virtual pages. All
    // results expire at the end of the current synchronous request.
    bool (*read_pages)(void *context, uint32_t start, unsigned count, uint8_t **pages);
    // Optional synchronous host copy. False means no job ran. The
    // caller keeps every page pinned until the last job has returned.
    bool (*upload_jobs)(unsigned count, void *context, void (*run)(void *, size_t));
    void *context;
    uint32_t *pixels, *scratch;
    ND2VramPages *vram; // non-NULL only with the larger allocation
    // A host-only texture snapshot is reusable until the next VRAM
    // write. Zero means that no proof of unchanged contents exists.
    uint64_t texture_epoch;
    unsigned capacity, written;
    uint32_t scan_base;
    ND2Swap swap;
    ND2Lfb lfb;
    ND2Overlay overlay;
    bool dirty, resized, accelerate, movsd, regions, text, effects, scale;
    ND2Pointer cursor;
    uint8_t *shape;
    uint32_t *output;
    ND2Ramp *ramp; // NULL is identity. Scanout only, never alters VRAM.
    unsigned left, top, right, bottom;
    unsigned changed_start, changed_end;
    bool pointer, composited, ddb, smooth, argb1555;
    bool submit, shapes;
    uint8_t submit_status;
    bool recording_swaps;
    ND2History history;
    bool counting_pixels;
    ND2PixelStats stats;
    ND2Stipple stipple;
    uint32_t stats_starts, stats_reads; // diagnostic totals, independent of guest resets
    uint32_t yuy2_blits, uyvy_blits, yuv_linear;
    // Host diagnostics only. Never part of the saved state or guest counters.
    bool track_gdi;
    uint64_t dib_uploads[2][2]; // [negative stride][mapped each row separately]
    uint64_t dib_batches; // subset of top-down, single-range uploads
    uint64_t dd_keyed_blits, dd_dest_blits, dd_dual_blits, dd_stretch_blits;
    struct {
        uint64_t xlate, surface, source, mask, adjustment, rop;
        uint64_t blackonwhite, whiteonblack, halftone, other, extent, snapshot;
    } scale_limits;
    struct { uint64_t accepted, declined; } gdi_calls[11], output_calls;
} ND2;

static inline unsigned nd2_texture_end(const ND2 *d)
{
    return d->gpu && d->vram ? ND2_TEXTURE_END : ND2_SIZE;
}

// Only for checked, non-empty ranges between ND2_SIZE and ND2_APERTURE.
// CPU uploads and GPU-generated mip levels share the sparse dirty map.
static inline void nd2_mark_vram(ND2 *d, unsigned start, unsigned end)
{
    unsigned first = (start - ND2_SIZE) / ND2_PAGE, last = (end - 1 - ND2_SIZE) / ND2_PAGE;
    for (unsigned i = first; i <= last; ++i)
        d->vram->bits[i / 64] |= UINT64_C(1) << (i % 64);
}

// All planes in one bank group are updated together. Call only for
// checked, non-empty half-open intervals within the 64 MiB heap.
static inline void nd2_mark_pages(uint64_t *bits, unsigned start, unsigned end)
{
    for (unsigned i = start / ND2_PAGE; i <= (end - 1) / ND2_PAGE; ++i)
        bits[i / 64] |= UINT64_C(1) << (i % 64);
}

static inline void nd2_mark_banks9(ND2Banks9 *banks, unsigned start, unsigned end)
{
    nd2_mark_pages(banks->bits, start, end);
}

static inline bool nd2_gpu_time(const ND2 *d)
{
    return d->gpu && d->gpu_finish && d->gpu_clock && !d->sync_status;
}

static inline bool nd2_tall_targets(const ND2 *d)
{
    return d->gpu && d->gpu_capacity >= 2;
}

static inline bool nd2_large_targets(const ND2 *d)
{
    return d->gpu && d->gpu_capacity >= (8 * ND2_GPU_LARGE_WORDS + ND2_GPU_BYTES - 1) / ND2_GPU_BYTES;
}

static inline bool nd2_layout_supported(const ND2 *d, ND2Layout layout)
{
    return layout == ND2_GPU_STANDARD || (layout == ND2_GPU_TALL && nd2_tall_targets(d)) ||
           (layout == ND2_GPU_LARGE && nd2_large_targets(d));
}

static inline void nd2_sync(ND2 *d)
{
    if (d->fence) d->gpu_finish();
}

bool nd2_swap_valid(const ND2State *, uint32_t visible, ND2Swap);
bool nd2_lfb_active_valid(const ND2 *, const ND2State *, uint32_t visible, bool argb1555, const ND2Lfb *);
void nd2_check_swap(ND2 *);
void nd2_record_flip(ND2 *);

// Only a busy, polled flip can cross a core boundary. Retire it with
// this call's sink at the first opportunity, even if polling stopped.
static inline void nd2_frame_begin(ND2 *d)
{
    // A reset can be superseded while configuring the machine. Only
    // start the optional compiler once the adapter reaches a frame.
    if (d->gpu_warm) {
        void (*warm)(void) = d->gpu_warm;
        d->gpu_warm = NULL;
        warm();
    }
    ND2Fence *f = d->fence;
    if (f && f->carried && (!f->busy || !f->busy())) nd2_sync(d);
}

static inline void nd2_frame_end(ND2 *d)
{
    if (d->swap.request) nd2_check_swap(d);
    ND2Fence *f = d->fence;
    if (!f) return;
    if (f->flipped && f->polled && f->carried <= f->extra_passes &&
        !d->sync_status && f->busy && f->busy()) {
        ++f->carried;
        f->polled = false; // No carry without a fresh blocking wait.
    } else nd2_sync(d);
}

bool nd2_create(ND2 *, uint8_t *(*page)(void *, uint32_t, bool), void *context);
bool nd2_expand_vram(ND2 *); // immediately after creation, before the first guest access
void nd2_destroy(ND2 *);
bool nd2_request(ND2 *, void *packet, unsigned bytes);
bool nd2_valid(const ND2State *);
bool nd2_scan_valid(const ND2State *, uint32_t offset);
bool nd2_overlay_valid(const ND2State *, uint32_t base, const ND2Overlay *);
bool nd2_primary_banks_valid(const uint64_t *, bool primary);
bool nd2_reserve_samples4(ND2 *);
bool nd2_reserve_samples8(ND2 *);
bool nd2_geometry(const ND2 *, unsigned *width, unsigned *height);
unsigned nd2_pointer_size(const ND2Pointer *);
const uint32_t *nd2_scanout(ND2 *);

// Called after an immediate page switch or completion of a queued one.
// A hidden page, an unfinished transfer and ordinary GDI writes still
// use the regular framebuffer path. Never wait here for another frame.
static inline void nd2_present_flip(ND2 *d)
{
    if (d->recording_swaps) nd2_record_flip(d);
    if (!d->present || !d->gpu || d->fence || !d->dirty ||
        (d->state.active != ND2_XRGB && d->state.active != ND2_RGB565)) return;
    unsigned w, h;
    if (!nd2_geometry(d, &w, &h)) return;
    const uint32_t *pixels = nd2_scanout(d);
    if (!pixels) return;
    uint64_t id = d->display_event ? d->render_id : 0;
    d->present(d->present_context, pixels, w, h, id, id ? d->render_ends : 0);
    d->dirty = false;
}

// Caller has already validated the complete readable input span.
bool nd2_copy_forward(ND2 *, uint32_t address, const uint8_t *source, unsigned bytes);
uint32_t nd2_read(ND2 *, uint32_t address, unsigned bytes);
void nd2_write(ND2 *, uint32_t address, unsigned bytes, uint32_t value);
static inline bool nd2_contains(uint32_t address)
{
    return address - ND2_BASE < ND2_SIZE || address - ND2_CONTROL < ND2_PAGE;
}
#endif
