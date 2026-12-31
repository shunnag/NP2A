/* Private copy operation for NP2A-RS NPDISP and Voodoo2. The
 * miniport supplies an offset into its heap, never a user pointer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
enum {
    XPDM_BYTES = 64 * 1024 * 1024, XPDM_HEAP = 3 * 1024 * 1024,
    XPDM_COPY = 0x32565352u, XPDM_Z = 0x5a565352u, XPDM_565 = 0x46565352u,
    XPDM_XRGB = 0x58565352u, XPDM_VERSION = 0x10000,
    // Only valid for an integrated target with a packed depth/stencil
    // surface or its Z readback. The original protocol always uses D16.
    XPDM_VERSION_D24S8 = 0x10001,
    // Explicit whole-page RGB565 access on the integrated device.
    // Valid only with BIND / STORE. Z always stays offscreen.
    XPDM_VERSION_FRONT565 = 0x10002,
    XPDM_VERSION_AA = 0x10003, XPDM_VERSION_AA_D24S8 = 0x10004,
    // Whole 32-bit scan page, optionally with a separate depth plane.
    XPDM_VERSION_FRONT8888 = 0x10005, XPDM_VERSION_FRONT8888_D24S8 = 0x10006,
    // Full-size 16-bit colour with optional D16, or ARGB8888 with optional
    // D24S8. COLOR and AUX refer to earlier stores by this context.
    XPDM_VERSION_SS2 = 0x10010, XPDM_VERSION_SS2A1 = 0x10018, XPDM_VERSION_SS2A8 = 0x10020,
    XPDM_VERSION_SS4 = 0x10030, XPDM_VERSION_SS4A1 = 0x10038, XPDM_VERSION_SS4A8 = 0x10040,
    XPDM_VERSION_SS8 = 0x10048, XPDM_VERSION_SS8A1 = 0x10050, XPDM_VERSION_SS8A8 = 0x10058,
    // Low bits are common to all the lockable Glide layouts.
    XPDM_SS2_FRONT = 1, XPDM_SS2_COLOR = 2, XPDM_SS2_AUX = 4
};
typedef struct {
    unsigned version, size, code, cards, base, pitch, width, height;
} CopyRequest;
_Static_assert(sizeof(CopyRequest) == 32, "NT5 transfer layout");

// Flush the current render target into display memory or restore a
// validated pair. Only explicit FRONT transfers may write the scan page.
enum { XPDM_BIND = 0x42565352u, XPDM_STORE = 0x53565352u };
typedef struct {
    unsigned version, size, code, format;
    unsigned base, pitch, depth, z_pitch, width, height;
} XpdmTarget;
_Static_assert(sizeof(XpdmTarget) == 40, "NT5 render target layout");

// Keep the published DDI8 guest's validators and code generation intact.
// Only DDI9 and the host can negotiate taller render targets.
#if !defined(RS_XPDM_GUEST) || defined(RS_XPDM_DDI9)
#define XPDM_VARIABLE_ROWS 1
#endif

// A 2048 limit is negotiated only for off-screen, non-AA DDI 9
// surfaces. The scanout and older packets keep the 1024 limit.
#ifdef XPDM_VARIABLE_ROWS
static inline unsigned xpdm_columns(unsigned rows)
{
    return rows == 2048 ? 2048 : 1024;
}
#else
#define xpdm_columns(rows) 1024
#endif

// A floating colour surface stays in the local video heap. Only Z is
// exchanged with the display planes. Validate its full extent first,
// including the stride of the last row and any unused components.
#ifdef XPDM_VARIABLE_ROWS
static inline int xpdm_float_rows(unsigned base, unsigned pitch, unsigned w, unsigned h,
                                  unsigned bytes, unsigned rows)
#else
#define xpdm_float_rows(b, p, w, h, n, rows) xpdm_float_surface(b, p, w, h, n)
static inline int xpdm_float_surface(unsigned base, unsigned pitch, unsigned w, unsigned h,
                                     unsigned bytes)
#endif
{
#ifndef XPDM_VARIABLE_ROWS
    const unsigned rows = 768;
#endif
    return (bytes == 2 || bytes == 4 || bytes == 8 || bytes == 16) &&
           w && w <= xpdm_columns(rows) && h && h <= rows && rows <= xpdm_columns(rows) &&
           base >= XPDM_HEAP && base <= XPDM_BYTES &&
           !((base | pitch) & 3) && pitch >= w * bytes && pitch <= xpdm_columns(rows) * bytes &&
           pitch * h <= XPDM_BYTES - base;
}

#ifdef XPDM_VARIABLE_ROWS
static inline int xpdm_float_surface(unsigned base, unsigned pitch, unsigned w, unsigned h,
                                     unsigned bytes)
{
    return xpdm_float_rows(base, pitch, w, h, bytes, 768);
}
#endif

// The scan page still has one pixel per location. The hidden colour
// samples remain in their allocation when the two scan pages exchange
// addresses. Depth samples begin at target.depth, with z_rows per plane.
typedef struct {
    XpdmTarget target;
    unsigned samples, color, z_rows, present;
} XpdmSamples;
_Static_assert(sizeof(XpdmSamples) == 56, "NT5 multisample layout");

// DDSCAPS3 type in bits 0..4, quality in 5..7. D3D9 exposes the
// same pair of patterns as NONMASKABLE qualities zero and one.
static inline unsigned xpdm_sample_count(unsigned type)
{
#if !defined(RS_XPDM_GUEST) || defined(RS_XPDM_DDI9)
    if (type == 9) return 9; // A numbered scheme only, quality zero.
#endif
    if (type == 2 || type == 4) return type;
    return type == 1 ? 2 : type == 0x21 ? 4 : 0;
}

// Resolved colour is a separate allocation. At 9x each of the
// three public sample planes also addresses two private copies.
static inline unsigned xpdm_sample_planes(unsigned n)
{
#if !defined(RS_XPDM_GUEST) || defined(RS_XPDM_DDI9)
    if (n == 9) return 3;
#endif
    return n;
}

static inline int xpdm_target_op(unsigned op)
{
    return op == XPDM_BIND || op == XPDM_STORE;
}

static inline int xpdm_copy_op(unsigned op)
{
    return op == XPDM_COPY || op == XPDM_Z || op == XPDM_565 || op == XPDM_XRGB;
}

// The initial GDI page can be a back buffer only when the other page
// is being scanned out. Neither the colour nor Z copy may touch the
// visible page. Check only after validating the dimensions and pitches.
static inline int xpdm_hidden(unsigned code, unsigned base, unsigned pitch, unsigned w, unsigned h,
                              unsigned screen_w, unsigned screen_h, unsigned scan, unsigned pixel_bytes)
{
    if (code != XPDM_Z && (pixel_bytes == 2 ? code != XPDM_565 :
                           code != XPDM_COPY && code != XPDM_XRGB)) return 0;
    if (base < XPDM_HEAP &&
        (code == XPDM_Z || base || w != screen_w || h != screen_h || pitch != w * pixel_bytes))
        return 0;
    return base + pitch * h <= scan || base >= scan + screen_w * screen_h * pixel_bytes;
}
