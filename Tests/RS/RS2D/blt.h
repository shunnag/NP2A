/* Submit a complete visible region to the NPDISP 0.3 host interface.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "cliplist.h"

typedef struct {
    ULONG version, size, command, flags;
    SURFOBJ *dst, *src, *mask;
    CLIPOBJ *clip;
    XLATEOBJ *xlate;
    RECTL *target;
    POINTL *source, *maskPos;
    BRUSHOBJ *brush;
    POINTL *brushPos;
    ROP4 rop;
    POINTL dstOrigin, srcOrigin;
    ULONG type, count;
    RECTL bounds, rectangles[MAX_RECTS];
} Copy;

_Static_assert(offsetof(Copy, rectangles) == 100 && sizeof(SURFOBJ) == 52, "NT5 x86 layout");

/* Kept off the NT kernel stack. This is safe across both guest CPUs
 * because the entire fill, submission and synchronous reply are locked. */
static Copy packet;

static BOOL send_gdi(Display *display, const void *q, ULONG command)
{
    __asm__ volatile("" : : : "memory");
#ifdef RS_XPDM_DDI9
    if (display->gdi_submit && command >= 0x10 && command <= 0x12) {
        _Static_assert(ND2_OUTPUT_PORT == ND2_BLIT_PORT + 4 &&
                       ND2_GDI_PORT == ND2_BLIT_PORT + 8, "GDI register order");
        ULONG port = ND2_BLIT_PORT / 4 + (command - 0x10);
        display->registers[port] = (ULONG)q;
        ULONG result = display->registers[port];
        __asm__ volatile("" : : : "memory");
        // No port on this host after a restore. Retry only an
        // ignored write, never an explicit failure.
        if (result) return result == (ND2_GDI_RESULT | ND2_OK);
        display->gdi_submit = FALSE;
    }
#endif
    display->registers[13] = (ULONG)q;
    display->registers[14] = command;
    ULONG status = display->registers[15];
    __asm__ volatile("" : : : "memory");
    return status == 1;
}

static BOOL submit(SURFOBJ *dst, SURFOBJ *src, CLIPOBJ *clip, XLATEOBJ *xlate,
                    RECTL *target, POINTL *source, BRUSHOBJ *brush, POINTL *pattern, ROP4 op)
{
    Display *display = primary;
    if (!display || !dst || dst->dhpdev != (DHPDEV)display || !target) return FALSE;
    if (dst->hsurf != display->surface || dst->pvScan0 != display->bits ||
        (display->registers[10] & 0x16) != 0x16) return FALSE;
    if (src && src->hsurf != dst->hsurf && (src->iType != STYPE_BITMAP ||
        src->iBitmapFormat != BMF_32BPP || !src->pvScan0)) return FALSE;
    if (xlate && !(xlate->flXlate & XO_TRIVIAL)) return FALSE;
    Copy *q = &packet;
    q->version = 0x10000;
    q->size = offsetof(Copy, rectangles);
    q->command = 0x10;
    q->flags = 1 | 8;
    if (src && src->hsurf == dst->hsurf) q->flags |= 2;
    q->dst = dst;
    q->src = src;
    q->mask = NULL;
    q->clip = clip;
    q->xlate = xlate;
    q->target = target;
    q->source = source;
    q->maskPos = NULL;
    q->brush = brush;
    q->brushPos = pattern;
    q->rop = op;
    q->dstOrigin = q->srcOrigin = (POINTL){0};
    q->bounds = *target;
    if (!collect_clips(clip, &q->type, &q->count, &q->bounds, q->rectangles)) return FALSE;
    if (q->type == 2 && !q->count) return TRUE;
    q->size += q->count * sizeof(RECTL);
    return send_gdi(display, q, q->command);
}

static BOOL forward(SURFOBJ *dst, SURFOBJ *src, CLIPOBJ *clip, XLATEOBJ *xlate,
                    RECTL *target, POINTL *source, BRUSHOBJ *brush, POINTL *pattern, ROP4 op)
{
    EngAcquireSemaphore(lock);
    BOOL done = submit(dst, src, clip, xlate, target, source, brush, pattern, op);
    EngReleaseSemaphore(lock);
    return done;
}

BOOL APIENTRY DrvCopyBits(SURFOBJ *dst, SURFOBJ *src, CLIPOBJ *clip, XLATEOBJ *xlate,
                          RECTL *target, POINTL *source)
{
    return forward(dst, src, clip, xlate, target, source, NULL, NULL, 0xcccc) ||
           EngCopyBits(dst, src, clip, xlate, target, source);
}

BOOL APIENTRY DrvBitBlt(SURFOBJ *dst, SURFOBJ *src, SURFOBJ *mask, CLIPOBJ *clip, XLATEOBJ *xlate,
                        RECTL *target, POINTL *source, POINTL *maskPos, BRUSHOBJ *brush,
                        POINTL *pattern, ROP4 op)
{
    return (!mask && forward(dst, src, clip, xlate, target, source, brush, pattern, op)) ||
           EngBitBlt(dst, src, mask, clip, xlate, target, source, maskPos, brush, pattern, op);
}
