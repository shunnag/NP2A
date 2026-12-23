/* Private to these two NT5 test drivers. All buffers are bounded and
 * copied by the I/O manager. A board never receives a guest pointer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "rs3d.h"

enum { VRAM = 16 * 1024 * 1024 };
_Static_assert(FB_SIZE == 3145728 && XRES == 1024 && YRES == 768, "one NT5 test mode");
#define TEST_QUERY CTL_CODE(FILE_DEVICE_VIDEO, 0x950, METHOD_BUFFERED, FILE_READ_ACCESS)
#define TEST_SCENE CTL_CODE(FILE_DEVICE_VIDEO, 0x951, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define DRAW_BACK RS3D_REQUEST(0x867)
#define READ_BACK RS3D_REQUEST(0x868)

// Do not open a production RS3D device. Require the lab-only pair.
static const GUID xpdmInterface = {
    0x39c5cccb, 0x1aad, 0x4ebe, {0x97, 0xa6, 0x21, 0xb3, 0x3c, 0x73, 0x88, 0x5f}};

typedef struct {
    ULONG width, height;
    RS3DScene scene;
} Window3D;
#define WINDOW_BYTES(n) (8u + RS3D_BYTES(n))
typedef struct {
    ULONG base, pitch;
    Window3D draw;
} Render;
#define RENDER_BYTES(n) (8u + WINDOW_BYTES(n))
_Static_assert(RENDER_BYTES(RS3D_MAX_TRIANGLES) == sizeof(Render), "wire size");

static inline int window_valid(ULONG base, ULONG width, ULONG height, ULONG pitch)
{
    return width && width <= XRES && height && height <= YRES && !((base | pitch) & 3) &&
           4 * width <= pitch && pitch <= STRIDE && base >= FB_SIZE && base <= VRAM - pitch * height;
}

#ifdef RS_XPDM_LAB
ULONG check_cards(void);
ULONG process_id(HANDLE h);
ULONG show_frame(const Render *, ULONG, UCHAR *, ULONG *);

// Only consumed by the harness. Never send video data or memory addresses.
static inline void xpdm_report(unsigned code, unsigned data)
{
    unsigned a = 0x52534432u, b = 0x32445253u;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(code), "+d"(data)::"memory");
}

enum {
    XP_QUERY = 1,
    XP_MAP,
    XP_UNMAP,
    XP_TARGET,
    XP_PITCH,
    XP_SHAPE,
    XP_SUBMIT,
    XP_TRANSFER,
    XP_VISIBLE,
    XP_REJECTED
};
#endif
