// System-memory managed texture uploads. The runtime supplies top-level
// handles even for partial updates of a complete mip chain. Validate all
// source and destination spans before touching the first texel.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
typedef struct {
    DWORD source, destination, in_pitch, out_pitch, bytes, rows;
    DWORD slices, in_slice, out_slice;
} Upload9;
static BOOL transfer9(const Upload9 *, unsigned);

// Some untyped system-memory chains report byte widths and block
// rows. An 8x8 DXT1 chain then looks like 16x2, 8x1, 8x1, 8x1.
// Do not guess a format or discard equal-sized attachments.
typedef struct {
    DWORD base;
    unsigned short width, height;
    DWORD pitch; // A 4096-wide RGBA32F row occupies 65536 bytes.
} StoredLevel9;
typedef struct {
    unsigned count;
    StoredLevel9 level[RS8_WIDE_LODS];
} StoredChain9;

// Managed system textures outlive IDirect3DDevice9::Reset and the DP2
// context it replaces. DirectDraw owns their handles. Keep descriptors
// separate from sampleable video offsets, keyed by DD local and handle.
// All calls in the driver are serialized by the adapter semaphore.
typedef struct Staging9 {
    struct Staging9 *next;
    const void *local;
    DWORD key;
    BOOL plain;
    unsigned depth, cube_face, volume_layout;
    unsigned row_count;
#ifdef RS_XPDM_MANAGED_BUFFERS9
    Buffer8 buffer;
#endif
    union {
        RS8Image image;
        StoredLevel9 rows[RS8_WIDE_LODS];
    };
} Staging9;
enum { STAGING_BUCKETS = 256 };
static Staging9 *staging9[STAGING_BUCKETS];
static unsigned staged_count9;

static Staging9 **staged9(const void *local, DWORD key)
{
    Staging9 **slot = &staging9[(key ^ (key >> 16)) % STAGING_BUCKETS];
    while (*slot && ((*slot)->local != local || (*slot)->key != key)) slot = &(*slot)->next;
    return slot;
}

static void remove_staged9(Staging9 **slot)
{
    Staging9 *entry = *slot;
    *slot = entry->next;
    EngFreeMem(entry);
    --staged_count9;
}

static void release_staging9(const void *local)
{
    for (unsigned i = 0; i < STAGING_BUCKETS && staged_count9; ++i) {
        Staging9 **slot = staging9 + i;
        while (*slot) {
            if (!local || (*slot)->local == local) remove_staged9(slot);
            else slot = &(*slot)->next;
        }
    }
}

static BOOL stage_image9(const void *local, DWORD key, const RS8Image *image)
{
    if (!key || !local) return FALSE;
    Staging9 **slot = staged9(local, key);
    if (!image) {
        if (*slot) remove_staged9(slot);
        return TRUE;
    }
    if (!*slot) {
        if (staged_count9 >= RS8_HANDLES) return FALSE;
        *slot = EngAllocMem(FL_ZERO_MEMORY, sizeof(**slot), 0x39545352);
        if (!*slot) return FALSE;
        ++staged_count9;
        (*slot)->local = local;
        (*slot)->key = key;
    }
    vertex_copy8(&(*slot)->image, image, sizeof *image);
#ifdef RS_XPDM_MANAGED_BUFFERS9
    (*slot)->buffer = (Buffer8){0};
#endif
    (*slot)->plain = FALSE;
    (*slot)->row_count = 0;
    (*slot)->depth = (*slot)->cube_face = 0;
    (*slot)->volume_layout = 1; // Dimensions in texels unless a volume reports block rows.
    return TRUE;
}

#ifdef RS_XPDM_MANAGED_BUFFERS9
// Managed vertex and index buffers also belong to the DirectDraw local.
// Reset drops stream bindings, not these mappings. Keep only a checked
// user span, never a surface pointer or a snapshot of the vertex data.
static BOOL stage_buffer9(const void *local, DWORD key, DWORD base, DWORD size)
{
    if (!process_range(base, 0, size)) return stage_image9(local, key, NULL);
    RS8Image empty = {0};
    if (!stage_image9(local, key, &empty)) return FALSE;
    (*staged9(local, key))->buffer = (Buffer8){base, size};
    return TRUE;
}

