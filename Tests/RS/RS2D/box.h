/* RS-GPU DDI 9. Send one closed cosmetic outline in the NPDISP
 * 0.4 OUTPUT format. Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
typedef struct {
    ULONG version, size, command, operation, surfaces;
    POINTL origin;
    ULONG type, count;
    RECTL clip;
    ULONG flags, records, points;
    RECTL path;
    ULONG stroke, fill, penMix, fillMix, width, penBrush, fillBrush;
    POINTL brushOrigin;
    RECTL rectangles[MAX_RECTS];
} BoxRequest;
_Static_assert(offsetof(BoxRequest, rectangles) == 116 && offsetof(BoxRequest, path) == 64,
               "NT5 OUTPUT x86 layout");
static BoxRequest boxRequest;

/* A bounding rectangle alone cannot distinguish a box from a
 * parallelogram, self-intersection or a path with several subpaths.
 * Consume the last record (FALSE) and leave enumeration ready for GDI. */
static BOOL box_vertices(PATHOBJ *path, RECTL *r)
{
    PATHDATA data = {0};
    PATHOBJ_vEnumStart(path);
    BOOL last = !PATHOBJ_bEnum(path, &data);
    BOOL valid = FALSE;
    if (last && data.count == 4 && data.pptfx &&
        (data.flags & ~PD_RESETSTYLE) == (PD_BEGINSUBPATH | PD_ENDSUBPATH | PD_CLOSEFIGURE)) {
        POINTFIX *p = data.pptfx;
        LONG x = p[0].x, y = p[0].y, u = p[2].x, v = p[2].y;
        if (!((x|y|u|v) & 15) &&
            ((p[1].x == x && p[1].y == v && p[3].x == u && p[3].y == y) ||
             (p[1].x == u && p[1].y == y && p[3].x == x && p[3].y == v))) {
            r->left = x < u ? x : u;
            r->right = x < u ? u : x;
            r->top = y < v ? y : v;
            r->bottom = y < v ? v : y;
            valid = r->left >= -32768*16 && r->right <= 32768*16 &&
                    r->top >= -32768*16 && r->bottom <= 32768*16 &&
                    r->right-r->left > 16 && r->bottom-r->top > 16;
        }
    }
    PATHOBJ_vEnumStart(path);
    return valid;
}

static BOOL try_box(const Stroke *s)
{
    // NT5 can omit PO_ALL_INTEGERS even for Rectangle. Check all
    // four corners ourselves in 28.4 units, never in integer enum mode.
    if (!s->path || (s->path->fl & ~PO_ALL_INTEGERS) || !s->attrs ||
        s->attrs->fl || s->attrs->elWidth.l != 1 || !s->dst ||
        s->dst->iBitmapFormat != BMF_32BPP || s->dst->sizlBitmap.cx != XRES ||
        s->dst->sizlBitmap.cy != YRES) return FALSE;
    ULONG colour;
    BOOL paint;
    if (!solid_pen(s->mix, s->pen, &colour, &paint)) return FALSE;
    RECTL path;
    if (!box_vertices(s->path, &path)) return FALSE;
    BOOL done = FALSE;
    EngAcquireSemaphore(lock);
    BoxRequest *q = &boxRequest;
    if (primary && (DHPDEV)primary == s->dst->dhpdev && primary->surface == s->dst->hsurf &&
        primary->bits == s->dst->pvScan0 &&
        nd2_features7(primary->registers[ND2_GPU_FEATURES7 / 4], ND2_BOX_STROKE) &&
        (s->mix == 0x0d0d ||
         nd2_features9(primary->registers[ND2_GPU_FEATURES9 / 4], ND2_GDI_BOX_MIX)) &&
        collect_clips(s->clip, &q->type, &q->count, &q->clip, q->rectangles)) {
        q->version = 0x10000;
        q->size = offsetof(BoxRequest, rectangles) + q->count * sizeof(RECTL);
        q->command = 0x11;
        q->operation = q->surfaces = 1;
        q->flags = 4;
        q->path = path;
        q->stroke = colour;
        q->penMix = s->mix;
        q->width = 1;
        q->penBrush = paint ? 1 : 0;
        done = (q->type == 2 && !q->count) || send_gdi(primary, q, q->command);
    }
    EngReleaseSemaphore(lock);
    return done;
}
