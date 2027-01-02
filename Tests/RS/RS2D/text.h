/* RS-GPU DDI 9. Stage one complete monochrome run for the NPDISP
 * text command. The active Windows font supplies all glyphs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define MAX_TEXT_GLYPHS 256
#include "gdi.h"

_Static_assert(sizeof(GLYPHPOS) == 16 &&
               offsetof(GLYPHPOS, ptl) == 8 && offsetof(GLYPHBITS, aj) == 16,
               "NT5 x86 text layout");

static GdiPacket textRun;

_Static_assert(SO_HORIZONTAL == ND2_TEXT_HORIZONTAL && SO_VERTICAL == ND2_TEXT_VERTICAL &&
               SO_REVERSED == ND2_TEXT_REVERSED, "NT5 text flags");

static BOOL submit_text(SURFOBJ *dst, STROBJ *s, CLIPOBJ *clip, RECTL *opaque,
                        BRUSHOBJ *fore, BRUSHOBJ *back, MIX mix)
{
    Display *display = primary;
    if (!display || !dst || dst->dhpdev != (DHPDEV)display ||
        dst->hsurf != display->surface || dst->pvScan0 != display->bits ||
        (display->registers[10] & 0x46) != 0x46) return FALSE;
    GdiPacket *q = &textRun;
    if (!collect_clips(clip, &q->type, &q->count, &q->bounds, q->rectangles)) return FALSE;
    if (q->type == 2 && !q->count) return TRUE;
    GLYPHPOS *batch = s->pgp;
    if (!batch) {
        /* GDI can reuse the previous batch's bitmap storage as soon as
         * the next batch is requested. Never submit a partial string. */
        ULONG count = 0;
        STROBJ_vEnumStart(s);
        if (STROBJ_bEnum(s, &count, &batch) || count != s->cGlyphs || !batch) return FALSE;
    }
    q->version = 0x10000;
    q->size = offsetof(GdiPacket, rectangles) + q->count * sizeof(RECTL);
    q->command = 0x12;
    q->operation = 1;
    q->surfaces = 1;
    q->offset = offsetof(GdiPacket, rectangles);
    q->arg[4] = (ULONG)(ULONG_PTR)opaque;
    q->value[0] = mix;
    q->value[1] = s->cGlyphs;
    q->value[2] = fore->iSolidColor;
    q->value[3] = opaque ? back->iSolidColor : 0;
    q->arg[10] = (ULONG)(ULONG_PTR)batch;
    q->value[4] = ND2_TEXT_POSITIONED;
    q->value[5] = s->flAccel & (SO_HORIZONTAL | SO_VERTICAL | SO_REVERSED);
    q->value[6] = s->ulCharInc;
    q->glyphs = s->cGlyphs;
    q->stride = sizeof(GLYPHPOS);
    return send_gdi(display, q, q->command);
}

BOOL APIENTRY DrvTextOut(SURFOBJ *dst, STROBJ *s, FONTOBJ *font, CLIPOBJ *clip,
                         RECTL *extra, RECTL *opaque, BRUSHOBJ *fore, BRUSHOBJ *back,
                         POINTL *origin, MIX mix)
{
    if (s && s->cGlyphs && s->cGlyphs <= MAX_TEXT_GLYPHS && !extra && !(s->flAccel & SO_DXDY) &&
        font && (font->flFontType & FO_TYPE_RASTER) &&
        !(font->flFontType & (FO_GRAY16 | FO_CLEARTYPE_X | FO_CLEARTYPE_Y)) &&
        mix == 0x0d0d && fore && fore->iSolidColor != 0xffffffff &&
        (!opaque || (back && back->iSolidColor != 0xffffffff))) {
        EngAcquireSemaphore(lock);
        BOOL done = submit_text(dst, s, clip, opaque, fore, back, mix);
        EngReleaseSemaphore(lock);
        if (done) return TRUE;
        if (!s->pgp) STROBJ_vEnumStart(s);
    }
    return EngTextOut(dst, s, font, clip, extra, opaque, fore, back, origin, mix);
}