static void restore_buffers9(Frame *f)
{
    for (unsigned i = 0; i < STAGING_BUCKETS && staged_count9; ++i)
        for (const Staging9 *s = staging9[i]; s; s = s->next)
            if (s->local == f->dd_local && s->buffer.size)
                register_buffer8(f, s->key, s->buffer.base, s->buffer.size);
}
#endif

static inline void staged_rows9(Staging9 *entry, const StoredChain9 *rows)
{
    if (rows->count && rows->count <= RS8_WIDE_LODS) {
        entry->row_count = rows->count;
        vertex_copy8(entry->rows,rows->level,rows->count*sizeof(*entry->rows));
    }
}

static BOOL texture_source9(RS8Image *out, const Staging9 *entry, unsigned format)
{
#ifdef RS_XPDM_MANAGED_BUFFERS9
    if (entry->buffer.size) return FALSE;
#endif
    if (!entry->row_count) {
        vertex_copy8(out,&entry->image,sizeof *out);
        // A packed descriptor cannot be reinterpreted with larger pitch
        // units. Untyped wide float sources must use the raw rows below.
        if (!out->format && rs8_large(out) && rs8_pitch_shift(format)) return FALSE;
        if (!out->format) out->format = format;
        return out->format == format;
    }
    const StoredLevel9 *base = entry->rows;
    unsigned block = rs8_block_bytes(format);
    if (entry->row_count > RS8_WIDE_LODS || (block && base->width % block)) return FALSE;
    // An untyped L8 or A8 top level can have the same stride as DXT.
    // Only the destination and the whole attachment chain disambiguate it.
    unsigned w = block ? (base->width / block)*4 : base->width;
    unsigned h = block ? base->height*4u : base->height;
    if (!rs8_extent(w) || !rs8_extent(h)) return FALSE;
    out->width = w;
    out->height = h;
    out->format = format;
    out->levels = 0;
    for (unsigned i = 0; i < entry->row_count; ++i) {
        const StoredLevel9 *r = base+i;
        unsigned width = block ? ((w+3)/4)*block : w;
        if (r->width != width || r->height != rs8_rows(format,h) ||
            !rs8_append_level(out,r->base,r->pitch)) return FALSE;
        if (w == 1 && h == 1 && i+1 < entry->row_count) return FALSE;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    return TRUE;
}

static DWORD mip_storage9(RS8Image *image)
{
    return rs8_mip_storage(image, texture_end9());
}

static BOOL mip_chain9(const RS8Image *s, DWORD w, DWORD h, DWORD format)
{
    if (!s->levels || s->levels > rs8_level_limit(s) || (s->format && s->format != format)) return FALSE;
    unsigned sw = s->width, sh = s->height;
    BOOL matched = FALSE;
    for (unsigned i = 0; i < s->levels; ++i) {
        if (sw == 1 && sh == 1) return matched && i + 1 == s->levels;
        if (sw == w && sh == h) matched = TRUE;
        if (sw > 1) sw >>= 1;
        if (sh > 1) sh >>= 1;
    }
    return FALSE;
}

static inline BOOL staged_mips9(const void *local, DWORD w, DWORD h, DWORD format)
{
    if (!local || !staged_count9 || (w == 1 && h == 1)) return FALSE;
    for (unsigned i = 0; i < STAGING_BUCKETS; ++i)
        for (const Staging9 *s = staging9[i]; s; s = s->next) {
            if (s->local != local || s->plain || s->depth || s->cube_face) continue;
            if (!s->row_count) {
                if (mip_chain9(&s->image, w, h, format)) return TRUE;
            } else {
                RS8Image im;
                if (texture_source9(&im,s,format) && mip_chain9(&im,w,h,format)) return TRUE;
            }
        }
    return FALSE;
}

// DirectDraw's default FOURCC rectangle address skips Left and treats
// Top as a count of physical rows. Return the validated local offset.
static inline DWORD texture_lock_offset9(const RS8Image *image, DWORD left, DWORD top,
                                         DWORD right, DWORD bottom)
{
    if (image->levels != 1 || !rs8_image_valid(image, FB_SIZE, texture_end9()) ||
        left >= right || right > image->width || top >= bottom || bottom > image->height) return 0;
    unsigned base = image->offset[0], pitch = rs8_pitch_at(image,0);
    unsigned block = rs8_block_bytes(image->format);
    if (!block) return base + pitch * top + rs8_pixel_bytes(image->format) * left;
    if (((left | top) & 3) || ((right & 3) && right != image->width) ||
        ((bottom & 3) && bottom != image->height)) return 0;
    return base + pitch * (top / 4) + block * (left / 4);
}

static BOOL upload_region9(Upload9 *u, const RS8Image *src, unsigned si, const RS8Image *dst, unsigned di,
                           RS8Rect rect, unsigned x, unsigned y)
{
    unsigned sw = src->width >> si, sh = src->height >> si;
    unsigned dw = dst->width >> di, dh = dst->height >> di;
    if (!sw) sw = 1;
    if (!sh) sh = 1;
    if (!dw) dw = 1;
    if (!dh) dh = 1;
    if (rect.left >= rect.right || rect.top >= rect.bottom || rect.right > sw || rect.bottom > sh ||
        !allow(x, rect.right - rect.left, dw) || !allow(y, rect.bottom - rect.top, dh)) return FALSE;
    unsigned step = rs8_block_bytes(dst->format);
    if (step) {
        // Compressed mips below 4x4 still occupy one complete block.
        if (((x ^ rect.left) | (y ^ rect.top)) & 3) return FALSE;
        x >>= 2;
        y >>= 2;
        rect.left >>= 2;
        rect.top >>= 2;
        rect.right = (rect.right + 3) >> 2;
        rect.bottom = (rect.bottom + 3) >> 2;
#ifdef RS8_TEXTURE_PAIRS
    } else if (rs8_pair_format(dst->format)) {
        // Dirty managed mips refresh the full chroma pair. At a
        // different destination never replace a neighbouring pixel.
        if (x != rect.left || y != rect.top) {
            if ((x | rect.left) & 1) return FALSE;
            if ((rect.right & 1) && (rect.right != sw || x + (rect.right - rect.left) != dw))
                return FALSE;
        }
        x >>= 1;
        rect.left >>= 1;
        rect.right = (rect.right + 1) >> 1;
        step = 4;
#endif
    } else step = rs8_pixel_bytes(dst->format);
    u->in_pitch = rs8_pitch_at(src, si);
    u->out_pitch = rs8_pitch_at(dst, di);
    u->source = rs8_offset_at(src, si) + u->in_pitch * rect.top + step * rect.left;
    u->destination = rs8_offset_at(dst, di) + u->out_pitch * y + step * x;
    u->bytes = (rect.right - rect.left) * step;
    u->rows = rect.bottom - rect.top;
    u->slices = 1;
    u->in_slice = u->out_slice = 0;
    return TRUE;
}

// Dirty regions round outward, while level dimensions round down.
// An odd final column, row or slice still covers the last texel.
// The original source and destination ranges have already been checked.
static inline void mip_interval9(unsigned *lo, unsigned *hi, unsigned *at, unsigned size)
{
    *lo >>= 1;
    *hi = (*hi + 1) >> 1;
    *at >>= 1;
    if (*hi > size) *hi = size;
    if (*lo >= size) *lo = size - 1;
    if (*at >= size) *at = size - 1;
    if (*hi - *lo > size - *at) *hi = *lo + (size - *at);
}

#include "volumes9.inc"

static BOOL texblt9(Frame *f, const BYTE *p)
{
    DWORD dest = wide(p), source = wide(p + 4);
    unsigned face = 0, to = image_face9(f, dest, &face);
    const Staging9 *from = *staged9(f->dd_local, source);
    if (!from || from->plain || from->depth || !to || f->volume_depth[to - 1] ||
        wide(p + 32)) return FALSE;
    RS8Image expanded;
    Cube8 *cube = f->cube[to-1];
    if (from->cube_face != (cube ? face + 1 : 0)) return FALSE;
    const RS8Image *dst = cube ? &cube->map.face[face] : &f->images[to-1];
    RS8Image src;
    // DDI 9 may omit the pixel format on a system-memory source even
    // when it differs from the desktop. TEXBLT guarantees equal formats.
    if (!texture_source9(&src, from, dst->format) ||
        !rs8_image_layout(&src, 0x10000, 0x7fff0000u, 0) ||
        !rs8_image_valid(dst, FB_SIZE, texture_end9())) return FALSE;
    unsigned x = wide(p + 8), y = wide(p + 12);
    RS8Rect r = {wide(p + 16), wide(p + 20), wide(p + 24), wide(p + 28)};
    if (r.left >= r.right || r.top >= r.bottom || r.right > src.width || r.bottom > src.height ||
        x >= src.width || y >= src.height) return FALSE;
    // A newly allocated tail is not sampleable until a complete upload
    // initializes it. Later dirty rectangles can update individual rows.
    if (f->mip_bytes[to - 1] && dst->levels == 1 && !x && !y && !r.left && !r.top &&
        r.right == src.width && r.bottom == src.height &&
        mip_chain9(&src, dst->width, dst->height, dst->format)) {
        vertex_copy8(&expanded, dst, sizeof expanded);
        if (mip_storage9(&expanded) != f->mip_bytes[to - 1]) return FALSE;
        dst = &expanded;
    }
    Upload9 copy[RS8_WIDE_LODS];
    unsigned levels = 0, w = src.width, h = src.height;
    for (unsigned i = 0; i < src.levels && levels < dst->levels; ++i) {
        if (levels || (w == dst->width && h == dst->height)) {
            if (!upload_region9(&copy[levels], &src, i, dst, levels, r, x, y)) return FALSE;
            ++levels;
            if (f->mip_filter[to-1]) break; // The implicit tail belongs to the driver.
        }
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
        mip_interval9(&r.left, &r.right, &x, w);
        mip_interval9(&r.top, &r.bottom, &y, h);
    }
    if (!levels || (dst == &expanded && levels != dst->levels) || !transfer9(copy, levels)) return FALSE;
    dirty_mips9(f, to - 1);
    if (dst == &expanded) {
        if (cube) {
            // Expose a uniform chain, never an uninitialised tail on
            // the five faces still being uploaded by the runtime.
            cube->uploaded |= 1u << face;
            if (cube->uploaded != 63) return TRUE;
            for (unsigned j = 0; j < 6; ++j) cube->map.face[j].levels = levels;
            f->images[to-1].levels = levels;
            invalidate8(f, f->keys[to-1]);
            f->checked[to-1] = 0;
            return TRUE;
        }
        vertex_copy8(&f->images[to - 1], dst, sizeof *dst);
        f->checked[to - 1] = 0;
        invalidate8(f, dest);
    }
    return TRUE;
}

#include "nd2_rect.h"
enum { BLT9 = 81, FILL9 = 82, SURFACE_BLT9 = 96 };
static BOOL rectangle9(const ND2Rect *);

static BOOL crop9(RS8Rect *r, const BYTE *p, unsigned w, unsigned h)
{
    *r = (RS8Rect){wide(p), wide(p+4), wide(p+8), wide(p+12)};
    return r->left < r->right && r->right <= w && r->top < r->bottom && r->bottom <= h;
}

static ND2Plane plane9(const Surface8 *s, RS8Rect r)
{
    return (ND2Plane){s->base, s->pitch, s->width, s->height, r.left, r.top};
}

// A DP2 blit operates on the DirectDraw allocation. A deferred render
// target change can still leave the previous surface dirty in the GPU.
static BOOL sync_surface9(Frame *f, DWORD src, DWORD dst)
{
    const Render *r = &f->target;
#ifdef RS_XPDM_DEPTH_COPY
    // Store and reload act on the entire colour/depth binding.
    // A zero depth address means no depth surface, while page zero
    // can be a live colour surface after a flip.
    if (r->depth && r->depth == src) src = r->base;
    if (r->depth && r->depth == dst) dst = r->base;
#endif
    if (r->base != src && r->base != dst) return TRUE;
    if (f->dirty) {
        XpdmTarget t = {target_version8(f), sizeof t, XPDM_STORE, target_format9(f, f->fp_target),
                        r->base, r->pitch, r->depth, r->zPitch, r->draw.width, r->draw.height};
        if (!exchange_target8(f, &t, f->sampling, FALSE)) return FALSE;
        f->dirty = f->cleared = FALSE;
    }
    if (r->base == dst) f->reload_target = TRUE;
    return TRUE;
}

#ifdef RS_XPDM_DEPTH_COPY
// D3D9 StretchRect can copy entire, equally sampled depth surfaces
// outside a scene. Adjacent planes use the surface pitch within
// each bank. There is no separate resolved depth page.
static BOOL depth_span9(const Surface8 *s, unsigned n, unsigned step, unsigned rows)
{
    return !s->plain && !s->alpha && !s->yuv && !s->fp && !s->sample_base &&
           heap_rows_valid(s->base, s->width, s->height, s->pitch, step, rows) &&
           xpdm_sample_planes(n) * s->pitch * s->height <= VRAM - s->base;
}

static BOOL depth_copy9(Frame *f, const Surface8 *dst, const BYTE *p)
{
    const Surface8 *src = surface8(f, wide(p));
    RS8Rect a, b;
    if (f->inside || f->recording || !src || src->depth != dst->depth ||
        src->sample_type != dst->sample_type || wide(p+20) || wide(p+44) || wide(p+48) ||
        src->width != dst->width || src->height != dst->height ||
        !crop9(&a, p+4, src->width, src->height) || !crop9(&b, p+28, dst->width, dst->height) ||
        a.left || a.top || a.right != src->width || a.bottom != src->height ||
        b.left || b.top || b.right != dst->width || b.bottom != dst->height) return FALSE;
    unsigned n = src->sample_type ? xpdm_sample_count(src->sample_type) : 1;
    unsigned step = depth_bytes8(src->depth);
    unsigned rows = n == 1 ? target_rows9(f) : YRES;
    unsigned planes = xpdm_sample_planes(n);
    if (!n || !depth_span9(src, n, step, rows) || !depth_span9(dst, n, step, rows) ||
        (src->base < dst->base + dst->pitch * dst->height * planes &&
         dst->base < src->base + src->pitch * src->height * planes)) return FALSE;
    ND2Rect q = {ND2_RECT_DEPTH, sizeof q, ND2_RECT_COPY, step * 8, dst->width, dst->height,
                 n, plane9(dst,b), plane9(src,a)};
    return sync_surface9(f, src->base, dst->base) && rectangle9(&q);
}
#endif

// After a flip the resolved page and the sample allocation need not
// be adjacent. Check all planes before the first write.
static BOOL sample_span9(const Surface8 *s, unsigned n, unsigned bytes)
{
#ifdef RS_XPDM_UNORM_TARGETS
    // In a typed rectangle 'bits' contains a format code, not a width.
    if (s->fp) bytes = rs8_target_bytes(s->fp);
#endif
    if (!n || s->plain || !heap_valid(s->sample_base, s->width, s->height, s->pitch, bytes)) return FALSE;
    unsigned size = s->pitch * s->height;
    n = xpdm_sample_planes(n);
    return n * size <= VRAM - s->sample_base &&
           (s->sample_base >= s->base + size || s->sample_base + n * size <= s->base);
}

// The next bind restores individual samples, not the resolved page.
// A fill or single-sample copy updates all of them. Preserve distinct
// samples only for matching, unscaled copies between MS targets.
static BOOL render_rect9(Frame *f, const Surface8 *dst, const Surface8 *src, ND2Rect *q)
{
    unsigned n = xpdm_sample_count(dst->sample_type);
    BOOL paired = n && src && src->sample_type;
    if (dst->sample_type && !sample_span9(dst, n, q->bits/8)) return FALSE;
    if (paired && (q->operation != ND2_RECT_COPY || src->sample_type != dst->sample_type ||
                   !sample_span9(src, n, q->bits/8))) return FALSE;
    if (!sync_surface9(f, src ? src->base : VRAM, dst->base) || !rectangle9(q)) return FALSE;
    dirty_image9(f, dst->key, dst->base);
    if (n == 9) q->operation |= paired ? ND2_RECT_PAIR9 : ND2_RECT_REPEAT9;
    for (unsigned i = 0; i < xpdm_sample_planes(n); ++i) {
        q->target.base = dst->sample_base + i * dst->height * dst->pitch;
        if (paired) q->source.base = src->sample_base + i * src->height * src->pitch;
        if (!rectangle9(q)) return FALSE;
    }
    return TRUE;
}

#ifdef RS_XPDM_TEXTURE_BLIT
// Unlike a render target, a default-pool texture can be registered
// only as an image. Use the current allocation for the requested face
// and mip. Never retain this transient view in the render-target table.
static BOOL texture_source_rect9(Frame *f, DWORD key, unsigned level, Surface8 *out, ND2Rect *q)
{
    unsigned face = 0, slot = image_face9(f, key, &face);
    if (!slot || f->volume_depth[slot-1] || (level && f->mip_filter[slot-1])) return FALSE;
    const Cube8 *cube = f->cube[slot-1];
    const RS8Image *im = cube ? &cube->map.face[face] : &f->images[slot-1];
    if (level >= im->levels || !rs8_image_valid(im, FB_SIZE, texture_end9())) return FALSE;
    unsigned base = rs8_offset_at(im, level), pitch = rs8_pitch_at(im, level);
    unsigned w = im->width >> level, h = im->height >> level;
    if (!w) w = 1;
    if (!h) h = 1;
    unsigned fp = target_bytes9(f, im->format);
    BOOL alpha = im->format == RS8_8888;
    if (fp) {
        if (!f->fp_targets) return FALSE;
        if (!xpdm_float_surface(base, pitch, w, h, fp)) q->version = ND2_RECT_FLOAT_TEXTURE;
        alpha = target_alpha9(im->format);
    } else {
        if (alpha ? (!f->argb || f->target.rgb565) :
            im->format != (f->target.rgb565 ? RS8_565 : RS8_X8888)) return FALSE;
        // Retain the old wire format whenever the source fits a
        // regular surface. Image bounds were checked above.
        if (!heap_valid(base, w, h, pitch, f->target.rgb565 ? 2 : 4)) q->version = ND2_RECT_TEXTURE;
    }
    *out = (Surface8){.key=key, .base=base, .pitch=pitch, .width=w, .height=h,
                      .alpha=alpha, .fp=fp ? im->format : 0};
    return TRUE;
}
#endif

static BOOL blit9(Frame *f, DWORD op, const BYTE *p)
{
    const BYTE *out = op == FILL9 ? p : p+24;
    Surface8 *dst = surface8(f, wide(out));
#ifdef RS_XPDM_RT_LEVELS
    if (op == BLT9 && wide(p+44)) dst = mip_target9(f, wide(out), wide(p+44));
#endif
    RS8Rect a, b;
#ifdef RS_XPDM_DEPTH_COPY
    if (dst && dst->depth) return op == BLT9 && depth_copy9(f, dst, p);
#endif
    if (!dst || dst->depth || dst->yuv || !crop9(&b, out+4, dst->width, dst->height)) return FALSE;
    unsigned w = b.right-b.left, h = b.bottom-b.top;
    ND2Rect q = {ND2_RECT_VERSION, sizeof q, ND2_RECT_FILL, f->target.rgb565 ? 16u : 32u,
                 w, h, 0, plane9(dst,b), {0}};
    if (dst->fp) {
        if (!f->fp_targets || invalid_samples9(f, dst) ||
            !target_bytes9(f, dst->fp)) return FALSE;
        q.version = ND2_RECT_FLOAT;
        q.bits = dst->fp;
    }
    if (op == FILL9) {
        DWORD c = wide(p + 20);
        q.color = !dst->fp && f->target.rgb565 ? ((c>>8)&0xf800) | ((c>>5)&0x7e0) | ((c>>3)&31) : c;
        return render_rect9(f, dst, NULL, &q);
    }
    DWORD key = wide(p), flags = wide(p+48);
#ifdef RS_XPDM_TEXTURE_BLIT
    if (!key || (op != BLT9 && (wide(p+20) || wide(p+44))) || flags > 2) return FALSE;
#else
    if (!key || wide(p+20) || wide(p+44) || flags > 2) return FALSE;
#endif
    if (op == SURFACE_BLT9) {
        const Staging9 *entry = *staged9(f->dd_local, key);
        if (!entry || !entry->plain || flags || dst->sample_type) return FALSE;
        const RS8Image *s = &entry->image;
        unsigned step = dst->fp ? target_bytes9(f, dst->fp) : q.bits/8, pitch = rs8_pitch_at(s, 0);
        if (s->format != (dst->fp ? dst->fp : step == 2 ? RS8_565 : dst->alpha ? RS8_8888 : RS8_X8888) ||
            s->levels != 1 ||
            !s->width || s->width > xpdm_columns(target_rows9(f)) || !s->height || s->height > target_rows9(f) ||
            pitch < s->width*step || pitch > RS8_TEXTURE_PITCH ||
            !process_range(s->offset[0], 0, (s->height-1)*pitch + s->width*step) ||
            !crop9(&a, p+4, s->width, s->height) || a.right-a.left != w || a.bottom-a.top != h)
            return FALSE;
        Upload9 u = {s->offset[0] + a.top*pitch + a.left*step, dst->base + b.top*dst->pitch + b.left*step,
                     pitch, dst->pitch, w*step, h, 1, 0, 0};
        if (!sync_surface9(f, VRAM, dst->base) || !transfer9(&u, 1)) return FALSE;
        dirty_image9(f, dst->key, dst->base);
        return TRUE;
    }
    const Surface8 *src = surface8(f, key);
#ifdef RS_XPDM_TEXTURE_BLIT
    Surface8 mip;
#ifdef RS_XPDM_RT_LEVELS
    // A removed or reassigned child can still appear in the texture
    // descriptor until the root is destroyed. It is no longer readable.
    if (src && src->mip_root && wide(p+20)) {
        src = mip_target9(f, key, wide(p+20));
        if (!src) return FALSE;
    } else
#endif
    if (!src || wide(p+20)) {
        if (op != BLT9 || dst->plain || !texture_source_rect9(f, key, wide(p+20), &mip, &q)) return FALSE;
        src = &mip;
    }
#endif
    if (src && src->yuv) {
        if (!f->yuv_blit || !nd2_rect_yuv(src->yuv) || !src->plain || src->depth || src->sample_type ||
            src->fp || dst->fp || dst->sample_type || dst->base == src->base ||
            !crop9(&a, p+4, src->width, src->height)) return FALSE;
        q.version = src->yuv;
        q.source = plane9(src, a);
        q.operation = flags == 2 ? ND2_RECT_LINEAR : ND2_RECT_POINT;
        q.color = (a.right-a.left) | ((a.bottom-a.top) << 16);
        return render_rect9(f, dst, src, &q);
    }
    if (!src || src->depth ||
#ifndef RS_XPDM_OPAQUE_BLIT
        src->alpha != dst->alpha ||
#endif
        src->fp != dst->fp || (src->fp && invalid_samples9(f, src)) ||
        !crop9(&a, p+4, src->width, src->height)) return FALSE;
#ifdef RS_XPDM_OPAQUE_BLIT
    if (src->alpha != dst->alpha) {
        // D3D9 accepts either RGB layout in a 32-bit StretchRect.
        // X is padding, even if ColorFill left a non-opaque byte there.
        if (!f->opaque_blit || !f->argb || f->target.rgb565 || src->fp || src->base == dst->base)
            return FALSE;
        q.version = q.version == ND2_RECT_TEXTURE ? ND2_RECT_OPAQUE_TEXTURE : ND2_RECT_OPAQUE;
    }
#endif
    unsigned sw = a.right-a.left, sh = a.bottom-a.top;
    q.source = plane9(src, a);
    q.operation = ND2_RECT_COPY;
    if (sw != w || sh != h) {
        if (src->base == dst->base) return FALSE;
        q.operation = flags == 2 ? ND2_RECT_LINEAR : ND2_RECT_POINT;
        q.color = sw | (sh << 16);
    }
    return render_rect9(f, dst, src, &q);
}
