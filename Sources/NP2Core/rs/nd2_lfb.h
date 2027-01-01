// Optional linear framebuffer writes on the RS-GPU adapter. Both the
// source window and its destinations belong to the display aperture.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include <stdint.h>

// Window clients can be larger than the desktop. Bound the Glide 3
// staging surface and the initial DDI 9 heap target by the same size.
// This does not change scanout, AA or texture limits.
enum { ND2_WINDOW_COLUMNS = 1280, ND2_WINDOW_ROWS = 1024 };

enum {
    ND2_LFB_QUERY = 0x52534c51, ND2_LFB_REPLY = 0x4c460001,
    ND2_LFB_READ_QUERY = 0x52534c52,
    ND2_LFB_RANGE_QUERY = 0x52534c43, ND2_LFB_RANGE = 0x52000000,
    ND2_LFB_READ_RGB = 0x4c460101, ND2_LFB_READ_Z = 0x4c460201,
    ND2_LFB_RAW = 0x4c460301,
    ND2_LFB_ARGB_QUERY = 0x52534c41, ND2_LFB_ARGB = 0x4c460401,
    ND2_LFB_1555 = 0x4c460501, ND2_LFB_RAW1555 = 0x4c460601,
    ND2_LFB_RAW32 = 0x4c460701, ND2_LFB_RAW_Z32 = 0x4c460801,
    ND2_LFB_WINDOW_QUERY = 0x52534c57, ND2_LFB_WINDOW32 = 0x4c460901,
    ND2_LFB_WINDOW565_QUERY = 0x52534c36, ND2_LFB_WINDOW565 = 0x4c460a01,
    ND2_LFB_H5 = 0x48450000,
    ND2_LFB_PITCH21 = 1024, ND2_LFB_AUX_ALPHA = 0x4100,
    ND2_LFB_MULT2 = 0x100, ND2_LFB_ADD2 = 0x200,
    ND2_LFB_BEGIN = 0x52534c42, ND2_LFB_END = 0x52534c45,
    ND2_FILTER_ON = 0x52534631, ND2_FILTER_OFF = 0x52534630,
    ND2_1555_QUERY = 0x52533551, ND2_1555_ON = 0x52533531, ND2_1555_OFF = 0x52533530
};

// 32-bit colour pages have independent RGB/alpha equations and a
// packed D24S8 plane. Use byte-sized selectors in the old five-word
// test/blend slot. The version distinguishes the two interpretations.
typedef struct {
    uint8_t alpha_func, alpha_ref, st_func, st_ref, st_read, st_write;
    uint8_t st_fail, st_zfail, st_pass, rgb_src, rgb_dst, rgb_op;
    uint8_t alpha_src, alpha_dst, alpha_op, stencil;
    uint32_t constant;
} ND2Lfb32;
_Static_assert(sizeof(ND2Lfb32) == 20, "ARGB LFB selectors");

// Fields are values or byte offsets, never addresses in the caller.
// Zero window means the normal memory mapping. Front colour can be at
// offset zero. An absent Z surface has zero offset and stride.
typedef struct {
    uint32_t version, window;
    // The two Glide 2.1 readback variants always use 1024 pixels per
    // row. Use the stride slot for a second aperture offset so existing
    // DLLs and saved in-progress locks keep the original wire layout.
    union { uint32_t stride; uint32_t readback; };
    uint32_t format, layout, origin;
    uint32_t width, height, color, pitch, z, z_pitch;
    uint32_t left, top, right, bottom;
    uint32_t alpha, depth, mode, compare, write_z, write_rgb;
    // 0 disables keying and 1 tests a single RGB key. A tagged upper
    // bound makes key the inclusive lower bound, with no size change.
    uint32_t chroma, key;
    union {
        struct { uint32_t test, reference, src, dst, dither; };
        ND2Lfb32 wide;
    };
    uint32_t fog, fog_color;
    uint8_t fog_table[64];
} ND2Lfb;
_Static_assert(sizeof(ND2Lfb) == 188, "NT5 LFB request layout");

// The guest's staging lock and the monitored host window expose the
// same initial bytes. Layout bits 0..1 select channels, 2 reverses
// bytes and 3 exchanges halfwords. Combined colour/Z is shuffled once.
static inline uint32_t nd2_lfb_shuffle32(uint32_t v, unsigned layout)
{
    if (layout & 4) v = __builtin_bswap32(v);
    if (layout & 8) v = (v << 16) | (v >> 16);
    return v;
}

