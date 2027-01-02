/* RS-GPU DDI 9. Reuse GDI's own rasterization of a solid cosmetic
 * ellipse under integer translation. Keep no GDI pointers or colors
 * between calls. Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
enum { OV_LIMIT = 512, OV_SLOTS = 32, OV_ROWS = 9, OV_MIX = 10, OV_POINTS = 128 };
enum { OV_EMPTY, OV_SEEN, OV_BUSY, OV_READY, OV_REJECTED };
typedef struct { USHORT a, b, c, d; } Scan;
_Static_assert(sizeof(Scan) == 8, "RS-GPU scanline ABI");
typedef struct { ULONG count, xy[OV_POINTS]; } Contour;
typedef struct {
    ULONG state, width, height, kind, flags, curves, options;
    Contour contour;
    Scan rows[OV_LIMIT];
} Outline;
static Outline outlines[OV_SLOTS];
static unsigned replaceOutline;

typedef struct {
    SURFOBJ *dst;
    PATHOBJ *path;
    CLIPOBJ *clip;
    XFORMOBJ *transform;
    BRUSHOBJ *pen;
    LINEATTRS *attrs;
    BRUSHOBJ *fill;
    POINTL *origin;
    MIX mix;
    FLONG options;
    BOOL fillOnly;
} Stroke;

static BOOL stroke_bitmap(SURFOBJ *dst, const Stroke *s, LINEATTRS *attrs)
{
    if (s->fillOnly)
        return EngFillPath(dst, s->path, s->clip, s->fill, s->origin, s->mix, s->options);
    if (s->fill)
        return EngStrokeAndFillPath(dst, s->path, s->clip, s->transform, s->pen, attrs,
                                    s->fill, s->origin, s->mix, s->options);
    return EngStrokePath(dst, s->path, s->clip, s->transform, s->pen, s->origin, attrs, s->mix);
}

// A translated single-colour path may retrace a pixel. Cache the
// union for idempotent operations, and odd coverage for XOR/NOT.
// If an operation both sets and inverts bits, a double hit must
// be distinguishable from a single hit and from untouched pixels.
typedef struct {
    ULONG kind, colour, clear, mark, inside;
    BOOL brush;
} OvalInk;

static BOOL oval_ink(const Stroke *s, OvalInk *ink)
{
    BOOL both = !s->fillOnly && s->fill;
    if ((both && s->mix != 0x0d0d) || !solid_pen(s->mix, s->pen, &ink->colour, &ink->brush))
        return FALSE;
    if (s->mix == 0x0d0d) {
        ULONG fill = both ? s->fill->iSolidColor : ink->colour;
        if (fill > 0xffffff) return FALSE;
        ink->kind = s->fillOnly ? 3 : !both ? 0 : ink->colour == fill ? 1 : 2;
        ink->clear = 0;
        while (ink->clear == ink->colour || ink->clear == fill) ++ink->clear;
        ink->mark = ink->colour;
        ink->inside = s->fill ? fill : ink->clear;
        return TRUE;
    }
    // For f(d) = (d & k) ^ x choose d = ~x. Then f(d) = x | k
    // and f(f(d)) = x ^ k. A third colour fails extract_rows.
    // The class depends on the actual ink, even for the same MIX.
    uint32_t x = ink->colour, k;
    if (!nd2_solid_rop2(s->mix, ink->brush, &x, &k)) return FALSE;
    ink->clear = ~x;
    ink->mark = x | k;
    ink->inside = s->fillOnly ? ink->mark : ink->clear;
    ink->kind = (s->fillOnly ? 5 : 4) + (!(k & x) ? 0 : k == UINT32_MAX ? 2 : 4);
    return TRUE;
}

static BOOL oval_supported(const Stroke *s)
{
    return primary && nd2_features7(primary->registers[ND2_GPU_FEATURES7 / 4], ND2_OVAL_ROWS) &&
           (s->mix == 0x0d0d ||
            nd2_features9(primary->registers[ND2_GPU_FEATURES9 / 4], ND2_GDI_OVAL_MIX));
}

/* Each row must be background, pen, interior, pen, background. The
 * interior must stay untouched for an outline without a brush. Empty
 * intervals are legal. Reject a gap, a stray color or a changed guard. */
