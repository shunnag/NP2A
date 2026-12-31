// NT5 sometimes represents all non-lockable mip levels with a single
// DirectDraw allocation. Keep the visible slice pitch intact and append
// a tightly packed tail. Only a completed upload makes the tail visible.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static DWORD volume_storage9(RS8Image *im, unsigned depth)
{
    if (im->levels != 1 || !rs8_volume_valid(im, depth, 0, texture_end9())) return 0;
    unsigned w = im->width, h = im->height, format = im->format;
    unsigned base = im->offset[0], bytes = im->pitch[0] * rs8_rows(format, h) * depth;
    while (w > 1 || h > 1 || depth > 1) {
        w = rs8_volume_dim(w, 1);
        h = rs8_volume_dim(h, 1);
        depth = rs8_volume_dim(depth, 1);
        unsigned pitch = (rs8_volume_row(format, w) + 3) & ~3u;
        if (!allow(base, bytes, texture_end9()) || !rs8_append_level(im, base + bytes, pitch)) return 0;
        bytes += pitch * rs8_rows(format, h) * depth;
    }
    return allow(base, bytes, texture_end9()) ? bytes : 0;
}

// DdLock packs the two Z bounds into the high words of left and right.
// Return a byte offset in the caller's DirectDraw mapping. The last
// two levels of a DXT chain may be smaller than a single block.
static inline DWORD volume_lock_offset9(const RS8Image *im, unsigned depth, unsigned slice,
                                        DWORD left, DWORD top, DWORD right, DWORD bottom)
{
    unsigned front = left >> 16, back = right >> 16;
    if (im->levels != 1 || !rs8_volume_valid(im, depth, FB_SIZE, texture_end9()) ||
        slice != im->pitch[0] * rs8_rows(im->format, im->height) ||
        front >= back || back > depth) return 0;
    DWORD first = texture_lock_offset9(im,left & 65535,top,right & 65535,bottom);
    return first ? first + slice * front : 0;
}

// NT5 may expose a managed DXT volume as untyped byte rows. Keep all
// compatible layouts until VOLUMEBLT supplies the destination format.
// One bit for texels, 8 and 16 for the two possible DXT block sizes.
static inline unsigned volume_layout9(const RS8Image *im, unsigned level,
                                     unsigned width, unsigned height, unsigned pitch)
{
    unsigned w = rs8_volume_dim(im->width,level), h = rs8_volume_dim(im->height,level);
    unsigned kinds = w == width && h == height && rs8_volume_extent(im->width) ? 1 : 0;
    if (im->format || width != pitch || im->height > RS8_VOLUME_MAX/4) return kinds;
    // A 12x20 DXT texture occupies 3x5 blocks. Its next level is
    // 6x10 texels or 2x3 blocks. Halve texels before rounding to blocks.
    unsigned rows = (rs8_volume_dim(4*im->height, level) + 3) / 4;
    if (rows == height) for (unsigned block = 8; block <= 16; block *= 2) {
        unsigned top = im->width / block * 4;
        if (!(im->width % block) && rs8_volume_extent(top) &&
            width == ((rs8_volume_dim(top,level) + 3) / 4) * block) kinds |= block;
    }
    return kinds;
}

static BOOL volume_source9(RS8Image *dst, const Staging9 *from, unsigned format)
{
    const RS8Image *s = &from->image;
    unsigned block = rs8_block_bytes(format);
    if (!s->levels || s->levels > RS8_LODS || (s->format && s->format != format)) return FALSE;
    if (block && !s->format && (from->volume_layout & block)) {
        // A 128-wide DXT5 image spans 512 bytes. Its staging descriptor
        // uses the wide pitch array, while its sampler uses the short one.
        dst->width = s->width / block * 4;
        dst->height = s->height * 4;
        dst->levels = 0;
        for (unsigned i = 0; i < s->levels; ++i)
            if (!rs8_append_level(dst,rs8_offset_at(s,i),rs8_pitch_at(s,i))) return FALSE;
    } else {
        if (!(from->volume_layout & 1)) return FALSE;
        vertex_copy8(dst,s,sizeof *dst);
    }
    dst->format = format;
    return rs8_volume_valid(dst, from->depth, 0x10000, 0x7fff0000u);
}

