/* NPDISP GDI command. Complete clip lists live off the NT kernel stack.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#ifndef RS2D_GDI_H
#define RS2D_GDI_H
typedef struct {
    ULONG version, size, command, operation, surfaces;
    POINTL dstOrigin, srcOrigin;
    ULONG type, count, offset;
    RECTL bounds;
    ULONG arg[12], value[8], extra, glyphs, stride;
    RECTL rectangles[MAX_RECTS];
} GdiPacket;

_Static_assert(offsetof(GdiPacket, rectangles) == 156 && offsetof(GdiPacket, arg) == 64 &&
               offsetof(GdiPacket, value) == 112, "NT5 x86 GDI layout");
#endif