static inline uint32_t nd2_lfb_encode32(uint16_t pixel, unsigned layout, unsigned format)
{
    unsigned r = pixel >> 11, g = (pixel >> 5) & 63, b = pixel & 31;
    if (layout & 1) { unsigned tmp = b; b = r; r = tmp; }
    unsigned rgb = ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
    unsigned a = format == 5 ? 255 : 0;
    return nd2_lfb_shuffle32(layout & 2 ? (rgb << 8) | a : rgb | (a << 24), layout);
}

static inline uint16_t nd2_lfb_swap_rb(uint16_t pixel)
{
    return (uint16_t)((pixel & 0x07e0) | (pixel << 11) | (pixel >> 11));
}

static inline uint16_t nd2_lfb_encode16(uint16_t pixel, unsigned layout, unsigned format)
{
    uint16_t v = layout & 1 ? nd2_lfb_swap_rb(pixel) : pixel;
    if (format) {
        unsigned a = format == 2;
        unsigned c = ((v >> 1) & 0x7fe0) | (v & 31);
        v = (uint16_t)(layout & 2 ? (c << 1) | a : c | (a << 15));
    }
    return layout & 4 ? __builtin_bswap16(v) : v;
}

static inline int nd2_lfb_1555(const ND2Lfb *p)
{
    return p->version == ND2_LFB_1555 || p->version == ND2_LFB_RAW1555;
}

// Convert one native A1R5G5B5 word to an application LFB word.
// Formats 1 and 4 omit alpha. The packed depth formats use the same
// conversion for the low word before byte/word shuffling.
static inline uint32_t nd2_lfb_encode1555(uint16_t pixel, unsigned layout, unsigned format)
{
    unsigned r = (pixel >> 10) & 31, g = (pixel >> 5) & 31, b = pixel & 31;
    if (layout & 1) { unsigned tmp = b; b = r; r = tmp; }
    if (format >= 4) {
        unsigned rgb = ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
        unsigned a = format == 5 && (pixel & 0x8000) ? 255 : 0;
        return nd2_lfb_shuffle32(layout & 2 ? (rgb << 8) | a : rgb | (a << 24), layout);
    }
    unsigned v = (r << 11) | ((g << 1 | g >> 4) << 5) | b;
    if (format) {
        unsigned rgb = (r << 10) | (g << 5) | b;
        unsigned a = format == 2 ? pixel >> 15 : 0;
        v = layout & 2 ? (rgb << 1) | a : rgb | (a << 15);
    }
    return layout & 4 ? __builtin_bswap16((uint16_t)v) : v;
}

static inline unsigned nd2_lfb_size(unsigned format)
{
    return format <= 2 || format == 15 ? 2 :
           format == 4 || format == 5 || (format >= 12 && format <= 14) ? 4 : 0;
}

static inline unsigned nd2_lfb_stride(const ND2Lfb *p)
{
    return p->version == ND2_LFB_READ_RGB || p->version == ND2_LFB_READ_Z ?
           ND2_LFB_PITCH21 * nd2_lfb_size(p->format) : p->stride;
}

static inline int nd2_lfb_span(uint32_t base, uint32_t pitch, unsigned line, unsigned rows)
{
    return !((base | pitch) & 3) && pitch >= line && pitch <= 4096 &&
           base <= 64u * 1024 * 1024 - rows * pitch;
}

#if defined(RS_XPDM_GUEST) && !defined(RS_XPDM_DDI9)
#define nd2_lfb_texture(b, p, w, h, end) ((void)(end), nd2_lfb_span(b, p, w, h))
#else
// Only unbound lock textures can occupy the upper DirectDraw heap.
// A single allocation cannot straddle the boundary between heaps.
static inline int nd2_lfb_texture(uint32_t base, uint32_t pitch, unsigned line, unsigned rows,
                                  unsigned texture_end)
{
    const unsigned split = 64u * 1024 * 1024;
    if (base < split) return nd2_lfb_span(base, pitch, line, rows);
    return texture_end == 192u * 1024 * 1024 && base <= texture_end &&
           !((base | pitch) & 3) && pitch >= line && pitch <= 4096 && pitch * rows <= texture_end - base;
}
#endif

static inline int nd2_lfb_blend(unsigned f)
{
    return f <= 7 || f == 15;
}

static inline int nd2_lfb_alpha(const ND2Lfb *p)
{
    return (p->mode & ~3u) == ND2_LFB_AUX_ALPHA;
}

