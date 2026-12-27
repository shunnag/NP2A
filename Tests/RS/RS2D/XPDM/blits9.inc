// System-memory managed texture uploads. The runtime supplies top-level
// handles even for partial updates of a complete mip chain. Validate all
// source and destination spans before touching the first texel.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
typedef struct {
    DWORD source, destination, in_pitch, out_pitch, bytes, rows;
    DWORD slices, in_slice, out_slice;
} Upload9;
static BOOL transfer9(const Upload9 *, unsigned);

// Managed system textures outlive IDirect3DDevice9::Reset and the DP2
// context it replaces. DirectDraw owns their handles. Keep descriptors
// separate from sampleable video offsets, keyed by DD local and handle.
// All calls in the driver are serialized by the adapter semaphore.
typedef struct Staging9 {
    struct Staging9 *next;
    const void *local;
    DWORD key;
    BOOL plain;
    unsigned depth;
    RS8Image image;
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
    (*slot)->plain = FALSE;
    (*slot)->depth = 0;
    return TRUE;
}

// Managed D3D9 textures with a complete chain can arrive as a
// multi-level system image and a single, non-lockable local surface.
// Reserve the extra bytes at DdCreateSurface, owned by the same DD
// allocation. The caller supplies only the first level. Return the
// total length, including padding between compressed or RGB levels.
static DWORD mip_storage9(RS8Image *image)
{
    unsigned w = image->width, h = image->height;
    unsigned block = rs8_block_bytes(image->format);
    unsigned step = block ? block : rs8_pixel_bytes(image->format);
    if (!step || !rs8_extent(w) || !rs8_extent(h) || image->levels != 1) return 0;
    unsigned pitch = rs8_pitch_at(image, 0), base = rs8_offset_at(image, 0);
    if (!pitch || pitch > RS8_TEXTURE_PITCH || base >= VRAM) return 0;
    unsigned bytes = pitch * rs8_rows(image->format, h);
    while (w > 1 || h > 1) {
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
        pitch = block ? ((w + 3) >> 2) * block : (w * step + 3) & ~3u;
        if (!rs8_append_level(image, base + bytes, pitch)) return 0;
        bytes += pitch * rs8_rows(image->format, h);
    }
    return rs8_image_valid(image, 0, VRAM) ? bytes : 0;
}

static BOOL mip_chain9(const RS8Image *s, DWORD w, DWORD h, DWORD format)
{
    if (!s->levels || s->levels > RS8_WIDE_LODS || (s->format && s->format != format)) return FALSE;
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
        for (const Staging9 *s = staging9[i]; s; s = s->next)
            if (s->local == local && !s->plain && !s->depth && mip_chain9(&s->image, w, h, format)) return TRUE;
    return FALSE;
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

#include "volumes9.inc"

static BOOL texblt9(Frame *f, const BYTE *p)
{
    DWORD dest = wide(p), source = wide(p + 4);
    unsigned to = dest ? *image_link8(f, dest) : 0;
    const Staging9 *from = *staged9(f->dd_local, source);
    if (!from || from->plain || from->depth || !to || f->cube[to - 1] || f->volume_depth[to - 1] ||
        wide(p + 32)) return FALSE;
    RS8Image expanded;
    const RS8Image *dst = &f->images[to - 1];
    RS8Image src;
    vertex_copy8(&src, &from->image, sizeof src);
    // DDI 9 may omit the pixel format on a system-memory source even
    // when it differs from the desktop. TEXBLT guarantees equal formats.
    if (!src.format) src.format = dst->format;
    if (src.format != dst->format || !rs8_image_valid(&src, 0x10000, 0x7fff0000u) ||
        !rs8_image_valid(dst, FB_SIZE, VRAM)) return FALSE;
    DWORD x = wide(p + 8), y = wide(p + 12);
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
        }
        x >>= 1;
        y >>= 1;
        r.left >>= 1;
        r.top >>= 1;
        r.right = (r.right + 1) >> 1;
        r.bottom = (r.bottom + 1) >> 1;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
        // Mip dimensions round down. An odd final column or row
        // still dirties the last texel of the smaller level.
        if (r.right > w) r.right = w;
        if (r.bottom > h) r.bottom = h;
        if (r.left >= w) r.left = w - 1;
        if (r.top >= h) r.top = h - 1;
        if (x >= w) x = w - 1;
        if (y >= h) y = h - 1;
        if (r.right - r.left > w - x) r.right = r.left + (w - x);
        if (r.bottom - r.top > h - y) r.bottom = r.top + (h - y);
    }
    if (!levels || (dst == &expanded && levels != dst->levels) || !transfer9(copy, levels)) return FALSE;
    if (dst == &expanded) {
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
    if (r->base != src && r->base != dst) return TRUE;
    if (f->dirty) {
        XpdmTarget t = {target_version8(f), sizeof t, XPDM_STORE, r->rgb565 ? XPDM_565 : XPDM_XRGB,
                        r->base, r->pitch, r->depth, r->zPitch, r->draw.width, r->draw.height};
        if (!exchange_target8(f, &t, f->sampling, FALSE)) return FALSE;
        f->dirty = f->cleared = FALSE;
    }
    if (r->base == dst) f->reload_target = TRUE;
    return TRUE;
}

