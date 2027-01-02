/* RS-GPU DDI 9. Submit only operations understood by the NPDISP host.
 * Fall back to GDI after releasing the semaphore, including on a declined
 * host request. Do not split an operation across the two paths.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "gdi.h"

enum { FX_STRETCH = 2, FX_STRETCH_ROP = 3, FX_LINE = 4, FX_TRANSPARENT = 6,
       FX_ALPHA = 7, FX_GRADIENT = 8 };
_Static_assert(sizeof(TRIVERTEX) == 16 && sizeof(GRADIENT_RECT) == 8 &&
               sizeof(BLENDFUNCTION) == 4 && offsetof(BLENDOBJ, BlendFunction) == 0,
               "NT5 GDI effects layout");

typedef struct {
    ULONG operation, required;
    void *arg[8];
    ULONG value[6];
} Effect;

/* Text packets have different reserved fields. Keep their storage separate. */
static GdiPacket effectRun;

static BOOL submit_effect(SURFOBJ *dst, SURFOBJ *src, CLIPOBJ *clip, const Effect *fx, XLATEOBJ *table)
{
    Display *display = primary;
    if (!display || !dst || dst->dhpdev != (DHPDEV)display ||
        dst->hsurf != display->surface || dst->pvScan0 != display->bits ||
        (display->registers[10] & fx->required) != fx->required) return FALSE;
    if (fx->operation == FX_LINE && fx->value[4] != 0x0d0d &&
        !nd2_features9(display->registers[ND2_GPU_FEATURES9 / 4], ND2_GDI_LINE_MIX))
        return FALSE;
    GdiPacket *q = &effectRun;
    q->surfaces = table ? 1 : (1 | 8);
    if (src) {
        if (src->hsurf == dst->hsurf) {
            if (table || src->pvScan0 != dst->pvScan0) return FALSE;
            q->surfaces |= 2;
        } else if (src->iType != STYPE_BITMAP ||
                   (table ? (src->iBitmapFormat < BMF_1BPP || src->iBitmapFormat > BMF_8BPP)
                          : (src->iBitmapFormat != BMF_32BPP)) ||
                   !src->pvScan0) return FALSE;
    }
    if (!collect_clips(clip, &q->type, &q->count, &q->bounds, q->rectangles)) return FALSE;
    if (q->type == 2 && !q->count) return TRUE;
    q->version = 0x10000;
    q->offset = offsetof(GdiPacket, rectangles);
    q->size = q->offset + q->count * sizeof(RECTL);
    q->command = 0x12;
    q->operation = fx->operation;
    q->arg[0] = (ULONG)(ULONG_PTR)dst;
    for (ULONG i = 1; i < 8; i++) q->arg[i] = (ULONG)(ULONG_PTR)fx->arg[i];
    if (table) q->arg[3] = (ULONG)(ULONG_PTR)table;
    for (ULONG i = 0; i < 6; i++) q->value[i] = fx->value[i];
    return send_gdi(display, q, q->command);
}

static BOOL forward_effect(SURFOBJ *dst, SURFOBJ *src, CLIPOBJ *clip, XLATEOBJ *xlate, const Effect *fx)
{
    XLATEOBJ *table = NULL;
    if (xlate && !(xlate->flXlate & XO_TRIVIAL)) {
        if ((fx->operation != FX_STRETCH && fx->operation != FX_STRETCH_ROP) ||
            xlate->flXlate != XO_TABLE || !xlate->pulXlate || !src) return FALSE;
        table = xlate;
    }
    EngAcquireSemaphore(lock);
    BOOL done = submit_effect(dst, src, clip, fx, table);
    EngReleaseSemaphore(lock);
    return done;
}

/* Modes 1 and 2 combine pixels on reduction. Compare unsigned extents
 * only after checking the signed endpoint order. */
static BOOL replicate(RECTL *dst, RECTL *src, ULONG mode)
{
    if (mode == COLORONCOLOR) return TRUE;
    return (mode == BLACKONWHITE || mode == WHITEONBLACK) &&
           dst->right > dst->left && dst->bottom > dst->top &&
           src->right > src->left && src->bottom > src->top &&
           (ULONG)dst->right - (ULONG)dst->left >= (ULONG)src->right - (ULONG)src->left &&
           (ULONG)dst->bottom - (ULONG)dst->top >= (ULONG)src->bottom - (ULONG)src->top;
}