// The top bytes hold alpha or a wire tag and never affect the test.
static inline int nd2_rgb_in_range(uint32_t rgb, uint32_t low, uint32_t high)
{
    for (unsigned i = 0; i < 24; i += 8) {
        unsigned v = (rgb >> i) & 255;
        if (v < ((low >> i) & 255) || v > ((high >> i) & 255)) return 0;
    }
    return 1;
}

// Use the same checks at bind and when restoring an in-progress lock.
// All additions below are bounded by the span tests and the mode.
static inline int nd2_lfb_valid(const ND2Lfb *p, unsigned width, unsigned height, unsigned scan,
                                int argb1555, unsigned texture_end)
{
    enum { HEAP = 3 * 1024 * 1024 };
    unsigned bytes = nd2_lfb_size(p->format);
#if defined(RS_XPDM_GUEST) && !defined(RS_XPDM_DDI9)
    // DDI 8 never binds a window texture. Only the full-screen
    // reply, raw and readback packet versions below are accepted.
    int window = 0;
#else
    int window = p->version == ND2_LFB_WINDOW565;
#endif
    if (window) {
        // Scanout remains on the desktop. Colour and D16 are locked
        // independently, so a depth-only write has no colour offset.
        if (argb1555 || scan || !width || width > 1024 || !height || height > 768 ||
            (p->format != 15 && p->color < HEAP)) return 0;
        width = p->width;
        height = p->height;
    }
    int pair_swap = bytes == 2 && (!!(p->layout & 4) != !!(p->layout & 8));
    // Version 1555 keeps depth in the auxiliary plane. The two
    // independent alpha blend selectors occupy dither bits 2..3.
    if (argb1555 && (p->mode > 4 || p->dither > 15)) return 0;
    if (!bytes || p->layout > 15 || p->origin > 1 ||
        !width || width > 1024 || ((width & 1) && (!window || pair_swap)) || !height || height > 768 ||
        p->width != width || p->height != height || p->left > width || p->right > width ||
        p->top > height || p->bottom > height || p->alpha > 255 || p->depth > 65535 ||
        (p->mode > 4 && (!nd2_lfb_alpha(p) || p->compare != 7)) ||
        p->compare > 7 || p->write_z > 1 || p->write_rgb > 1 ||
        (p->chroma > 1 && ((p->chroma & 0xff000000u) != ND2_LFB_RANGE ||
                           !nd2_rgb_in_range(p->key, p->key, p->chroma))) ||
        p->key > 0xffffff || p->test > 7 || p->reference > 255 ||
        !nd2_lfb_blend(p->src) || !nd2_lfb_blend(p->dst) ||
        (argb1555 ? (p->dither & 3) : p->dither) > 2 ||
        (p->fog & ~(ND2_LFB_MULT2 | ND2_LFB_ADD2)) > 4 ||
        (p->fog && !(p->fog & 255)) || p->fog_color > 0xffffff) return 0;
    unsigned stride = nd2_lfb_stride(p);
    if (!nd2_lfb_texture(p->window, stride, width * bytes, height, texture_end) || p->window < HEAP ||
        (!window && !nd2_lfb_span(scan, width * 2, width * 2, height))) return 0;
    unsigned end = p->window + stride * height, visible = window ? HEAP : scan + width * 2 * height;
    if (p->window < visible && end > scan) return 0;
    if (p->format == 15) {
        if (p->color || p->pitch || p->write_rgb || !p->z) return 0;
    } else if (!nd2_lfb_span(p->color, p->pitch, width * 2, height) ||
               (p->color < HEAP && (p->color || p->pitch != width * 2))) return 0;
    unsigned rgb = p->color + p->pitch * height;
    if ((p->color < end && rgb > p->window) ||
        (p->color < visible && rgb > scan && (p->color != scan || rgb != visible))) return 0;
    if (!p->z) {
        if (p->z_pitch || p->mode || p->write_z || p->format >= 12) return 0;
    } else if (p->z < HEAP || !nd2_lfb_span(p->z, p->z_pitch, width * 2, height)) return 0;
    unsigned z_end = p->z + p->z_pitch * height;
    if ((p->z < end && z_end > p->window) || (p->z < visible && z_end > scan) ||
        (p->z < rgb && z_end > p->color)) return 0;
    if (window || p->version == (argb1555 ? ND2_LFB_1555 : ND2_LFB_REPLY)) return 1;
    if (p->version == (argb1555 ? ND2_LFB_RAW1555 : ND2_LFB_RAW))
        return !p->left && !p->top && p->right == width && p->bottom == height &&
               !p->mode && !p->chroma && !p->fog && !p->dst && !p->dither && p->test == 7 && p->src == 4 &&
               p->write_rgb == (p->format != 15) && p->write_z == (p->format >= 12);
    if (argb1555) return 0; // Paired readback is a Glide 2.1 RGB565 operation.
    if (p->version == ND2_LFB_READ_RGB) {
        if (!p->pitch) return 0;
    } else if (p->version != ND2_LFB_READ_Z || !p->z) return 0;
    unsigned r = p->readback, pitch = ND2_LFB_PITCH21 * 2;
    if (r < HEAP || !nd2_lfb_texture(r, pitch, width * 2, height, texture_end)) return 0;
    unsigned limit = r + pitch * height;
    return (r >= end || limit <= p->window) && (r >= visible || limit <= scan) &&
           (r >= rgb || limit <= p->color) && (r >= z_end || limit <= p->z);
}

