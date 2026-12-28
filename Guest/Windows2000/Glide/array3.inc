/* Consume pointer lists and strided arrays using a single assembler.
 * All output is converted to window-space Glide 2 vertices.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL can_draw3(unsigned stride)
{
    const Transform3 *tr = &g.state.transform;
    unsigned need = (1u << P_XY) | (tr->clip ? 1u << P_W : 0);
    return g.dev && !g.locked && (tr->layout.enabled & need) == need &&
           layout_fits3(&tr->layout, stride);
}

static BOOL project3(const Vertex3 *v, Vertex2 *out)
{
    const TextureSource *image = g.state.image;
    unsigned aspect = image[0].bound ? image[0].layout.aspect : 3;
    unsigned second = image[1].bound ? image[1].layout.aspect : 3;
    return window3(&g.state.transform, aspect, second, v, out);
}

static void triangle3_edges(const Vertex3 *a, const Vertex3 *b, const Vertex3 *c, unsigned edges)
{
    ++g.incoming;
    Vertex3 polygon[MAX_CLIP3];
    polygon[0] = *a;
    polygon[1] = *b;
    polygon[2] = *c;
    unsigned count = 3;
    if (g.state.transform.clip) count = edges ? clip_edges3(polygon,&edges) : clip_triangle3(polygon);
    Vertex2 v[3];
    if (count < 3 || !project3(polygon, v) || !project3(polygon+1, v+1)) return;
    for (unsigned i = 2; i < count; ++i) {
        if (!project3(polygon+i, v+2)) return;
        unsigned mask = edges ? aa_fan(edges,i,count) : 0;
        if (triangle_edges(v,v+1,v+2,mask,FALSE)) ++g.submitted;
        v[1] = v[2];
    }
}

static void triangle3(const Vertex3 *a, const Vertex3 *b, const Vertex3 *c)
{
    triangle3_edges(a,b,c,(g.ordered & AA_TRIANGLES) ? 7 : 0);
}

static void point3(const Vertex3 *v)
{
    if (g.state.transform.clip)
        for (unsigned k = 0; k < 6; ++k) if (distance3(v, k) < 0) return;
    Vertex2 p;
    if (project3(v, &p)) {
        if (g.ordered & AA_POINTS) aa_point(&p);
        else draw_point(&p);
        ++g.points;
    }
}

static void line3(Vertex3 a, Vertex3 b)
{
    if (g.state.transform.clip && !clip_line3(&a, &b)) return;
    Vertex2 v, w;
    if (project3(&a, &v) && project3(&b, &w)) {
        if (g.ordered & AA_LINES) aa_line(&v,&w);
        else draw_line(&v,&w);
        ++g.lines;
    }
}

void WINAPI grDrawTriangle(const void *a, const void *b, const void *c)
{
    if (!a || !b || !c || !can_draw3(65536)) return;
    const Transform3 *s = &g.state.transform;
    Vertex3 v = decode3(s, a), w = decode3(s, b), u = decode3(s, c);
    triangle3(&v, &w, &u);
}

// Explicit edge selection is independent of grEnable(GR_AA_ORDERED).
void WINAPI grAADrawTriangle(const void *a, const void *b, const void *c, BOOL ab, BOOL bc, BOOL ca)
{
    if (!a || !b || !c || !can_draw3(65536)) return;
    const Transform3 *s = &g.state.transform;
    Vertex3 v = decode3(s,a), w = decode3(s,b), u = decode3(s,c);
    triangle3_edges(&v,&w,&u,aa_edges(ab,bc,ca));
}

void WINAPI grDrawLine(const void *a, const void *b)
{
    if (!a || !b || !can_draw3(65536)) return;
    line3(decode3(&g.state.transform, a), decode3(&g.state.transform, b));
}

void WINAPI grDrawPoint(const void *a)
{
    if (!a || !can_draw3(65536)) return;
    Vertex3 v = decode3(&g.state.transform, a);
    point3(&v);
}

enum { POINTS3, LINE_STRIP3, LINES3, POLYGON3, STRIP3, FAN3, TRIANGLES3, MORE_STRIP3, MORE_FAN3 };

static void draw_array3(unsigned mode, unsigned count, const void *data, unsigned stride, BOOL pointers)
{
    if (!data || !count || !stride || mode > MORE_FAN3 || count > 0x7fffffffu / stride ||
        !can_draw3(pointers ? 65536 : stride)) return;
    if (mode == MORE_STRIP3 || mode == MORE_FAN3) {
        mode = mode == MORE_STRIP3 ? STRIP3 : FAN3;
        if (!g.chain.count || g.chain.mode != mode) return;
    } else {
        g.chain.count = 0;
        g.chain.mode = mode;
    }
    Vertex3 *a = &g.chain.a, *b = &g.chain.b;
    for (unsigned i = 0; i < count; ++i) {
        const BYTE *src = (const BYTE *)data + i * stride;
        if (pointers) {
            const BYTE *entry;
            __builtin_memcpy(&entry, src, sizeof entry);
            if (!entry) {
                g.chain.count = 0;
                return;
            }
            src = entry;
        }
        Vertex3 v = decode3(&g.state.transform, src);
        unsigned n = g.chain.count++;
        switch (mode) {
        case POINTS3:
            point3(&v);
            break;
        case LINES3:
            if (n & 1) line3(*a, v);
            else *a = v;
            break;
        case LINE_STRIP3:
            if (n) line3(*a, v);
            *a = v;
            break;
        case TRIANGLES3:
            if (n % 3 == 0) *a = v;
            else if (n % 3 == 1) *b = v;
            else triangle3(a, b, &v);
            break;
        // Glide 3 applies ordered AA only to independent triangles.
        // Polygons are fans, even if submitted in a single call.
        case STRIP3:
            if (n >= 2) {
                if (n & 1) triangle3_edges(b,a,&v,0);
                else triangle3_edges(a,b,&v,0);
            }
            if (n) *a = *b;
            *b = v;
            break;
        case POLYGON3: case FAN3:
            if (n >= 2) triangle3_edges(a,b,&v,0);
            if (!n) *a = v;
            else *b = v;
            break;
        }
    }
}

void WINAPI grDrawVertexArray(unsigned mode, unsigned count, const void *pointers)
{
    draw_array3(mode, count, pointers, sizeof(void *), TRUE);
}

void WINAPI grDrawVertexArrayContiguous(unsigned mode, unsigned count, const void *data, unsigned stride)
{
    draw_array3(mode, count, data, stride, FALSE);
}
