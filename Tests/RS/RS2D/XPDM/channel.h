/* Private to these two NT5 test drivers. All buffers are bounded and
 * copied by the I/O manager. A board never receives a guest pointer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "rs3d.h"

#include "xpdm.h"
#ifdef XPDM_VARIABLE_ROWS
#include "nd2_lfb.h"
#endif
#include "stream.h"
#if defined(RS_XPDM_LAB) && !defined(RS_XPDM_DX8)
enum { VRAM = 16 * 1024 * 1024 };
#elif defined(RS_XPDM_LAB) && !defined(RS_XPDM_GPU)
enum { VRAM = 32 * 1024 * 1024 };
#else
enum { VRAM = XPDM_BYTES };
#endif
#ifndef RS_XPDM_DDI9
#define texture_end9() VRAM
#define display_bytes(p) VRAM
#endif
_Static_assert(FB_SIZE == 3145728 && XRES == 1024 && YRES == 768, "fixed NT5 primary reservation");
#define TEST_QUERY CTL_CODE(FILE_DEVICE_VIDEO, 0x950, METHOD_BUFFERED, FILE_READ_ACCESS)
#define TEST_BEGIN8 CTL_CODE(FILE_DEVICE_VIDEO, 0x953, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define TEST_END CTL_CODE(FILE_DEVICE_VIDEO, 0x952, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define TEST_SCENE CTL_CODE(FILE_DEVICE_VIDEO, 0x951, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define DRAW_BACK RS3D_REQUEST(0x870)
#define READ_BACK RS3D_REQUEST(0x871)
#define READ_DEPTH RS3D_REQUEST(0x872)
#define DRAW_TEX RS3D_REQUEST(0x873)

// Do not open a production RS3D device. Require the lab-only pair.
static const GUID xpdmInterface = {
    0x39c5cccb, 0x1aad, 0x4ebe, {0x97, 0xa6, 0x21, 0xb3, 0x3c, 0x73, 0x88, 0x5f}};

// Packet 3 order for packed diffuse colour, Z, reciprocal W and S/T.
// The shared WDM demo keeps its smaller, unlit texture interface.
typedef struct {
    ULONG x, y, color, z, rw, s, t;
} LitVertex;
typedef struct {
    ULONG background, triangles;
    LitVertex v[3 * RS3D_MAX_TRIANGLES];
} LitScene;

typedef struct {
    ULONG width, height, zFunc, clearZ, modulate;
    union {
        RS3DScene scene;
        RS3DTexScene mapped;
        LitScene lit;
    };
} Window3D;
#define WINDOW_HEADER 20u
#define WINDOW_BYTES(n) (WINDOW_HEADER + RS3D_BYTES(n))
#define MAPPED_BYTES(n) (WINDOW_HEADER + RS3D_TEX_BYTES(n))
#define LIT_BYTES(n) (WINDOW_HEADER + 2 * sizeof(ULONG) + 3 * (n) * sizeof(LitVertex))
static inline int valid_depth(const Window3D *draw)
{
    return draw->zFunc >= 1 && draw->zFunc <= 8 && draw->clearZ <= 65535;
}
typedef struct {
    ULONG base, pitch, depth, zPitch, image, rgb565;
    Window3D draw;
} Render;
#define RENDER_HEADER 24u
_Static_assert(RENDER_HEADER + LIT_BYTES(RS3D_MAX_TRIANGLES) == sizeof(Render), "wire size");

static inline ULONG render_bytes(const Render *q)
{
    ULONG n = q->draw.scene.triangles;
    if (n > RS3D_MAX_TRIANGLES || q->draw.modulate > 1 || (q->draw.modulate && !q->image)) return 0;
    if (q->draw.modulate) return RENDER_HEADER + LIT_BYTES(n);
    return RENDER_HEADER + (q->image ? MAPPED_BYTES(n) : WINDOW_BYTES(n));
}

#ifdef XPDM_VARIABLE_ROWS
static inline int heap_rows_valid(ULONG base, ULONG width, ULONG height, ULONG pitch, ULONG bytes, ULONG rows)
#else
#define heap_rows_valid(b, w, h, p, n, rows) heap_valid(b, w, h, p, n)
static inline int heap_valid(ULONG base, ULONG width, ULONG height, ULONG pitch, ULONG bytes)
#endif
{
#ifndef XPDM_VARIABLE_ROWS
    const ULONG rows = YRES;
#endif
    return width && width <= xpdm_columns(rows) && height && height <= rows && rows <= xpdm_columns(rows) &&
           !((base | pitch) & 3) && (bytes == 2 || bytes == 4) && bytes * width <= pitch &&
           pitch <= 4 * xpdm_columns(rows) && base >= FB_SIZE && base <= VRAM - pitch * height;
}

#ifdef XPDM_VARIABLE_ROWS
static inline int heap_valid(ULONG base, ULONG width, ULONG height, ULONG pitch, ULONG bytes)
{
    return heap_rows_valid(base, width, height, pitch, bytes, YRES);
}
#endif

static inline int window_valid(ULONG base, ULONG width, ULONG height, ULONG pitch)
{
    return heap_valid(base, width, height, pitch, 4);
}

// If a 16-bit depth buffer is attached, its rows must be wholly
// separate from the colour surface and the Windows desktop.
#ifdef XPDM_VARIABLE_ROWS
static inline int targets_rows_valid(ULONG base, ULONG width, ULONG height, ULONG pitch, ULONG depth,
                                     ULONG zPitch, ULONG rgb565, ULONG rows)
#else
#define targets_rows_valid(b, w, h, p, d, z, n, rows) targets_valid(b, w, h, p, d, z, n)
static inline int targets_valid(ULONG base, ULONG width, ULONG height, ULONG pitch, ULONG depth, ULONG zPitch,
                                ULONG rgb565)
#endif
{
    // A flipped chain may reuse byte zero for one complete back
    // buffer. The miniport and scanout validate the live page.
    if (rgb565 > 1) return 0;
    ULONG bytes = rgb565 ? 2 : 4;
    if (base ? !heap_rows_valid(base, width, height, pitch, bytes, rows)
             : (!width || width > XRES || !height || height > YRES || pitch != width * bytes || (pitch & 3)))
        return 0;
    if (!depth) return !zPitch;
    if (depth < FB_SIZE || ((depth | zPitch) & 3) || zPitch < width * 2 || zPitch > 4 * xpdm_columns(rows) ||
        depth > VRAM - zPitch * height)
        return 0;
    return depth >= base + pitch * height || depth + zPitch * height <= base;
}

#ifdef XPDM_VARIABLE_ROWS
static inline int targets_valid(ULONG base, ULONG width, ULONG height, ULONG pitch, ULONG depth, ULONG zPitch,
                                ULONG rgb565)
{
    return targets_rows_valid(base, width, height, pitch, depth, zPitch, rgb565, YRES);
}
#endif

#ifdef XPDM_VARIABLE_ROWS
// The initial back buffer of a windowed device may exceed the desktop.
// Only independent, non-MSAA XRGB heap surfaces opt in. Keep byte zero,
// flip chains and the older ABI at the original 1024 by 768 limit.
static inline ULONG context_rows9(ULONG w, ULONG h, ULONG base, ULONG rgb565, ULONG chain, ULONG samples,
                                 ULONG large)
{
    if ((w > XRES || h > YRES) && w <= ND2_WINDOW_COLUMNS && h <= ND2_WINDOW_ROWS &&
        base >= FB_SIZE && !rgb565 && !chain && !samples && large) return 2048;
    return YRES;
}
#endif

// A level-zero RGB565 texture in the local video heap has one
// canonical pitch. It must not intersect either destination.
static inline int image_valid(const Render *q, ULONG base)
{
    if (base < FB_SIZE || (base & 3) || base > VRAM - sizeof(RS3DTexture) ||
        !targets_valid(q->base, q->draw.width, q->draw.height, q->pitch, q->depth, q->zPitch, q->rgb565))
        return 0;
    ULONG end = base + sizeof(RS3DTexture);
    return (base >= q->base + q->draw.height * q->pitch || end <= q->base) &&
           (!q->depth || base >= q->depth + q->draw.height * q->zPitch || end <= q->depth);
}

#ifdef RS_XPDM_LAB
// Owned by one display miniport instance. Never passed to a user process.
typedef struct {
    HANDLE handle[2];
    ULONG count;
    RS3DMode mode;
} Pair;
ULONG check_cards(const Pair *);
ULONG begin_cards(Pair *, ULONG w, ULONG h);
ULONG process_id(HANDLE h);
ULONG show_frame(Pair *, const Render *, ULONG, UCHAR *, ULONG *);
void finish_cards(Pair *);

// Only consumed by the harness. Never send video data or memory addresses.
static inline void xpdm_report(unsigned code, unsigned data)
{
#ifdef RS_XPDM_GUEST
    (void)code;
    (void)data;
#else
    unsigned a = 0x52534432u, b = 0x32445253u;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(code), "+d"(data)::"memory");
#endif
}

enum {
    XP_QUERY = 1,
    XP_MAP,
    XP_UNMAP,
    XP_DEPTH,
    XP_PITCH,
    XP_SHAPE,
    XP_SUBMIT,
    XP_TRANSFER,
    XP_VISIBLE,
    XP_REJECTED,
    XP_ZPITCH,
    XP_ZTRANSFER,
    XP_INDEXED,
    XP_TEXTURE,
    XP_PRESENT,
    XP_RECT,
    XP_BEGIN,
    XP_END
};
#endif
