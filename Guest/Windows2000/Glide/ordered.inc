// Glide ordered antialiasing is geometry with iterated alpha. Keep
// the application's combiner, texture, alpha test and blend factors.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static GlideVertex transparent(GlideVertex p, float x, float y)
{
    p.v.x += x;
    p.v.y += y;
    p.v.color &= 0xffffff;
    return p;
}

// The strip joins the first opaque vertex to the second transparent
// vertex. The diagonal matters when the two endpoint alphas differ.
static void aa_band(GlideVertex a, GlideVertex b, float x, float y)
{
    GlideVertex c = transparent(a,x,y), d = transparent(b,x,y);
    clipped(c,d,a);
    clipped(a,d,b);
}

// Extend by one pixel on the minor axis. The opposite vertex
// determines which half-plane lies outside the triangle.
static void aa_strip(GlideVertex a, GlideVertex b, BOOL positive)
{
    float dx = b.v.x-a.v.x, dy = b.v.y-a.v.y;
    if (!dx && !dy) return;
    float x = 0, y = 0;
    if (__builtin_fabsf(dx) >= __builtin_fabsf(dy))
        y = (dx > 0) == positive ? -1.f : 1.f;
    else x = (dy > 0) == positive ? 1.f : -1.f;
    aa_band(a,b,x,y);
}

static void aa_outline(GlideVertex a, GlideVertex b, GlideVertex c, BOOL positive, unsigned edges)
{
    // Preserve the depth test. A nearly transparent fringe must not
    // occlude a later object. Finish the fringe before restoring writes.
    BOOL protect = g.state.write_z && g.state.depth && g.pp.EnableAutoDepthStencil;
    if (protect) {
        if (!flush()) return;
        g.state.write_z = 0;
        g.dirty = TRUE;
    }
    if (edges & 1) aa_strip(a,b,positive);
    if (edges & 2) aa_strip(b,c,positive);
    if (edges & 4) aa_strip(c,a,positive);
    if (protect) {
        flush();
        g.state.write_z = 1;
        g.dirty = TRUE;
    }
}

static void aa_line(const Vertex2 *v0, const Vertex2 *v1)
{
    if (!g.dev || !v0 || !v1 || g.locked) return;
    // Sort in Glide space before the optional origin flip. The two
    // halves of the six-vertex strip have opposite diagonals.
    BOOL swap = v1->y < v0->y;
    GlideVertex a = project(swap ? v1 : v0), b = project(swap ? v0 : v1);
    float dx = b.v.x-a.v.x, dy = b.v.y-a.v.y;
    if (!dx && !dy) return;
    if (__builtin_fabsf(dx) >= __builtin_fabsf(dy)) {
        float down = g.state.origin ? -1.f : 1.f;
        aa_band(b,a,0,-down);
        aa_band(a,b,0,down);
    } else {
        aa_band(b,a,1,0);
        aa_band(a,b,-1,0);
    }
}

static void aa_point(const Vertex2 *v)
{
    if (!g.dev || !v || g.locked) return;
    GlideVertex p = project(v);
    GlideVertex a = transparent(p,-1,-1), b = transparent(p,1,-1);
    GlideVertex c = transparent(p,1,1), d = transparent(p,-1,1);
    clipped(p,a,b);
    clipped(p,b,c);
    clipped(p,c,d);
    clipped(p,d,a);
}

static unsigned aa_edges(BOOL ab, BOOL bc, BOOL ca)
{
    return (ab ? 1u : 0u) | (bc ? 2u : 0u) | (ca ? 4u : 0u);
}

#ifdef RS_GLIDE3
enum { AA_POINTS=1, AA_LINES=2, AA_TRIANGLES=4, AA_ALL=7 };

// A clipped face is a fan. Its interior diagonals have no fringe.
static unsigned aa_fan(unsigned edges, unsigned index, unsigned count)
{
    return aa_edges(index == 2 && (edges & 1), edges & (1u << (index-1)),
                    index+1 == count && (edges & (1u << index)));
}
#endif
