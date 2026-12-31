/* Voodoo2 §§5.69–85 and 11.3.6. Packet 3 supplies vertices instead of
 * CPU-computed start values and derivatives. This lab uses the 12.4 grid
 * and exact integer plane division, not a model of the CVG floating ALU.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_SETUP_H
#define RS_V2_SETUP_H

enum {
    V2_P3_RGB = 1 << 10, V2_P3_A = 1 << 11, V2_P3_Z = 1 << 12,
    V2_P3_WB = 1 << 13, V2_P3_W0 = 1 << 14, V2_P3_ST = 1 << 15,
    V2_P3_FAN = 1 << 22, V2_P3_CULL = 1 << 23, V2_P3_NEG = 1 << 24,
    V2_P3_FIXED_SIGN = 1 << 25, V2_P3_PACKED = 1 << 28
};

static unsigned v2_vertex_size(uint32_t h)
{
    /* Support global W and local W0 (which overrides W for both TMUs).
       Reject independent TMU1 planes and reserved bits. */
    if (h & (0x0c000000u | (0xfffu << 10 & ~(V2_P3_RGB | V2_P3_A | V2_P3_Z |
                                          V2_P3_WB | V2_P3_W0 | V2_P3_ST)))) return 0;
    unsigned n = 2 + !!(h & V2_P3_Z) + 2 * !!(h & V2_P3_ST);
    n += !!(h & V2_P3_WB) + !!(h & V2_P3_W0);
    if (h & V2_P3_PACKED) return n + !!(h & (V2_P3_RGB | V2_P3_A));
    return n + 3 * !!(h & V2_P3_RGB) + !!(h & V2_P3_A);
}

static bool v2_float_word(const V2Card *c, unsigned *i, int scale, int lo, int hi, int32_t *value)
{
    uint32_t word = v2_command(c, (*i)++);
    if ((word & 0x7f800000) == 0x7f800000) return false;
    float f;
    _Static_assert(sizeof(f) == sizeof(word), "IEEE 754 binary32");
    memcpy(&f, &word, 4);
    double v = (double)f * scale;
    if (!(v >= lo && v <= hi)) return false;
    *value = (int32_t)v;
    return true;
}

// Four 8.12 colour components fit in the three original words.
// Keep both saved continuation vertices and every following offset
// unchanged. Older zero-extended RGB triples have no alpha bits.
static inline int32_t v2_setup_value(const V2Vertex *v, unsigned k)
{
    if (k == 8) return ((uint32_t)v->value[0] >> 20 & 1023) |
                       (((uint32_t)v->value[1] >> 20 & 1023) << 10);
    return k < 2 ? v->value[k] & 0xfffff : v->value[k];
}

static bool v2_vertex(const V2Card *c, unsigned *i, uint32_t h, V2Vertex *v)
{
    if (!v2_float_word(c, i, 16, INT16_MIN, INT16_MAX, &v->at.x) ||
        !v2_float_word(c, i, 16, INT16_MIN, INT16_MAX, &v->at.y)) return false;
    int32_t alpha = 0;
    if (h & V2_P3_PACKED) {
        if (h & (V2_P3_RGB | V2_P3_A)) {
            unsigned argb = v2_command(c, (*i)++);
            if (h & V2_P3_A) alpha = (argb >> 24) << 12;
            for (int k = 0; k < 3; k++) v->value[k] = ((argb >> (16 - 8*k)) & 255) << 12;
        }
    } else {
        if (h & V2_P3_RGB) for (int k = 0; k < 3; k++)
            if (!v2_float_word(c, i, 4096, 0, 255 << 12, &v->value[k])) return false;
        if ((h & V2_P3_A) && !v2_float_word(c, i, 4096, 0, 255 << 12, &alpha)) return false;
    }
    v->value[0] |= (alpha & 1023) << 20;
    v->value[1] |= (alpha >> 10) << 20;
    if ((h & V2_P3_Z) && !v2_float_word(c, i, 4096, 0, 65535 << 12, &v->value[3])) return false;
    if (h & V2_P3_WB) {
        if (!v2_float_word(c, i, 1 << 30, INT32_MIN, INT32_MAX, &v->value[7])) return false;
        v->value[6] = v->value[7];  // W0, if present, overrides only the texture iterator
    }
    if ((h & V2_P3_W0) && !v2_float_word(c, i, 1 << 30, INT32_MIN, INT32_MAX, &v->value[6])) return false;
    if (h & V2_P3_ST) for (int k = 4; k < 6; k++)
        if (!v2_float_word(c, i, 1 << 18, INT32_MIN, INT32_MAX, &v->value[k])) return false;
    return true;
}