// After a flip the resolved page and the sample allocation need not
// be adjacent. Check all planes before the first write.
static BOOL sample_span9(const Surface8 *s, unsigned n, unsigned bytes)
{
    if (!n || s->plain || !heap_valid(s->sample_base, s->width, s->height, s->pitch, bytes)) return FALSE;
    unsigned size = s->pitch * s->height;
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
    for (unsigned i = 0; i < n; ++i) {
        q->target.base = dst->sample_base + i * dst->height * dst->pitch;
        if (paired) q->source.base = src->sample_base + i * src->height * src->pitch;
        if (!rectangle9(q)) return FALSE;
    }
    return TRUE;
}

static BOOL blit9(Frame *f, DWORD op, const BYTE *p)
{
    const BYTE *out = op == FILL9 ? p : p+24;
    Surface8 *dst = surface8(f, wide(out));
    RS8Rect a, b;
    if (!dst || dst->depth || !crop9(&b, out+4, dst->width, dst->height)) return FALSE;
    unsigned w = b.right-b.left, h = b.bottom-b.top;
    ND2Rect q = {ND2_RECT_VERSION, sizeof q, ND2_RECT_FILL, f->target.rgb565 ? 16u : 32u,
                 w, h, 0, plane9(dst,b), {0}};
    if (op == FILL9) {
        DWORD c = wide(p + 20);
        q.color = f->target.rgb565 ? ((c>>8)&0xf800) | ((c>>5)&0x7e0) | ((c>>3)&31) : c;
        return render_rect9(f, dst, NULL, &q);
    }
    DWORD key = wide(p), flags = wide(p+48);
    if (!key || wide(p+20) || wide(p+44) || flags > 2) return FALSE;
    if (op == SURFACE_BLT9) {
        const Staging9 *entry = *staged9(f->dd_local, key);
        if (!entry || !entry->plain || flags || dst->sample_type) return FALSE;
        const RS8Image *s = &entry->image;
        unsigned step = q.bits/8, pitch = rs8_pitch_at(s, 0);
        if (s->format != (step == 2 ? RS8_565 : dst->alpha ? RS8_8888 : RS8_X8888) || s->levels != 1 ||
            !s->width || s->width > XRES || !s->height || s->height > YRES ||
            pitch < s->width*step || pitch > RS8_TEXTURE_PITCH ||
            !process_range(s->offset[0], 0, (s->height-1)*pitch + s->width*step) ||
            !crop9(&a, p+4, s->width, s->height) || a.right-a.left != w || a.bottom-a.top != h)
            return FALSE;
        Upload9 u = {s->offset[0] + a.top*pitch + a.left*step, dst->base + b.top*dst->pitch + b.left*step,
                     pitch, dst->pitch, w*step, h, 1, 0, 0};
        return sync_surface9(f, VRAM, dst->base) && transfer9(&u, 1);
    }
    const Surface8 *src = surface8(f, key);
    if (!src || src->depth || src->alpha != dst->alpha ||
        !crop9(&a, p+4, src->width, src->height)) return FALSE;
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
