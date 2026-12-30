/* Submit a complete visible region to the NPDISP 0.3 host interface.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define MAX_RECTS 64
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
    q->type = q->count = 0;
    q->bounds = *target;
    if (clip && clip->iDComplexity != DC_TRIVIAL) {
        q->bounds = clip->rclBounds;
        if (clip->iDComplexity == DC_RECT) q->type = 1;
        else if (clip->iDComplexity == DC_COMPLEX) {
            q->type = 2;
            /* The host snapshots all sources before the first store.
             * CD_ANY is therefore safe even when scrolling across a gap. */
            /* On Japanese SP4 the preliminary count can be 0xffffffff
             * even with very few visible rectangles. Omit the count and
             * bound the actual enumeration. TRUE may accompany zero rows. */
            CLIPOBJ_cEnumStart(clip, FALSE, CT_RECTANGLES, CD_ANY, 0);
            for (ULONG batches = 0; ; ++batches) {
                if (batches > 2 * MAX_RECTS) return FALSE;
                struct { ULONG n; RECTL r[8]; } part;
                BOOL more = CLIPOBJ_bEnum(clip, sizeof(part), (ULONG *)&part);
                if (part.n > 8 || part.n > MAX_RECTS - q->count) return FALSE;
                for (ULONG i = 0; i < part.n; ++i) q->rectangles[q->count++] = part.r[i];
                if (!more) break;
            }
            if (!q->count) return TRUE;
            q->size += q->count * sizeof(RECTL);
        } else return FALSE;
    }
    __asm__ volatile("" : : : "memory");
    display->registers[13] = (ULONG)q;
    display->registers[14] = q->command;
    ULONG status = display->registers[15];
    __asm__ volatile("" : : : "memory");
    return status == 1;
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
