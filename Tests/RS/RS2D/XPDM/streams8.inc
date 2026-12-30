/* Fixed-function Direct3D 8 streams. As with commands8.inc, everything
 * except pinning is testable without Win32 headers or a running guest.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
enum {
    SET_VERTEX_SHADER = 47, SET_STREAM = 49, SET_USER_STREAM = 50, SET_INDICES = 51,
    DRAW_PRIMITIVE = 52, DRAW_INDEXED = 53, SET_PIXEL_SHADER = 56,
    CLIPPED_FAN = 58, DRAW_PRIMITIVE_BYTES = 59, DRAW_INDEXED_BYTES = 60,
    SET_STREAM2 = 80, SET_FREQUENCY9 = 95
};

typedef struct {
    DWORD vertices, bytes, indices, index_bytes;
    DWORD count, primitive, step, start;
    BOOL user;
#ifdef RS_XPDM_GPU
    DWORD packed_stride;
#endif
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
// the stream byte offset and MinIndex before checking the address.
// Tokens 59/60 count bytes and 52/53 count elements. Do not form a
// pointer to the unused prefix.
static BOOL vertex_offset8(DWORD offset, DWORD base, DWORD minimum, DWORD stride, BOOL bytes,
                           BOOL indexed, DWORD *result)
{
#ifdef RS_XPDM_INDEX32
    if (!stride || stride > RS8_MAX_STRIDE || minimum >= RS8_INDEX32_VERTICES) return FALSE;
#else
    if (!stride || stride > RS8_MAX_STRIDE || minimum >= RS8_MAX_VERTICES) return FALSE;
#endif
    DWORD bias = minimum * stride, unit = bytes ? 1 : stride;
    if (!allow(offset, bias, 0x7fffffffu)) return FALSE;
    bias += offset;
    if (indexed && (base & 0x80000000u)) {
        DWORD back = 0u - base;
        if (back > bias / unit) return FALSE;
        *result = bias - back * unit;
    } else {
        if (base > (0x7fffffffu - bias) / unit) return FALSE;
        *result = bias + base * unit;
    }
    return TRUE;
}

static BOOL send_stream8(Frame *, const StreamDraw8 *);

#ifdef RS_XPDM_GPU
static BOOL set_decl9(Frame *, DWORD);

// The two high bits distinguish mesh count and instance-data divisor.
// Keep zero-initialized contexts on ordinary per-vertex addressing.
static BOOL frequencies9(Frame *f, const BYTE *p, unsigned n)
{
    if (!f->vs20) return FALSE;
    for (unsigned j = 0; j < n; ++j) {
        DWORD stream = wide(p + 8*j), value = wide(p + 8*j + 4);
        if (stream >= RS8_STREAMS) return FALSE;
        if (value == 1) continue;
        DWORD count = value & 0x3fffffffu;
        if (!count || (value >> 30) != (stream ? 2u : 1u) ||
            (!stream && count > RS8_MAX_PRIMITIVES)) return FALSE;
    }
    for (unsigned j = 0; j < n; ++j, p += 8) {
        DWORD value = wide(p + 4);
        if (!scalar_state8(f, &f->frequency[wide(p)], value == 1 ? 0 : value & 0x3fffffffu)) return FALSE;
    }
    return TRUE;
}

// Byte-indexed draws use the runtime's single,
// transformed stream. For ordinary 52/53 commands, derive a separate
// source span per used stream, including a repeated (zero-stride) value.
static BOOL gather_streams9(Frame *f, const Vertices *user, StreamDraw8 *draw,
                            DWORD base, DWORD minimum, DWORD vertices, DWORD instances)
{
    RS8Gather *g = &f->gather;
    unsigned extent[RS8_STREAMS] = {0}, packed = 0;
    DWORD step[RS8_STREAMS] = {0}, origin[RS8_STREAMS];
    unsigned extra = f->vertex_blend == 255 ? rs8_tween_fields(f->tween_layout) : 0;
    if ((!f->vs20 && !f->tween_layout) || !g->count || g->count > RS8_FIELDS - extra) return FALSE;
    for (unsigned j = 0; j < g->count + extra; ++j) {
        const RS8Field *part = &g->field[j];
        unsigned high = part->offset + part->size;
        if (high > extent[part->stream]) extent[part->stream] = high;
        if (j < g->count) packed += part->size;
    }
    if (!packed || packed > RS8_MAX_STRIDE) return FALSE;
    for (unsigned i = 0; i < RS8_STREAMS; ++i) {
        RS8Source *s = &g->source[i];
        *s = (RS8Source){0};
        if (!extent[i]) continue;
        Stream9 binding = i ? f->additional[i-1] : (Stream9){f->stream.vb, f->stream.offset, f->stream.stride};
        DWORD first = binding.offset, address, last = vertices - 1;
        if (binding.stride && binding.stride < extent[i]) return FALSE;
        if (i && f->frequency[i]) {
            // Instance streams ignore BaseVertexIndex and MinVertexIndex.
            // Validate the final record before submitting the first draw.
            if (!instances) return FALSE;
            last = (instances - 1) / f->frequency[i];
            step[i] = binding.stride;
        } else if (binding.stride &&
                   !vertex_offset8(first, base, minimum, binding.stride, FALSE, draw->indices != 0, &first))
            return FALSE;
        DWORD bytes = last * binding.stride + extent[i];
        if (draw->user) {
            // DrawPrimitiveUP can use a packed fixed-function layout,
            // but its memory covers only stream zero in this DP2 call.
            if (i || !user || !user->v || !allow(first, bytes, user->bytes) ||
                !process_range(address8(user->v), first, bytes)) return FALSE;
            address = address8(user->v) + first;
        } else if (!stream_range8(f, binding.vb, first, bytes, &address)) return FALSE;
        *s = (RS8Source){address, bytes, binding.stride};
        if (step[i]) {
            origin[i] = address;
            *s = (RS8Source){address, extent[i], 0};
        }
    }
    draw->packed_stride = packed;
    draw->vertices = address8(g);
    draw->bytes = packed * vertices;
    if (instances) {
        // Each synchronous submission sees only the record for this
        // instance. The host already knows how to repeat stride zero.
        for (DWORD j = 0; j < instances; ++j) {
            for (unsigned i = 1; i < RS8_STREAMS; ++i)
                if (step[i]) g->source[i].base = origin[i] + (j / f->frequency[i]) * step[i];
            if (!send_stream8(f, draw)) return FALSE;
        }
        return TRUE;
    }
    return send_stream8(f, draw);
}
#endif

static BOOL draw_stream8(Frame *f, const Vertices *user, DWORD code, const BYTE *p)
{
    BOOL indexed = code == DRAW_INDEXED || code == DRAW_INDEXED_BYTES;
    // D3DHAL_CLIPPEDTRIANGLEFAN contains a stream-zero byte offset,
    // wireframe edge flags and a triangle count. We accept solid fill
    // only, so the flags do not change the fan's coverage.
    BOOL clipped = code == CLIPPED_FAN;
    BOOL bytes = clipped || code == DRAW_PRIMITIVE_BYTES || code == DRAW_INDEXED_BYTES;
    DWORD kind = clipped ? 6 : wide(p), count = wide(p + (indexed ? 20 : 8)), minimum = 0, first;
    BOOL points = FALSE, lines = FALSE;
#ifdef RS_XPDM_GPU
    // D3D8 has no indexed point lists.
    points = kind == 1 && !indexed;
    lines = (kind == 2 || kind == 3) && f->lines;
#endif
    if ((!points && !lines && (kind < 4 || kind > 6)) || !count || count > RS8_MAX_PRIMITIVES ||
        !f->stream.fvf) return FALSE;
    DWORD vertices = points ? count : kind == 2 ? count * 2 : kind == 3 ? count + 1 :
                     kind == 4 ? count * 3 : count + 2;
    DWORD primitive = points ? RS8_POINTS : kind == 2 ? RS8_LINES : kind == 3 ? RS8_LINE_STRIP : kind - 3;
    StreamDraw8 draw = {.count = count, .primitive = primitive, .user = f->stream.user};
    if (indexed) {
        DWORD offset = wide(p + 16), span = wide(p + 12);
        minimum = wide(p + 8);
#ifdef RS_XPDM_INDEX32
        DWORD width = f->stream.index_size;
        if (!span || (width != 2 && !(width == 4 && f->index32)) ||
            !allow(minimum, span, width == 4 ? RS8_INDEX32_VERTICES : RS8_MAX_VERTICES)) return FALSE;
#else
        const DWORD width = 2;
        if (!span || !allow(minimum, span, RS8_MAX_VERTICES) || f->stream.index_size != 2) return FALSE;
#endif
        if (!bytes) {
            if (offset > 0xffffffffu / width) return FALSE;
            offset *= width;
        }
        draw.index_bytes = vertices * width;
        if (!stream_range8(f, f->stream.ib, offset, draw.index_bytes, &draw.indices)) return FALSE;
        draw.step = kind == 2 ? 4 : kind == 4 ? 6 : 2;
#ifdef RS_XPDM_INDEX32
        if (width == 4) draw.step *= 2;
#endif
        // The host checks each original index against this exact span,
        // with no time gap between validating and consuming the copy.
        draw.start = 0u - minimum;
        vertices = span;
    }
#ifdef RS_XPDM_INDEX32
    if (!indexed && vertices > RS8_MAX_VERTICES) return FALSE;
#else
    if (vertices > RS8_MAX_VERTICES) return FALSE;
#endif
#ifdef RS_XPDM_GPU
    // NT5 software VP expands the instances itself. It can deliver the
    // frequency setters *after* the resulting draws. With CLIPTLVERTS
    // the next XYZRHW draw can also be an ordinary indexed VB command.
    // Do not treat a vertex shader handle as FVF, and keep the original
    // frequencies for the next mesh, including a state-block restore.
    BOOL transformed = !f->active_vs && (f->stream.fvf & 14) == 4;
    DWORD instances = bytes || transformed ? 0 : f->frequency[0];
    if (instances && (!indexed || draw.user || !f->active_vs ||
        instances > RS8_MAX_PRIMITIVES / count)) return FALSE;
    if (f->gather.count && !bytes)
        return gather_streams9(f, user, &draw, wide(p + 4), minimum, vertices, instances);
#endif
    DWORD stride = f->stream.stride;
    if (!vertex_offset8(f->stream.offset, wide(clipped ? p : p + 4), minimum,
                        stride, bytes, indexed, &first)) return FALSE;
    draw.bytes = stride * vertices;
    if (draw.user) {
        if (!user || !user->v || !allow(first, draw.bytes, user->bytes) ||
            !process_range(address8(user->v), first, draw.bytes)) return FALSE;
        draw.vertices = address8(user->v) + first;
    } else if (!stream_range8(f, f->stream.vb, first, draw.bytes, &draw.vertices)) return FALSE;
#ifdef RS_XPDM_GPU
    for (DWORD i = 1; i < instances; ++i)
        if (!send_stream8(f, &draw)) return FALSE;
#endif
    return send_stream8(f, &draw);
}

static BOOL bind_vertex8(Frame *f, DWORD value)
{
#ifdef RS_XPDM_VS
    if (!set_vertex8(f, value)) return FALSE;
#ifdef RS_XPDM_GPU
    f->function = NULL;
    f->declaration = 0;
    f->tween_layout = f->gather.count = 0;
    if (f->active_vs && f->active_vs->fvf && (f->active_vs->code.input[15] || f->active_vs->normal2))
        f->tween_layout = tween_layout8(f->active_vs, &f->gather);
    if (!value) for (unsigned i = 0; i < RS8_STREAMS - 1; ++i) f->additional[i] = (Stream9){0};
#endif
#else
    if (value & 1) return FALSE;
    f->stream.fvf = value;
#endif
    // A null declaration invalidates stream sources. A later FVF
    // must not resurrect a buffer or a previous user pointer.
    if (!value) {
        f->stream.vb = f->stream.stride = f->stream.offset = 0;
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
#ifdef RS_XPDM_GPU
    case SET_STREAM2: size = 16; break;
    case SET_FREQUENCY9: size = 8; break;
#endif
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
#ifdef RS_XPDM_GPU
    if (code == SET_FREQUENCY9) {
        if (!frequencies9(f, p, n)) return FALSE;
        *off += n * 8;
        return TRUE;
    }
#endif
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
#ifdef RS_XPDM_GPU
        case SET_STREAM2:
            if (wide(p + 4) && wide(p + 8) >= 0x7fff0000u) return FALSE;
            // Fall through, with a byte offset before the stride.
#endif
        case SET_STREAM:
        case SET_USER_STREAM:
            if (wide(p + size - 4) > RS8_MAX_STRIDE) return FALSE;
            if (value) {
#ifdef RS_XPDM_GPU
                if (f->vs20 && value < RS8_STREAMS && code != SET_USER_STREAM) {
                    DWORD vb = wide(p + 4);
                    f->additional[value-1] = (Stream9){vb, code == SET_STREAM2 && vb ? wide(p+8) : 0,
                                                       wide(p + size - 4)};
                    break;
                }
#endif
                return FALSE;
            }
            f->stream.user = code == SET_USER_STREAM;
            f->stream.vb = f->stream.user ? 0 : wide(p + 4);
            f->stream.offset = code == SET_STREAM2 && f->stream.vb ? wide(p + 8) : 0;
            f->stream.stride = wide(p + size - 4);
#ifdef RS_XPDM_GPU
            if (f->vs20 && (f->declaration & 1) && !set_decl9(f, f->declaration)) return FALSE;
#endif
            break;
        case SET_INDICES:
            if (value && wide(p + 4) != 2
#ifdef RS_XPDM_INDEX32
                && !(wide(p + 4) == 4 && f->index32)
#endif
            ) return FALSE;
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