static BOOL extract_rows(Outline *o, ULONG *pixels, LONG stride, ULONG clear, ULONG pen, ULONG inner)
{
    BOOL visible = FALSE;
    for (LONG j = -1; j <= (LONG)o->height; ++j) {
        ULONG *p = pixels + j*stride;
        ULONG w = o->width;
        if (p[-1] != clear || p[w] != clear) return FALSE;
        if (j == -1 || j == (LONG)o->height) {
            for (ULONG i = 0; i < w; ++i) if (p[i] != clear) return FALSE;
            continue;
        }
        ULONG a = 0, d = w;
        while (a < w && p[a] == clear) ++a;
        while (d > a && p[d-1] == clear) --d;
        ULONG b = a, c = d;
        while (b < d && p[b] == pen) ++b;
        while (c > b && p[c-1] == pen) --c;
        for (ULONG i = b; i < c; ++i) if (p[i] != inner) return FALSE;
        o->rows[j] = (Scan){a, b, c, d};
        if (d != a) visible = TRUE;
    }
    return visible;
}

/* The original PATHOBJ uses screen coordinates. Let GDI draw to a
 * temporary unhooked bitmap in exactly that coordinate system. Only
 * fully visible paths can teach us the entire outline. */
static BOOL sample_outline(const Stroke *s, const OvalInk *ink, Outline *o,
                           LONG x, LONG y, HSURF surface)
{
    SIZEL size = s->dst->sizlBitmap;
    // This bitmap never leaves GDI. Initialize every pixel we inspect,
    // including the one-pixel guard, instead of clearing an entire
    // screen for a small ellipse. Do not use this flag on the desktop.
    if (!surface) surface = (HSURF)EngCreateBitmap(size, size.cx*4, BMF_32BPP,
                                                  BMF_TOPDOWN | BMF_NOZEROINIT, NULL);
    if (!surface) return FALSE;
    SURFOBJ *bitmap = EngLockSurface(surface);
    BOOL ok = FALSE;
    if (bitmap && bitmap->pvScan0 && bitmap->lDelta == size.cx*4) {
        ULONG clear = ink->clear;
        ULONG *pixels = (ULONG *)bitmap->pvScan0 + y*size.cx + x;
        for (LONG j = -1; j <= (LONG)o->height; ++j)
            for (LONG i = -1; i <= (LONG)o->width; ++i) pixels[j*size.cx+i] = clear;
        LINEATTRS attrs;
        if (!s->fillOnly) attrs = *s->attrs;
        if (stroke_bitmap(bitmap, s, &attrs))
            ok = extract_rows(o, pixels, size.cx, clear, ink->mark, ink->inside);
    }
    if (bitmap) EngUnlockSurface(bitmap);
    // Return only a valid, unlocked scratch bitmap. The display may
    // have disappeared or a concurrent call may have returned its own.
    if (ok) {
        EngAcquireSemaphore(lock);
        if (primary && (DHPDEV)primary == s->dst->dhpdev && primary->surface == s->dst->hsurf &&
            !primary->oval_bitmap) {
            primary->oval_bitmap = surface;
            surface = NULL;
        }
        EngReleaseSemaphore(lock);
    }
    if (surface) EngDeleteSurface(surface);
    return ok;
}