// The fallback mapping in the Glide DLL and the host aperture must
// expose identical bytes before the first store.
static inline uint32_t nd2_lfb_encode_argb(uint32_t pixel, unsigned layout, unsigned format)
{
    if (format >= 4) {
        uint32_t v = pixel;
        if (layout & 1) v = (v & 0xff00ff00u) | ((v & 255) << 16) | ((v >> 16) & 255);
        if (format == 4) v &= 0xffffff;
        if (layout & 2) v = (v << 8) | (v >> 24);
        return nd2_lfb_shuffle32(v, layout);
    }
    if (format == 2 && !(pixel & 0x80000000u)) format = 1;
    uint16_t c = (uint16_t)(((pixel >> 8) & 0xf800u) | ((pixel >> 5) & 0x7e0u) | ((pixel >> 3) & 31));
    return nd2_lfb_encode16(c, layout, format);
}

// Formats 12..14 share one 32-bit swizzle. Preserve the full precision
// of the other plane when only half the packed value changes.
static inline uint32_t nd2_lfb_encode_pair(uint32_t c, uint32_t z, unsigned layout, unsigned format)
{
    uint32_t rgb = nd2_lfb_encode_argb(c, layout & 3, format - 12);
    return nd2_lfb_shuffle32((z & 0xffff0000u) | rgb, layout);
}

static inline int nd2_lfb_pair_rgb_changed(uint32_t c, uint32_t v, unsigned layout, unsigned format)
{
    unsigned mask = format == 13 ? (layout & 2 ? 0xfffe : 0x7fff) : 0xffff;
    return !!((nd2_lfb_encode_argb(c, layout & 3, format - 12) ^ v) & mask);
}

static inline unsigned nd2_lfb_size32(unsigned format)
{
    return format == 8 ? 4 : nd2_lfb_size(format);
}

static inline int nd2_lfb_rgb_factor(unsigned f)
{
    return f <= 9 || f == 15;
}

// Narrow H5 locks use the existing low four bits for the dither
// pattern and A1 factors. Bits 4..5 and 6..7 select the RGB and alpha
// equations. Keep the ordinary lock validator unchanged for older DDIs.
static inline int nd2_lfb_valid_h5(const ND2Lfb *p, unsigned width, unsigned height, unsigned scan,
                                   int argb1555, unsigned texture_end, int equations)
{
    if (!equations || (p->dither & ~255u) != ND2_LFB_H5)
        return nd2_lfb_valid(p, width, height, scan, argb1555, texture_end);
    if (p->version != (argb1555 ? ND2_LFB_1555 : ND2_LFB_REPLY) ||
        !nd2_lfb_rgb_factor(p->src) || !nd2_lfb_rgb_factor(p->dst) ||
        ((p->dither >> 4) & 3) == 3 || ((p->dither >> 6) & 3) == 3) return 0;
    // Check the common layout and pipeline fields without modifying the
    // actual selectors used by the store or retained across a snapshot.
    ND2Lfb base = *p;
    base.dither &= 15u;
    base.src = 4;
    base.dst = 0;
    return nd2_lfb_valid(&base, width, height, scan, argb1555, texture_end);
}

static inline int nd2_lfb_alpha_factor(unsigned f)
{
    return f <= 7 && f != 2 && f != 6;
}

