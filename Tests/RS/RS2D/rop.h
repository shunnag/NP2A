/* NT5 leaves operands unused by the raster operation undefined.
 * Only filter the accelerated call. Preserve GDI's original arguments.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
BOOL APIENTRY DrvBitBlt(SURFOBJ *dst, SURFOBJ *src, SURFOBJ *mask, CLIPOBJ *clip, XLATEOBJ *xlate,
                        RECTL *target, POINTL *source, POINTL *maskPos, BRUSHOBJ *brush,
                        POINTL *pattern, ROP4 op)
{
    if (!mask && (op >> 8) == (op & 255)) {
        // ROP3 is a truth table indexed by (pattern, source, destination).
        // Compare pairs that differ in just the input in question.
        BOOL image = (op ^ (op >> 2)) & 0x33;
        BOOL paint = (op ^ (op >> 4)) & 0x0f;
        if (forward(dst, image ? src : NULL, clip, image ? xlate : NULL,
                    target, image ? source : NULL, paint ? brush : NULL,
                    paint ? pattern : NULL, op)) return TRUE;
    }
    return EngBitBlt(dst, src, mask, clip, xlate, target, source, maskPos, brush, pattern, op);
}
