// Pack large draws in submission order, without holding guest
// pages past DP2. A GPU failure can replay every draw, including blends,
// because the visible board state is committed only after completion.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

typedef struct {
    RS8Workspace map;
    RS8Region region;
    V2Card *chip;
    V2Surface view[2];
    unsigned materials, used, width, height;
} RS8Queue;

static RS8Queue rs8_queue;
static bool rs8_pending(void) { return rs8_queue.region.faces != 0; }

static void rs8_replay(const RS8Queue *a)
{
    RS8Packet q = {.cards = a->region.cards, .width = a->width, .height = a->height};
    RS8Target r = {.chip = a->chip, .ram = a->map.textures, .q = &q};
    for (unsigned i = 0; i < q.cards; ++i) r.view[i] = a->view[i];
    for (unsigned i = 0; i < a->region.faces; ++i) {
        const RS8Face *face = a->map.faces + i;
        const RS8Material *m = a->map.materials + face->material;
        q.style = m->style;
        q.image = m->image;
        rs8_triangle(&r, face->v);
    }
}

static void rs8_plane(const RS8Queue *a, bool write)
{
    const RS8Region *p = &a->region;
    for (unsigned row = 0; row < p->height; ++row) {
        unsigned y = p->top + row, slot = y & (p->cards - 1);
        const V2Surface *s = a->view + slot;
        V2Card *c = a->chip + slot;
        uint16_t *color = c->frame + v2_index(s, c->front ^ 1, p->left, y);
        uint16_t *depth = c->frame + v2_index(s, 2, p->left, y);
        uint32_t *pair = a->map.plane + p->width * row;
        if (write) {
            for (unsigned x = 0; x < p->width; ++x) {
                color[x] = (uint16_t)pair[x];
                depth[x] = (uint16_t)(pair[x] >> 16);
            }
        } else for (unsigned x = 0; x < p->width; ++x)
            pair[x] = color[x] | ((uint32_t)depth[x] << 16);
    }
}

static void rs8_flush(void)
{
    RS8Queue *a = &rs8_queue;
    if (!rs8_pending()) return;
    uint32_t stats[RS8_METRICS];
    rs8_plane(a, false);
    if (rs8_metal_run(&a->region, stats)) {
        rs8_plane(a, true);
        for (unsigned i = 0; i < a->region.cards; ++i) {
            V2Card *c = a->chip + i;
            unsigned pixels = stats[i], z = stats[i + 2], alpha = stats[i + 4];
            c->triangles += a->region.faces;
            c->fragments += pixels;
            c->rejected += z;
            v2_count(c, V2_TRI_OUT, a->region.faces);
            v2_count_pixels(c, pixels + z + alpha, z, pixels);
            v2_count(c, V2_ALPHA_FAIL, alpha);
        }
    } else rs8_replay(a);
    *a = (RS8Queue){0};
}

// A DP2 draw may refer to a mutable surface, even at exactly the same
// guest address. Share the last immutable snapshot only on a full byte
// match, including row padding and all mip levels.
static bool rs8_same_image(const RS8Queue *a, const RS8Target *r, const unsigned *sizes)
{
    if (!a->materials) return false;
    const RS8Image *old = &a->map.materials[a->materials - 1].image;
    const RS8Image *img = &r->q->image;
    if (old->width != img->width || old->height != img->height ||
        old->format != img->format || old->levels != img->levels) return false;
    for (unsigned j = 0; j < img->levels; ++j)
        if (old->pitch[j] != img->pitch[j] ||
            memcmp(a->map.textures + old->offset[j], r->ram + img->offset[j], sizes[j])) return false;
    return true;
}