// The source window is always private. AUX formats use color1 and
// zaColor and can still paint on the selected colour page. The
// colour surface may coincide with scanout but may not straddle it.
static inline int nd2_lfb_valid32(const ND2Lfb *p, unsigned width, unsigned height, unsigned scan,
                                  unsigned texture_end)
{
    enum { HEAP = 3 * 1024 * 1024 };
    const ND2Lfb32 *a = &p->wide;
    unsigned bytes = nd2_lfb_size32(p->format);
    int window = p->version == ND2_LFB_WINDOW32;
    // On a desktop the lock can only address an independent colour
    // allocation. Reserve the whole primary, including its unused tail.
    if (window) {
        if (scan || p->color < HEAP || width > 1024 || height > 768 || !width || !height) return 0;
        width = p->width;
        height = p->height;
    }
    if (p->version == ND2_LFB_RAW32 || p->version == ND2_LFB_RAW_Z32) {
        // Preserve the colour-only contract for older clients and
        // snapshots. Both raw modes bypass the fragment pipeline.
        if (p->version == ND2_LFB_RAW32) {
            if (p->format > 5 || p->write_rgb != 15 || p->write_z) return 0;
        } else {
            int pair = p->format >= 12 && p->format <= 14;
            if ((!pair && p->format != 8 && p->format != 15) ||
                p->write_rgb != (pair ? 15u : 0u) || p->write_z != 1) return 0;
        }
        if (p->left || p->top || p->right != width || p->bottom != height || p->mode ||
            p->chroma || p->fog || p->dither || a->stencil || a->alpha_func != 7 ||
            a->rgb_src != 4 || a->alpha_src != 4 || a->rgb_dst || a->alpha_dst ||
            a->rgb_op || a->alpha_op) return 0;
    } else if (!window && p->version != ND2_LFB_ARGB) return 0;
    int pair_swap = bytes == 2 && (!!(p->layout & 4) != !!(p->layout & 8));
    if (!bytes || p->layout > 15 || p->origin > 1 ||
        !width || width > 1024 || ((width & 1) && (!window || pair_swap)) ||
        !height || height > (window ? ND2_WINDOW_ROWS : 768) ||
        p->width != width || p->height != height || p->left > width || p->right > width ||
        p->top > height || p->bottom > height || p->alpha > 255 || p->depth > 0xffffff ||
        p->mode > 4 || p->compare > 7 || p->write_z > 1 || p->write_rgb > 15 ||
        (p->chroma > 1 && ((p->chroma & 0xff000000u) != ND2_LFB_RANGE ||
                           !nd2_rgb_in_range(p->key, p->key, p->chroma))) ||
        p->key > 0xffffff || a->alpha_func > 7 || a->stencil > 1 ||
        (a->st_func | a->st_fail | a->st_zfail | a->st_pass) > 7 ||
        !nd2_lfb_rgb_factor(a->rgb_src) || !nd2_lfb_rgb_factor(a->rgb_dst) ||
        !nd2_lfb_alpha_factor(a->alpha_src) || !nd2_lfb_alpha_factor(a->alpha_dst) ||
        a->rgb_op > 2 || a->alpha_op > 2 ||
        (p->fog & ~(ND2_LFB_MULT2 | ND2_LFB_ADD2)) > 4 ||
        (p->fog && !(p->fog & 255)) || p->fog_color > 0xffffff) return 0;
    unsigned row = width * 4;
    if (p->window < HEAP || !nd2_lfb_texture(p->window, p->stride, width * bytes, height, texture_end) ||
        !nd2_lfb_span(scan, row, row, height) || (scan && scan < HEAP) ||
        !nd2_lfb_span(p->color, p->pitch, row, height) ||
        (p->color < HEAP && (p->color || p->pitch != row))) return 0;
    unsigned end = p->window + p->stride * height;
    unsigned visible = window ? HEAP : scan + row * height;
    unsigned rgb = p->color + p->pitch * height;
    if ((p->window < visible && end > scan) || (p->window < rgb && end > p->color) ||
        (p->color < visible && rgb > scan && (p->color != scan || rgb != visible))) return 0;
    if (!p->z)
        return !p->z_pitch && !p->mode && !p->write_z && !a->stencil &&
               p->format != 8 && p->format < 12;
    if (p->z < HEAP || !nd2_lfb_span(p->z, p->z_pitch, row, height)) return 0;
    unsigned z_end = p->z + p->z_pitch * height;
    return (p->z >= end || z_end <= p->window) && (p->z >= visible || z_end <= scan) &&
           (p->z >= rgb || z_end <= p->color);
}