static BOOL volumeblt9(Frame *f, const BYTE *p)
{
    DWORD dest = wide(p), source = wide(p+4);
    unsigned to = dest ? *image_link8(f,dest) : 0;
    const Staging9 *from = *staged9(f->dd_local,source);
    if (!to || !from || from->plain || !from->depth || f->cube[to-1] || wide(p+44)) return FALSE;
    unsigned depth = f->volume_depth[to-1];
    RS8Image *local = &f->images[to-1], src, expanded;
    if (!rs8_volume_format(local->format, f->volume_formats) ||
        !volume_source9(&src, from, local->format) ||
        !rs8_volume_valid(local, depth, FB_SIZE, texture_end9())) return FALSE;

    unsigned x = wide(p+8), y = wide(p+12), z = wide(p+16);
    RS8Rect box = {wide(p+20),wide(p+24),wide(p+28),wide(p+32)};
    unsigned front = wide(p+36), back = wide(p+40);
    if (box.left >= box.right || box.top >= box.bottom || front >= back ||
        box.right > src.width || box.bottom > src.height || back > from->depth ||
        !allow(x, box.right-box.left, src.width) || !allow(y, box.bottom-box.top, src.height) ||
        !allow(z, back-front, from->depth)) return FALSE;

    // A smaller destination can begin at a matching sublevel. Carry the
    // half-open dirty box down to it, rounding the far edges outwards.
    unsigned skip = 0;
    while (skip < src.levels && (rs8_volume_dim(src.width, skip) != local->width ||
           rs8_volume_dim(src.height, skip) != local->height || rs8_volume_dim(from->depth, skip) != depth))
        ++skip;
    if (skip == src.levels) return FALSE;
    const RS8Image *dst = local;
    if (f->mip_bytes[to-1] && local->levels == 1 && src.levels - skip > 1) {
        if (x || y || z || box.left || box.top || front || box.right != src.width ||
            box.bottom != src.height || back != from->depth) return FALSE;
        vertex_copy8(&expanded, local, sizeof expanded);
        if (volume_storage9(&expanded, depth) != f->mip_bytes[to-1] || src.levels - skip > expanded.levels)
            return FALSE;
        expanded.levels = src.levels - skip;
        dst = &expanded;
    }
    if (src.levels - skip < dst->levels) return FALSE;
    Upload9 copy[RS8_LODS];
    for (unsigned i = 0; i < skip + dst->levels; ++i) {
        if (i >= skip) {
            unsigned j = i - skip;
            Upload9 *u = copy + j;
            if (!allow(z, back-front, rs8_volume_dim(depth,j)) ||
                !upload_region9(u,&src,i,dst,j,box,x,y)) return FALSE;
            u->slices = back-front;
            u->in_slice = u->in_pitch * rs8_rows(src.format, rs8_volume_dim(src.height,i));
            u->out_slice = u->out_pitch * rs8_rows(dst->format, rs8_volume_dim(dst->height,j));
            u->source += front * u->in_slice;
            u->destination += z * u->out_slice;
        }
        mip_interval9(&box.left, &box.right, &x, rs8_volume_dim(src.width, i+1));
        mip_interval9(&box.top, &box.bottom, &y, rs8_volume_dim(src.height, i+1));
        mip_interval9(&front, &back, &z, rs8_volume_dim(from->depth, i+1));
    }
    if (!transfer9(copy, dst->levels)) return FALSE;
    if (dst != local) {
        vertex_copy8(local, dst, sizeof *local);
        f->checked[to-1] = 0;
        invalidate8(f, dest);
    }
    return TRUE;
}