BOOL APIENTRY DrvStretchBlt(SURFOBJ *dst, SURFOBJ *src, SURFOBJ *mask, CLIPOBJ *clip,
                            XLATEOBJ *xlate, COLORADJUSTMENT *adjust, POINTL *origin,
                            RECTL *target, RECTL *source, POINTL *maskPos, ULONG mode)
{
    Effect fx = {FX_STRETCH, 0x86, {[1]=src, [6]=target, [7]=source}, {mode}};
    return (src && target && source && !mask && !adjust && replicate(target, source, mode) &&
            forward_effect(dst, src, clip, xlate, &fx)) ||
           EngStretchBlt(dst, src, mask, clip, xlate, adjust, origin, target, source, maskPos, mode);
}

BOOL APIENTRY DrvStretchBltROP(SURFOBJ *dst, SURFOBJ *src, SURFOBJ *mask, CLIPOBJ *clip,
                               XLATEOBJ *xlate, COLORADJUSTMENT *adjust, POINTL *origin,
                               RECTL *target, RECTL *source, POINTL *maskPos, ULONG mode,
                               BRUSHOBJ *brush, DWORD op)
{
    Effect fx = {FX_STRETCH_ROP, 0x86, {[1]=src, [6]=target, [7]=source}, {mode, op}};
    return (op == 0xcccc && src && target && source && !mask && !adjust && replicate(target, source, mode) &&
            forward_effect(dst, src, clip, xlate, &fx)) ||
           EngStretchBltROP(dst, src, mask, clip, xlate, adjust, origin, target, source, maskPos, mode, brush, op);
}

BOOL APIENTRY DrvAlphaBlend(SURFOBJ *dst, SURFOBJ *src, CLIPOBJ *clip, XLATEOBJ *xlate,
                            RECTL *target, RECTL *source, BLENDOBJ *blend)
{
    Effect fx = {FX_ALPHA, 0x106, {[1]=src, [3]=target, [4]=source, [5]=blend}, {0}};
    return (src && target && source && blend && forward_effect(dst, src, clip, xlate, &fx)) ||
           EngAlphaBlend(dst, src, clip, xlate, target, source, blend);
}

BOOL APIENTRY DrvTransparentBlt(SURFOBJ *dst, SURFOBJ *src, CLIPOBJ *clip, XLATEOBJ *xlate,
                                RECTL *target, RECTL *source, ULONG key, ULONG reserved)
{
    Effect fx = {FX_TRANSPARENT, 0x106, {[1]=src, [3]=target, [4]=source}, {key, reserved}};
    return (src && target && source && !reserved && forward_effect(dst, src, clip, xlate, &fx)) ||
           EngTransparentBlt(dst, src, clip, xlate, target, source, key, reserved);
}

BOOL APIENTRY DrvGradientFill(SURFOBJ *dst, CLIPOBJ *clip, XLATEOBJ *xlate, TRIVERTEX *vertex,
                              ULONG vertices, void *mesh, ULONG count, RECTL *bounds,
                              POINTL *origin, ULONG mode)
{
    Effect fx = {FX_GRADIENT, 0x106, {[2]=vertex, [3]=mesh}, {vertices, count, mode}};
    return (vertex && mesh && vertices == 2 && count == 1 && mode <= GRADIENT_FILL_RECT_V &&
            forward_effect(dst, NULL, clip, xlate, &fx)) ||
           EngGradientFill(dst, clip, xlate, vertex, vertices, mesh, count, bounds, origin, mode);
}

// A brush-independent ROP2 can arrive without a usable BRUSHOBJ.
// Keep unequal foreground and background mixes in the engine.
static BOOL solid_pen(MIX mix, BRUSHOBJ *brush, ULONG *colour, BOOL *paint)
{
    ULONG mode = mix & 255;
    if (!mode || mode > 16 || (mix >> 8) != mode) return FALSE;
    *paint = mode != 1 && mode != 6 && mode != 11 && mode != 16;
    if (*paint && (!brush || brush->iSolidColor > 0xffffff)) return FALSE;
    *colour = *paint ? brush->iSolidColor : 0;
    return TRUE;
}

BOOL APIENTRY DrvLineTo(SURFOBJ *dst, CLIPOBJ *clip, BRUSHOBJ *brush, LONG x0, LONG y0,
                        LONG x1, LONG y1, RECTL *bounds, MIX mix)
{
    ULONG colour;
    BOOL paint;
    if (solid_pen(mix, brush, &colour, &paint)) {
        Effect fx = {FX_LINE, 0x306, {[1]=paint ? brush : NULL},
                     {x0, y0, x1, y1, mix, colour}};
        if (forward_effect(dst, NULL, clip, NULL, &fx)) return TRUE;
    }
    return EngLineTo(dst, clip, brush, x0, y0, x1, y1, bounds, mix);
}
