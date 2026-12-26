/* Fixed-function Direct3D 8 streams. As with commands8.inc, everything
 * except pinning is testable without Win32 headers or a running guest.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
enum {
    SET_VERTEX_SHADER = 47, SET_STREAM = 49, SET_USER_STREAM = 50, SET_INDICES = 51,
    DRAW_PRIMITIVE = 52, DRAW_INDEXED = 53, SET_PIXEL_SHADER = 56,
    CLIPPED_FAN = 58, DRAW_PRIMITIVE_BYTES = 59, DRAW_INDEXED_BYTES = 60
};

typedef struct {
    DWORD vertices, bytes, indices, index_bytes;
    DWORD count, primitive, step, start;
    BOOL user;
} StreamDraw8;

// CreateSurfaceEx gives both images and execute buffers a DWORD handle
// in the same DirectDraw local object. Store only the user VA and span.
// An empty image cannot be bound as a texture. Replacing either kind
// invalidates all sampler copies and any previously registered span.
static void register_buffer8(Frame *f, DWORD key, DWORD base, DWORD size)
{
    if (!key) return;
    if (!process_range(base, 0, size)) {
        unsigned slot = *image_link8(f, key);
        if (slot && f->buffers[slot - 1].size) forget8(f, key, 0);
        return;
    }
    RS8Image *image = replace8(f, key);
    if (!image) return;
    f->buffers[image - f->images] = (Buffer8){base, size};
}

static void release_buffer8(Frame *f, DWORD key, DWORD base)
{
    unsigned slot = key ? *image_link8(f, key) : 0;
    if (slot && base && f->buffers[slot - 1].base == base) forget8(f, key, 0);
}

static BOOL stream_range8(Frame *f, DWORD key, DWORD offset, DWORD bytes, DWORD *address)
{
    unsigned slot = key ? *image_link8(f, key) : 0;
    if (!slot) return FALSE;
    const Buffer8 *b = &f->buffers[slot - 1];
    if (!allow(offset, bytes, b->size) || !process_range(b->base, offset, bytes)) return FALSE;
    *address = b->base + offset;
    return TRUE;
}

// The base of an indexed draw can precede the allocation. Apply
// MinIndex before checking the address. Tokens 59/60 count bytes,
// while 52/53 count elements. No pointer to the unused prefix is made.
static BOOL vertex_offset8(DWORD base, DWORD minimum, DWORD stride, BOOL bytes,
                           BOOL indexed, DWORD *result)
{
    if (!stride || stride > RS8_MAX_STRIDE || minimum >= RS8_MAX_VERTICES) return FALSE;
    DWORD bias = minimum * stride;
    if (indexed && (base & 0x80000000u)) {
        DWORD back = 0u - base;
        if (back > (bytes ? bias : minimum)) return FALSE;
        *result = bias - (bytes ? back : back * stride);
    } else {
        if (base > (0x7fffffffu - bias) / (bytes ? 1 : stride)) return FALSE;
        *result = bias + (bytes ? base : base * stride);
    }
    return TRUE;
}

static BOOL send_stream8(Frame *, const StreamDraw8 *);

static BOOL draw_stream8(Frame *f, const Vertices *user, DWORD code, const BYTE *p)
{
    BOOL indexed = code == DRAW_INDEXED || code == DRAW_INDEXED_BYTES;
    // D3DHAL_CLIPPEDTRIANGLEFAN contains a stream-zero byte offset,
    // wireframe edge flags and a triangle count. We accept solid fill
    // only, so the flags do not change the fan's coverage.
    BOOL clipped = code == CLIPPED_FAN;
    BOOL bytes = clipped || code == DRAW_PRIMITIVE_BYTES || code == DRAW_INDEXED_BYTES;
    DWORD kind = clipped ? 6 : wide(p), count = wide(p + (indexed ? 20 : 8)), minimum = 0, first;
    BOOL points = FALSE;
#ifdef RS_XPDM_GPU
    // D3D8 has no indexed point lists.
    points = kind == 1 && !indexed;
#endif
    if ((!points && (kind < 4 || kind > 6)) || !count || count > RS8_MAX_PRIMITIVES ||
        !f->stream.fvf) return FALSE;
    DWORD vertices = points ? count : kind == 4 ? count * 3 : count + 2;
    StreamDraw8 draw = {.count = count, .primitive = points ? RS8_POINTS : kind - 3, .user = f->stream.user};
    if (indexed) {
        DWORD offset = wide(p + 16), span = wide(p + 12);
        minimum = wide(p + 8);
        if (!span || !allow(minimum, span, RS8_MAX_VERTICES) || f->stream.index_size != 2) return FALSE;
        if (!bytes) {
            if (offset > 0x7fffffffu) return FALSE;
            offset *= 2;
        }
        draw.index_bytes = vertices * 2;
        if (!stream_range8(f, f->stream.ib, offset, draw.index_bytes, &draw.indices)) return FALSE;
        draw.step = kind == 4 ? 6 : 2;
        // The host checks each original index against this exact span,
        // with no time gap between validating and consuming the copy.
        draw.start = 0u - minimum;
        vertices = span;
    }
    DWORD stride = f->stream.stride;
    if (vertices > RS8_MAX_VERTICES ||
        !vertex_offset8(wide(clipped ? p : p + 4), minimum, stride, bytes, indexed, &first)) return FALSE;
    draw.bytes = stride * vertices;
    if (draw.user) {
        if (!user || !user->v || !allow(first, draw.bytes, user->bytes) ||
            !process_range(address8(user->v), first, draw.bytes)) return FALSE;
        draw.vertices = address8(user->v) + first;
    } else if (!stream_range8(f, f->stream.vb, first, draw.bytes, &draw.vertices)) return FALSE;
    return send_stream8(f, &draw);
}

static BOOL bind_vertex8(Frame *f, DWORD value)
{
#ifdef RS_XPDM_VS
    if (!set_vertex8(f, value)) return FALSE;
#else
    if (value & 1) return FALSE;
    f->stream.fvf = value;
#endif
    // A null declaration invalidates stream sources. A later FVF
    // must not resurrect a buffer or a previous user pointer.
    if (!value) {
        f->stream.vb = f->stream.stride = 0;
        f->stream.user = FALSE;
    }
    return TRUE;
}

static BOOL streams8(Frame *f, const Vertices *user, DWORD code, DWORD n,
                     const BYTE *data, DWORD *off, DWORD length)
{
    unsigned size;
    switch (code) {
    case SET_VERTEX_SHADER:
    case SET_PIXEL_SHADER: size = 4; break;
    case SET_USER_STREAM:
    case SET_INDICES: size = 8; break;
    case SET_STREAM:
    case DRAW_PRIMITIVE:
    case CLIPPED_FAN:
    case DRAW_PRIMITIVE_BYTES: size = 12; break;
    case DRAW_INDEXED:
    case DRAW_INDEXED_BYTES: size = 24; break;
    default: return FALSE;
    }
    if (!n || n > 65535 || !allow(*off, n * size, length)) return FALSE;
    const BYTE *p = data + *off;
    for (unsigned i = 0; i < n; ++i, p += size) {
        DWORD value = wide(p);
        switch (code) {
        case SET_VERTEX_SHADER:
            if (!bind_vertex8(f, value)) return FALSE;
            break;
        case SET_PIXEL_SHADER:
#ifdef RS_XPDM_PS
            if (!set_pixel8(f, value)) return FALSE;
#else
            if (value) return FALSE;
#endif
            break;
        case SET_STREAM:
        case SET_USER_STREAM:
            if (value || wide(p + size - 4) > RS8_MAX_STRIDE) return FALSE;
            f->stream.user = code == SET_USER_STREAM;
            f->stream.vb = f->stream.user ? 0 : wide(p + 4);
            f->stream.stride = wide(p + size - 4);
            break;
        case SET_INDICES:
            if (value && wide(p + 4) != 2) return FALSE;
            f->stream.ib = value;
            f->stream.index_size = wide(p + 4);
            break;
        default:
            if (!draw_stream8(f, user, code, p)) return FALSE;
        }
    }
    *off += n * size;
    return TRUE;
}
