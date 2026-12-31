/* Visible region enumeration shared by BLT and text commands.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define MAX_RECTS 64

static BOOL collect_clips(CLIPOBJ *clip, ULONG *type, ULONG *count, RECTL *bounds, RECTL *rectangles)
{
    *type = *count = 0;
    if (clip && clip->iDComplexity != DC_TRIVIAL) {
        *bounds = clip->rclBounds;
        if (clip->iDComplexity == DC_RECT) *type = 1;
        else if (clip->iDComplexity == DC_COMPLEX) {
            *type = 2;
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
                if (part.n > 8 || part.n > MAX_RECTS - *count) return FALSE;
                for (ULONG i = 0; i < part.n; ++i) rectangles[(*count)++] = part.r[i];
                if (!more) break;
            }
        } else return FALSE;
    }
    return TRUE;
}
