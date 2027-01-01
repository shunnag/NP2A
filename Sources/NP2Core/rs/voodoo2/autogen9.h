// Direct3D 9 implicit mip layouts. Only the top level is visible to
// DirectDraw. Both sides derive exactly the same packed tail.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "stream.h"

enum { RS8_AUTOGEN = 0x4d395352u, RS8_AUTOGEN_VERSION = 0x10000,
       RS8_AUTOGEN_PACKED = 0x10001, RS8_AUTOGEN_CHANNELS = 0x10002,
       RS8_AUTOGEN_UNORM = 0x10003, RS8_AUTOGEN_FLOAT = 0x10004, RS8_AUTOGEN_SIGNED = 0x10005 };
enum { RS8_AUTO_RGB32 = 1, RS8_AUTO_RGB16 = 2, RS8_AUTO_CHANNELS = 4, RS8_AUTO_UNORM = 8,
       RS8_AUTO_FLOAT = 16, RS8_AUTO_SIGNED = 32 };
typedef struct {
    unsigned version, size, filter, format, width, height, count;
    struct { unsigned base, pitch; } face[6];
} RS8AutoMip;
_Static_assert(sizeof(RS8AutoMip) == 76, "RS9 mip generation packet");

static inline int rs8_auto_format(unsigned format)
{
    return format == RS8_8888 || format == RS8_X8888;
}

static inline int rs8_auto_16(unsigned format)
{
    return format == RS8_565 || format == RS8_X1555 || format == RS8_1555 || format == RS8_4444;
}

// The ten narrow channel formats predate automatic generation.
// Distinguish them from the later 10- and 16-bit-per-channel UNORMs.
static inline int rs8_auto_channels(unsigned format)
{
    return format >= RS8_L8 && format <= RS8_XBGR8;
}

static inline int rs8_auto_signed(unsigned format)
{
    return (format >= RS8_V8U8 && format <= RS8_X8L8V8U8) ||
           format == RS8_Q8W8V8U8 || format == RS8_V16U16 || rs8_snorm_bytes(format);
}

static inline unsigned rs8_auto_version(unsigned format)
{
    if (rs8_auto_format(format)) return RS8_AUTOGEN_VERSION;
    if (rs8_auto_16(format)) return RS8_AUTOGEN_PACKED;
    if (rs8_auto_channels(format)) return RS8_AUTOGEN_CHANNELS;
    if (rs8_unorm_target(format)) return RS8_AUTOGEN_UNORM;
    if (rs8_float_bytes(format)) return RS8_AUTOGEN_FLOAT;
    if (rs8_auto_signed(format)) return RS8_AUTOGEN_SIGNED;
    return 0;
}

static inline int rs8_auto_enabled(unsigned formats, unsigned format)
{
    if (!(formats & RS8_AUTO_RGB32)) return 0;
    return rs8_auto_format(format) ||
           ((formats & RS8_AUTO_RGB16) && rs8_auto_16(format)) ||
           ((formats & RS8_AUTO_CHANNELS) && rs8_auto_channels(format)) ||
           ((formats & RS8_AUTO_UNORM) && rs8_unorm_target(format)) ||
           ((formats & RS8_AUTO_FLOAT) && rs8_float_bytes(format)) ||
           ((formats & RS8_AUTO_SIGNED) && rs8_auto_signed(format));
}

// Managed D3D9 textures with a complete chain can arrive as a
// multi-level system image and a single, non-lockable local surface.
// Reserve the extra bytes at DdCreateSurface, owned by the same DD
// allocation. The caller supplies only the first level. Return the
// total length, including padding between compressed or RGB levels.
static inline unsigned rs8_mip_storage(RS8Image *image, unsigned limit)
{
    unsigned w = image->width, h = image->height;
    unsigned block = rs8_block_bytes(image->format);
    unsigned step = block ? block : rs8_pixel_bytes(image->format);
    if (!step || !rs8_extent(w) || !rs8_extent(h) || image->levels != 1) return 0;
    unsigned pitch = rs8_pitch_at(image, 0), base = rs8_offset_at(image, 0);
    if (!pitch || pitch > ((unsigned)RS8_TEXTURE_PITCH << rs8_pitch_shift(image->format)) || base >= limit) return 0;
    unsigned bytes = rs8_level_bytes(image, 0);
    while (w > 1 || h > 1) {
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
        pitch = block ? ((w + 3) >> 2) * block : (w * step + 3) & ~3u;
        if (!rs8_append_level(image, base + bytes, pitch)) return 0;
        bytes += pitch * rs8_rows(image->format, h);
    }
    return rs8_image_valid(image, 0, limit) ? bytes : 0;
}