static bool v2_setup_triangle(V2Card *c, uint32_t h, const V2Vertex *third)
{
    V2Fifo *q = &c->fifo;
    const V2Vertex *first = q->previous, *second = first+1;
    V2Point a = first->at, b = second->at, d = third->at;
    int64_t area = v2_side(a, b, d);
    if (!area) {
        ++q->degenerate;
        return true;
    }
    if (h & V2_P3_CULL) {
        bool negative = !!(h & V2_P3_NEG);
        if (!(h & (V2_P3_FIXED_SIGN | V2_P3_FAN)) && (q->vertices & 1)) negative = !negative;
        if ((area < 0) == negative) {
            ++q->culled;
            return true;
        }
    }
    static const unsigned param[] = {V2_RED, V2_RED+4, V2_RED+8, V2_Z, V2_S, V2_T, V2_W, V2_W, V2_A};
    static const unsigned flags[] = {V2_P3_RGB, V2_P3_RGB, V2_P3_RGB, V2_P3_Z, V2_P3_ST,
                                     V2_P3_ST, V2_P3_WB | V2_P3_W0, V2_P3_WB, V2_P3_A};
    int32_t gx[sizeof(param)/sizeof(*param)], gy[sizeof(param)/sizeof(*param)];
    for (unsigned k = 0; k < sizeof(param)/sizeof(*param); ++k) {
        if (!(h & flags[k])) continue;
        int64_t start = v2_setup_value(first,k);
        int64_t u = v2_setup_value(second,k) - start, v = v2_setup_value(third,k) - start;
        int64_t x = (u * (d.y-a.y) - v * (b.y-a.y)) * 16 / area;
        int64_t y = (v * (b.x-a.x) - u * (d.x-a.x)) * 16 / area;
        // Snapping to 12.4 coordinates can collapse a finite input to a
        // sliver with an unrepresentable slope. Cull just this primitive
        // rather than leaving a valid stream permanently blocked behind it.
        if (x < INT32_MIN || x > INT32_MAX || y < INT32_MIN || y > INT32_MAX) {
            ++q->degenerate;
            return true;
        }
        gx[k] = (int32_t)x;
        gy[k] = (int32_t)y;
    }
    for (unsigned k = 0; k < sizeof(param)/sizeof(*param); ++k) {
        if (!(h & flags[k])) continue;
        if (k == 7) {
            c->fbi_w[0] = first->value[k];
            c->fbi_w[1] = gx[k];
            c->fbi_w[2] = gy[k];
            continue;
        }
        uint32_t *plane = c->reg + param[k]/4;
        plane[0] = (uint32_t)v2_setup_value(first,k);
        plane[8] = (uint32_t)gx[k];
        plane[16] = (uint32_t)gy[k];
    }
    const V2Point p[3] = {a,b,d};
    for (int i = 0; i < 3; ++i) {
        c->reg[V2_AX/4 + i*2] = (uint16_t)p[i].x;
        c->reg[V2_AX/4 + i*2+1] = (uint16_t)p[i].y;
    }
    return v2_draw(c, true, area < 0 ? 0x80000000u : 0);
}

static bool v2_packet3(V2Card *c, uint32_t h)
{
    V2Fifo *q = &c->fifo;
    unsigned command = (h >> 3) & 7, n = (h >> 6) & 15, cursor = 1;
    unsigned setup = h & 0x03fffc00u;
    if (command == 2 && (!q->vertices || q->setup != setup)) return false;
    V2Vertex vertices[15] = {0};
    for (unsigned i = 0; i < n; ++i)
        if (!v2_vertex(c, &cursor, h, vertices+i)) return false;
    q->setup = setup;
    if (command != 2) q->vertices = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (command == 0 && !(i % 3)) q->vertices = 0;
        if (q->vertices < 2) q->previous[q->vertices] = vertices[i];
        else {
            if (!v2_setup_triangle(c, h, vertices+i)) return false;
            if (!(h & V2_P3_FAN)) q->previous[0] = q->previous[1];
            q->previous[1] = vertices[i];
        }
        q->vertices++;
    }
    if (!command) q->vertices = 0;
    return true;
}

#endif
