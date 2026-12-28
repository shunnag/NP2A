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
    ND2_RECT_COPY = 1, ND2_RECT_FILL = 2,
    ND2_RECT_POINT = 3, ND2_RECT_LINEAR = 4, ND2_RECT_PROBE = 5,
    ND2_DD_FIRST = 3 * 1024 * 1024, ND2_DD_END = 64 * 1024 * 1024
};

typedef struct {
    unsigned base, pitch, width, height, x, y;
} ND2Plane;

typedef struct {
    // For a stretch, color contains source width in the low word and
    // source height in the high word. Plane sizes still bound each crop.
    unsigned version, size, operation, bits, width, height, color;
    ND2Plane target, source;
} ND2Rect;
_Static_assert(sizeof(ND2Rect) == 76, "NT5 rectangle request");

#endif
