// Private DirectDraw transport used by the RS display DLL.
// Offsets within the NPDISP aperture, never process or host addresses.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_ND2_RECT_H
#define NP2A_RS_ND2_RECT_H

enum {
    ND2_RECT = 0x32425352, ND2_RECT_VERSION = 0x10000,
    // Local floating-point surfaces only. bits is an RS8 format ID,
    // and FILL carries the original D3DCOLOR independent of scanout.
    ND2_RECT_FLOAT = 0x10001,
    // Local depth copy only. bits is 16 or 32 regardless of scanout.
    // color is the number of samples (1, 2, 4 or 9).
    ND2_RECT_DEPTH = 0x10002,
    // Read from a local texture level. Only the source can exceed
    // scanout dimensions. The bits field follows VERSION or FLOAT.
    ND2_RECT_TEXTURE = 0x10003, ND2_RECT_FLOAT_TEXTURE = 0x10004,
    // X8R8G8B8 <-> A8R8G8B8. Preserve RGB, set the high byte
    // to 255. Only the texture variant relaxes the source dimensions.
    ND2_RECT_OPAQUE = 0x10005, ND2_RECT_OPAQUE_TEXTURE = 0x10006,
    // DirectDraw source colour key. COPY only, equal-sized native RGB
    // rectangles. An older host rejects this version before writing.
    ND2_RECT_KEYED = 0x10007,
    // DirectDraw POINT only. Source extent is in the high half of
    // width and height, destination extent in the low half. color is
    // reserved for an optional native source key. Never use for D3D.
    ND2_RECT_DD_SCALE = 0x10008, ND2_RECT_DD_SCALE_KEYED = 0x10009,
    // Compare the destination before writing, including for reflections.
    // Use a distinct version so older hosts never treat it as a source key.
    ND2_RECT_DEST_KEYED = 0x1000a, ND2_RECT_DD_SCALE_DEST = 0x1000b,
    // Both keys present. These versions require ND2DualRect.
    ND2_RECT_DUAL_KEY = 0x1000c, ND2_RECT_DD_SCALE_DUAL = 0x1000d,
    // Input FOURCC identifies a packed 4:2:2 source. The destination
    // remains RGB and bits always describes the output pixel.
    ND2_RECT_YUY2 = 0x32595559, ND2_RECT_UYVY = 0x59565955,
    ND2_RECT_COPY = 1, ND2_RECT_FILL = 2,
    ND2_RECT_POINT = 3, ND2_RECT_LINEAR = 4, ND2_RECT_PROBE = 5,
    // 9x colour only. Repeat a fill or resolved source on both private
    // banks, or copy each bank from its matching multisample source.
    ND2_RECT_REPEAT9 = 0x100, ND2_RECT_PAIR9 = 0x200,
    // Native disjoint DirectDraw copies only. Reflect the result.
    ND2_RECT_MIRROR_X = 0x400, ND2_RECT_MIRROR_Y = 0x800,
    ND2_DD_FIRST = 3 * 1024 * 1024, ND2_DD_END = 64 * 1024 * 1024
};

static inline int nd2_rect_yuv(unsigned version)
{
    return version == ND2_RECT_YUY2 || version == ND2_RECT_UYVY;
}

typedef struct {
    unsigned base, pitch, width, height, x, y;
} ND2Plane;

typedef struct {
    // For a Direct3D stretch, color contains source width in the low word and
    // source height in the high word. Plane sizes still bound each crop.
    // For keyed DirectDraw copies, color is one RGB565 or X8R8G8B8 value.
    unsigned version, size, operation, bits, width, height, color;
    ND2Plane target, source;
} ND2Rect;
_Static_assert(sizeof(ND2Rect) == 76, "NT5 rectangle request");

// The prefix carries the source key in color. Do not enlarge any
// existing command or read beyond its 76-byte prefix.
typedef struct {
    ND2Rect rect;
    unsigned dest_color;
} ND2DualRect;
_Static_assert(sizeof(ND2DualRect) == 80, "NT5 rectangle with two colour keys");

// The NT5 DirectDraw software blitter and Direct3D do not choose
// the same pixels. For an enlarged image, a tie selects the lower
// column but the higher row. For a reduction, round the step from
// the first sampled pixel. With either reflection flag, both axes
// start at the left/top edge before reversing the destination.
static inline unsigned nd2_dd_sample(unsigned pos, unsigned src, unsigned dst,
                                     int reflected, int horizontal)
{
    if (reflected) return pos * src / dst;
    if (src < dst) return ((2*pos + 1)*src - horizontal) / (2*dst);
    return src / (2*dst) + (pos*src + dst/2) / dst;
}

static inline int nd2_dual_key(unsigned version)
{
    return version == ND2_RECT_DUAL_KEY || version == ND2_RECT_DD_SCALE_DUAL;
}

#endif