// Very small primitives stay on the CPU. The bounded
// rectangle also makes each signed edge product exact in a Metal int.
static bool rs8_enqueue(const RS8Target *r, const RS8Vertex *vertices)
{
    const RS8Packet *q = r->q;
    if (v2_unavailable || !q->count || q->count > 8) return false;
    int x0 = (int)q->width, y0 = (int)q->height, x1 = 0, y1 = 0;
    unsigned area[8];
    uint64_t covered = 0;
    for (unsigned i = 0; i < q->count; ++i) {
        const RS8Vertex *v = vertices + 3*i;
        V2Point p[3];
        for (unsigned j = 0; j < 3; ++j) {
            if (v[j].rw < 0x1p-20f || v[j].rw > 0x1p20f ||
                (v[j].u && fabsf(v[j].u) < 0x1p-28f) || (v[j].v && fabsf(v[j].v) < 0x1p-28f) ||
                v[j].x < -256 || v[j].y < -256 ||
                v[j].x > 1280 || v[j].y > 1024) return false;
            p[j] = (V2Point){(int)(v[j].x * 16), (int)(v[j].y * 16)};
            if (p[j].x / 16 < x0) x0 = p[j].x / 16;
            if (p[j].y / 16 < y0) y0 = p[j].y / 16;
            if ((p[j].x + 15) / 16 > x1) x1 = (p[j].x + 15) / 16;
            if ((p[j].y + 15) / 16 > y1) y1 = (p[j].y + 15) / 16;
        }
        area[i] = (unsigned)v2_side(p[0], p[1], p[2]);
        covered += area[i];
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)q->width) x1 = (int)q->width;
    if (y1 > (int)q->height) y1 = (int)q->height;
    unsigned threshold = rs8_pending() ? 16384 : 65536;
    if (covered < threshold * 512u || (x1 - x0) * (y1 - y0) < (int)threshold) return false;
    const RS8Image *image = &q->image;
    unsigned sizes[RS8_LODS], bytes = 0;
    for (unsigned j = 0; j < image->levels; ++j) {
        unsigned h = image->height >> j;
        sizes[j] = image->pitch[j] * (h ? h : 1);
        bytes += (sizes[j] + 3) & ~3u;
    }
    if (bytes > RS8_SNAPSHOT) return false;
    RS8Queue *a = &rs8_queue;
    RS8Region *b = &a->region;
    if (rs8_pending() && (a->chip != r->chip || b->cards != q->cards || a->width != q->width ||
        a->height != q->height || RS8_GROUP - b->faces < q->count)) rs8_flush();
    bool reuse = bytes && rs8_same_image(a, r, sizes);
    if (!reuse && bytes > RS8_SNAPSHOT - a->used) rs8_flush();
    if (!rs8_pending()) {
        if (!rs8_metal_map(&a->map)) return false;
        b->cards = q->cards;
        a->chip = r->chip;
        a->width = q->width;
        a->height = q->height;
        for (unsigned i = 0; i < q->cards; ++i) a->view[i] = r->view[i];
    } else {
        if (x0 > (int)b->left) x0 = (int)b->left;
        if (y0 > (int)b->top) y0 = (int)b->top;
        if (x1 < (int)(b->left + b->width)) x1 = (int)(b->left + b->width);
        if (y1 < (int)(b->top + b->height)) y1 = (int)(b->top + b->height);
    }
    b->left = (unsigned)x0;
    b->top = (unsigned)y0;
    b->width = (unsigned)(x1 - x0);
    b->height = (unsigned)(y1 - y0);
    unsigned index = a->materials++;
    RS8Material *m = a->map.materials + index;
    m->style = q->style;
    m->image = reuse ? m[-1].image : *image;
    if (!reuse) for (unsigned j = 0; j < image->levels; ++j) {
        memcpy(a->map.textures + a->used, r->ram + image->offset[j], sizes[j]);
        m->image.offset[j] = a->used;
        a->used += (sizes[j] + 3) & ~3u;
    }
    for (unsigned i = 0; i < q->count; ++i) {
        RS8Face *face = a->map.faces + b->faces++;
        memcpy(face->v, vertices + 3*i, sizeof(face->v));
        face->material = index;
        face->inverse = 1.f / (float)area[i];
        face->lod = rs8_lod(image, face->v, 256.f * face->inverse);
    }
    return true;
}