// Two ellipses can share their bounds and curve count but traverse
// different flattened segments. Preserve their order and all 28.4 bits.
// Do not retain a pointer into GDI, even for the first observation.
static BOOL oval_contour(PATHOBJ *path, const RECTFX *box, Contour *key)
{
    PATHDATA data;
    BOOL more, ok = TRUE;
    key->count = 0;
    PATHOBJ_vEnumStart(path);
    do {
        // The final record is returned together with FALSE.
        more = PATHOBJ_bEnum(path, &data);
        ULONG flags = (key->count ? 0 : PD_BEGINSUBPATH) |
                      (more ? 0 : PD_ENDSUBPATH | PD_CLOSEFIGURE);
        if ((data.flags & ~PD_RESETSTYLE) != flags || !data.pptfx ||
            !data.count || data.count > OV_POINTS - key->count) {
            ok = FALSE;
            break;
        }
        for (ULONG i = 0; i < data.count; ++i) {
            POINTFIX p = data.pptfx[i];
            ULONG dx = (ULONG)p.x - (ULONG)box->xLeft;
            ULONG dy = (ULONG)p.y - (ULONG)box->yTop;
            if (dx >= OV_LIMIT*16 || dy >= OV_LIMIT*16) {
                ok = FALSE;
                break;
            }
            key->xy[key->count++] = dx | (dy << 16);
        }
    } while (ok && more);
    PATHOBJ_vEnumStart(path);
    return ok && key->count >= 3;
}

static BOOL same_contour(const Contour *a, const Contour *b)
{
    if (a->count != b->count) return FALSE;
    for (ULONG i = 0; i < a->count; ++i)
        if (a->xy[i] != b->xy[i]) return FALSE;
    return TRUE;
}

/* Called with the packet lock. First sight only records a key so that
 * animation changing size every frame does not allocate a bitmap per
 * path. A busy slot belongs to the sampling thread until publication. */
static Outline *find_outline(const Stroke *s, ULONG w, ULONG h, ULONG kind, const Contour *key)
{
    for (unsigned i = 0; i < OV_SLOTS; ++i) {
        Outline *o = &outlines[i];
        if (o->state && o->width == w && o->height == h && o->kind == kind &&
            o->flags == s->path->fl && o->curves == s->path->cCurves && o->options == s->options &&
            same_contour(&o->contour, key))
            return o;
    }
    for (unsigned i = 0; i < OV_SLOTS; ++i) {
        Outline *o = &outlines[replaceOutline++ % OV_SLOTS];
        if (o->state == OV_BUSY) continue;
        o->state = OV_SEEN;
        o->width = w;
        o->height = h;
        o->kind = kind;
        o->flags = s->path->fl;
        o->curves = s->path->cCurves;
        o->options = s->options;
        o->contour.count = key->count;
        for (ULONG j = 0; j < key->count; ++j) o->contour.xy[j] = key->xy[j];
        break;
    }
    return NULL;
}

