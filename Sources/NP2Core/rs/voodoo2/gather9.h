// Assemble DDI 9 attributes on the host. No per-draw user allocation
// or repacking loop in the NT kernel. Only the descriptor itself may be
// in the upper half of the address space. Indices and every input field
// still go through the normal checked user-page path.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
typedef struct {
    ND2 *d;
    const uint8_t *page;
    unsigned base;
    RS8Gather gather;
    struct { const uint8_t *page; unsigned base; } cache[RS8_STREAMS];
} RS8Reader;

static bool rs8_vertex_range(const RS8Packet *q)
{
    return q->vertices >> 31 ? q->vertices <= UINT32_MAX - (sizeof(RS8Gather) - 1) :
                               rs8_range(q->vertices, q->bytes);
}

static bool rs8_gather_open(RS8Reader *r, const RS8Packet *q)
{
    ND2 request = *r->d;
    request.state.address = q->vertices;
    RS8Gather *g = &r->gather;
    if (!request.gpu || !(q->vertices >> 31) || !rs8_vertex_range(q) ||
        !q->stride || q->stride > RS8_MAX_STRIDE || q->bytes % q->stride ||
        !q->bytes || q->bytes / q->stride > RS8_MAX_VERTICES ||
        !nd2_request(&request, g, sizeof *g)) {
        g->count = 0;
        return false;
    }
    // A nonzero count is also the lazy reader's ready flag.
    unsigned count = g->count;
    g->count = 0;
    if (!count || count > RS8_FIELDS) return false;
    unsigned packed = 0, last = q->bytes / q->stride - 1;
    for (unsigned i = 0; i < count; ++i) {
        const RS8Field *f = &g->field[i];
        if (f->stream >= RS8_STREAMS || !f->size || f->size > 16 || (f->size & 3) ||
            f->offset > RS8_MAX_STRIDE - f->size) return false;
        const RS8Source *s = &g->source[f->stream];
        unsigned end = f->offset + f->size;
        if (s->stride > RS8_MAX_STRIDE || (s->stride && end > s->stride) ||
            last * s->stride + end > s->bytes || !rs8_range(s->base, s->bytes)) return false;
        packed += f->size;
    }
    if (packed != q->stride) return false;
    g->count = count;
    return true;
}

static bool rs8_gather_vertex(RS8Reader *r, unsigned index, uint8_t *out)
{
    const RS8Gather *g = &r->gather;
    for (unsigned i = 0; i < g->count; ++i) {
        const RS8Field *f = &g->field[i];
        unsigned k = f->stream;
        const RS8Source *s = &g->source[k];
        unsigned addr = s->base + index * s->stride + f->offset, off = addr & (ND2_PAGE - 1);
        if (off + f->size <= ND2_PAGE) {
            if (!r->cache[k].page || r->cache[k].base != addr - off) {
                r->cache[k].base = addr - off;
                r->cache[k].page = r->d->page(r->d->context, addr - off, false);
                if (!r->cache[k].page) return false;
            }
            memcpy(out, r->cache[k].page + off, f->size);
        } else if (!rs8_copy_pages(r->d, out, addr, f->size)) return false;
        out += f->size;
    }
    return true;
}

// For parallel geometry and indexed Metal, materialize only the requested
// subrange in the existing immutable snapshot before returning to NT.
static bool rs8_copy_vertices(ND2 *d, void *dst, const RS8Packet *q, unsigned offset, unsigned length)
{
    if (offset > q->bytes || length > q->bytes - offset) return false;
    if (!(q->vertices >> 31)) return rs8_copy_pages(d, dst, q->vertices + offset, length);
    RS8Reader r = {.d = d};
    if (!rs8_gather_open(&r, q) || offset % q->stride || length % q->stride) return false;
    unsigned first = offset / q->stride;
    for (unsigned i = 0; i < length; i += q->stride)
        if (!rs8_gather_vertex(&r, first++, (uint8_t *)dst + i)) return false;
    return true;
}