static BOOL try_oval(const Stroke *s)
{
    // On NT5 a fill may carry PO_BEZIERS and PO_ELLIPSE together.
    // Let the engine handle that path. A cached fill would skip the
    // flattening step that a later geometric stroke can depend on.
    // GDI may leave the brush undefined for a brush-independent MIX.
    if (!s->path || !(s->path->fl & PO_ELLIPSE) ||
        (s->path->fl & ~(PO_ELLIPSE | PO_ALL_INTEGERS)) ||
        (!s->fillOnly && (!s->attrs || s->attrs->fl || s->attrs->elWidth.l != 1)) ||
        !s->dst || s->dst->iBitmapFormat != BMF_32BPP ||
        s->dst->sizlBitmap.cx != XRES || s->dst->sizlBitmap.cy != YRES) return FALSE;

    OvalInk ink;
    if (!oval_ink(s, &ink)) return FALSE;
    RECTFX box;
    PATHOBJ_vGetBounds(s->path, &box);
    /* NT5 uses an exclusive 28.4 maximum one unit past the last
     * pixel centre. Subpixel origins may produce different tie breaks. */
    if ((box.xLeft & 15) || (box.yTop & 15) ||
        (box.xRight & 15) != 1 || (box.yBottom & 15) != 1) return FALSE;
    LONG x = box.xLeft / 16, y = box.yTop / 16;
    LONG w = (box.xRight - 1) / 16 + 1 - x, h = (box.yBottom - 1) / 16 + 1 - y;
    if (w < 3 || h < 3 || w > OV_LIMIT || h > OV_LIMIT) return FALSE;
    Contour key;
    if (!oval_contour(s->path, &box, &key)) return FALSE;
    BOOL full = x > 0 && y > 0 && x+w < XRES && y+h < YRES;
    if (s->clip && s->clip->iDComplexity != DC_TRIVIAL) {
        RECTL r = s->clip->rclBounds;
        full = full && s->clip->iDComplexity == DC_RECT &&
               r.left <= x && r.top <= y && r.right >= x+w && r.bottom >= y+h;
    }
    EngAcquireSemaphore(lock);
    if (!primary || (DHPDEV)primary != s->dst->dhpdev || primary->surface != s->dst->hsurf ||
        primary->bits != s->dst->pvScan0 || !oval_supported(s)) {
        EngReleaseSemaphore(lock);
        return FALSE;
    }
    if (ink.clear == ink.mark) {
        EngReleaseSemaphore(lock);
        return TRUE; // Identity for every destination, including the high byte.
    }
    Outline *o = find_outline(s, w, h, ink.kind, &key);
    if (o && o->state == OV_SEEN && full) {
        o->state = OV_BUSY;
        HSURF surface = primary->oval_bitmap;
        primary->oval_bitmap = NULL;
        EngReleaseSemaphore(lock);
        BOOL ok = sample_outline(s, &ink, o, x, y, surface);
        EngAcquireSemaphore(lock);
        o->state = ok ? OV_READY : OV_REJECTED;
    }
    BOOL done = FALSE;
    if (o && o->state == OV_READY && oval_supported(s)) {
        BOOL mix = s->mix != 0x0d0d;
        Effect fx = {mix ? OV_MIX : OV_ROWS, 0x106,
                     {[1]=o->rows, [2]=mix && ink.brush ? s->pen : NULL},
                     {x, y, w, h, ink.colour, mix ? s->mix : s->fill ? ink.inside : 0xffffffff}};
        done = submit_effect(s->dst, NULL, s->clip, &fx, NULL);
    }
    EngReleaseSemaphore(lock);
    return done;
}

#include "box.h"

BOOL APIENTRY DrvStrokePath(SURFOBJ *dst, PATHOBJ *path, CLIPOBJ *clip, XFORMOBJ *transform,
    BRUSHOBJ *pen, POINTL *origin, LINEATTRS *attrs, MIX mix)
{
    Stroke s = {dst, path, clip, transform, pen, attrs, NULL, origin, mix, 0, FALSE};
    return try_box(&s) || try_oval(&s) || stroke_bitmap(dst, &s, attrs);
}

BOOL APIENTRY DrvFillPath(SURFOBJ *dst, PATHOBJ *path, CLIPOBJ *clip, BRUSHOBJ *fill,
    POINTL *origin, MIX mix, FLONG options)
{
    // Some calls arrive as separate fill and stroke operations. A
    // solid fill uses a single color and its own coverage, never the
    // combined contour, even when stroke and fill colors match.
    Stroke s = {dst, path, clip, NULL, fill, NULL, fill, origin, mix, options, TRUE};
    return try_oval(&s) || EngFillPath(dst, path, clip, fill, origin, mix, options);
}

BOOL APIENTRY DrvStrokeAndFillPath(SURFOBJ *dst, PATHOBJ *path, CLIPOBJ *clip, XFORMOBJ *transform,
    BRUSHOBJ *pen, LINEATTRS *attrs, BRUSHOBJ *fill, POINTL *origin, MIX mix, FLONG options)
{
    Stroke s = {dst, path, clip, transform, pen, attrs, fill, origin, mix, options, FALSE};
    return (fill && try_oval(&s)) ||
           EngStrokeAndFillPath(dst, path, clip, transform, pen, attrs, fill, origin, mix, options);
}
