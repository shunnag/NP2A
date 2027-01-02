// Check clipped, lit geometry through the same unaligned MMIO packet
// as the NT5 driver, with no Microsoft headers.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned object8(ND2 *d, RS8Model *model)
{
    Machine *m = d->context;
    memcpy((BYTE *)m->pages + ND2_PAGE - sizeof(RS8Packet) - 1, model, sizeof(*model));
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x5000 - sizeof(RS8Packet) - 1);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

// The left guard is x = -1.5*w. A=(-3,0,.5,1), B=(1,0,.5,3)
// cross at t=3/14, or 9/20 of the projected segment on screen.
static void model_line_colors(void)
{
    for (unsigned mode = 0; mode < 8; ++mode) {
        bool perspective = mode & 1, fog = mode & 2;
        unsigned a = mode >> 2;
        RS8Packet q = {.style = {.shade = perspective ? RS8_SHADE_PERSPECTIVE : 2, .fog = fog}};
        RS8Context ctx = {.q = &q};
        RS8Clip v[2] = {0};
        RS8PSUV uv[2] = {0};
        v[a].p = (RS8Vec){-3,0,.5f,1};
        v[a].outside = rs8_outside(v[a].p);
        v[a].fog = -1;
        v[1-a].p = (RS8Vec){1,0,.5f,3};
        v[1-a].diffuse = v[1-a].secondary = (RS8Color)1.f;
        v[1-a].fog = 3;
        uv[1-a].t[0] = (RS8Vec)1.f;
        assert(rs8_clip_line(&ctx, v, uv) == 2);
        const float c = perspective ? 3.f/14 : .45f;
        assert(fabsf(v[a].diffuse.x - c) < 1.e-6f && fabsf(v[a].diffuse.w - c) < 1.e-6f);
        assert(fabsf(v[a].secondary.y - c) < 1.e-6f);
        assert(fabsf(v[a].secondary.w - (fog ? .45f : c)) < 1.e-6f);
        assert(fabsf(v[a].fog - .8f) < 1.e-6f && fabsf(uv[a].t[0].x - 3.f/14) < 1.e-6f);
    }
}

// If a large positive W is inside, the parameter measured from
// that endpoint can round to 1 and the intersection can lose W.
// Verify both orders and the screen-linear and perspective weights.
static void model_clip_w_range(void)
{
    // The last case crosses W = 0 on the Y planes before +X.
    for (unsigned test = 0; test < 8; ++test)
    for (unsigned side = 0; side < 2; ++side)
    for (unsigned power = 4; power <= 36; power += 8) {
        float w = (float)(1ull << power);
        RS8Packet q = {.style = {.shade = 2}};
        RS8Context ctx = {.q = &q};
        RS8Clip v[2] = {0};
        RS8PSUV uv[2] = {0};
        unsigned other = 1 - side;
        v[other].p = (RS8Vec){0, 0, w*.5f, w};
        v[other].diffuse = (RS8Color)1.f;
        v[other].fog = 1.f;
        uv[other].t[0] = (RS8Vec)1.f;
        unsigned plane = test == 7 ? 1 : test;
        RS8Vec p = {0, 0, .25f, 1};
        if (test == 7) p = (RS8Vec){2, 0, -.5f, -1};
        else if (plane < 4) p[plane/2] = plane & 1 ? 2.f : -2.f;
        else if (plane == 4) p.z = -.25f;
        else if (plane == 5) p.z = 1.25f;
        else p = (RS8Vec)0.f;
        v[side].p = p;
        v[side].outside = rs8_outside(p);
        double delta = test == 7 ? 3.5 : plane < 4 ? .5 : plane < 6 ? .25 : 1.e-12f;
        double distance = plane < 4 ? 1.5*w : plane < 6 ? .5*w : (double)w - delta;
        double t = delta / (delta + distance);
        double cw = t*w + (1.-t)*p.w;
        double affine = t*w / cw;
        assert(rs8_clip_line(&ctx, v, uv) == 2);
        assert(fabs(v[side].p.w - cw) <= 2.e-6*cw);
        assert(fabs(rs8_clip_distance(v[side].p, plane)) <= 2.e-6*cw);
        assert(fabs(v[side].diffuse.x - affine) < 2.e-6 && fabs(v[side].fog - affine) < 2.e-6);
        assert(fabs(uv[side].t[0].x - t) <= 2.e-6*t);
    }
}

// A colour on an affine screen-space plane should stay on that plane
// regardless of clipping order, vertex order and projection. UVs, in
// contrast, are linear in the homogeneous inputs. Check both kinds
// at newly created corners, including all four programmable samplers.
static void model_clip_attributes(void)
{
    static const RS8Vec ndc[] = {{-3, 2, -.25f, 1}, {3, 2, 1.25f, 1}, {0, -3, .5f, 1}};
    // A cut can pass through W=0 before a subsequent plane removes it.
    static const RS8Vec eye[] = {{0, .25f, .75f, 1}, {0, .75f, .5f, 1}, {.5f, -.5f, .5f, 1}};
    // All four guard planes intersect this triangle, leaving seven
    // corners. The ordering can change with W as well as winding.
    static const RS8Vec wide[] = {{119, 140, 32, 64}, {-233, -126, 32, 64}, {36, -94, 32, 64}};
    unsigned touched = 0;
    for (unsigned j = 0; j < 24; ++j) for (unsigned powers = 0; powers < 64; ++powers) {
        RS8Clip v[2][RS8_CLIP_MAX];
        RS8PSUV uv[2][RS8_CLIP_MAX];
        unsigned mask = 0;
        for (unsigned i = 0; i < 3; ++i) {
            unsigned corner = (j + (j % 6 < 3 ? i : 2*i)) % 3;
            RS8Vec n = j >= 18 ? wide[corner]/64.f : j >= 12 ? eye[corner] : ndc[corner];
            if (j >= 6 && j < 12) n.z = .5f + n.x; // Force cuts at near and far too.
            float w = 1u << ((powers >> (2*i)) & 3);
            if (j >= 12 && j < 18 && !corner) w = -w;
            RS8Vec p = n*w;
            RS8Vec c = n*.125f + .5f;
            v[0][i] = (RS8Clip){.p = p, .diffuse = c, .secondary = c.wzyx,
                                 .uv = p, .uv2 = p.yx};
            for (unsigned k = 0; k < RS8_PS20_COORDS; ++k) uv[0][i].t[k] = p*(float)(k+1);
            mask |= rs8_outside(p);
        }
        RS8Polygon shape;
        unsigned count = rs8_clip_polygon(v, uv, mask, &shape, NULL);
        unsigned side = shape.side;
        assert(count >= 3 && count <= RS8_CLIP_MAX);
        if (j >= 18) {
            assert(count == 7 && shape.split == 4);
            unsigned visited = 0;
            for (unsigned i = 2; i < count; ++i) {
                unsigned ix[3];
                rs8_polygon_triangle(&shape, i, ix);
                RS8Vec p[3];
                for (unsigned k = 0; k < 3; ++k) {
                    assert(ix[k] < count);
                    visited |= 1u << ix[k];
                    p[k] = v[side][ix[k]].p;
                    p[k] /= p[k].w;
                }
                RS8Vec a = p[1]-p[0], b = p[2]-p[0];
                float area = a.x*b.y - a.y*b.x;
                assert(j % 6 < 3 ? area > 0 : area < 0);
            }
            assert(visited == 127);
        }
        for (unsigned i = 0; i < count; ++i) {
            const RS8Clip *o = &v[side][i];
            RS8Vec c = (o->p / o->p.w)*.125f + .5f;
            assert(o->p.w > 0.f);
            for (unsigned k = 0; k < 4; ++k) {
                assert(fabsf(o->diffuse[k] - c[k]) < 2.e-6f);
                assert(fabsf(o->secondary[k] - c[3-k]) < 2.e-6f);
                assert(o->uv[k] == o->p[k]);
                for (unsigned s = 0; s < RS8_PS20_COORDS; ++s)
                    assert(fabsf(uv[side][i].t[s][k] - o->p[k]*(s+1)) < 2.e-5f);
            }
            assert(o->uv2.x == o->p.y && o->uv2.y == o->p.x);
            for (unsigned k = 0; k < 6; ++k) {
                float d = rs8_clip_distance(o->p, k);
                assert(d >= -2.e-5f);
                if (fabsf(d) < 2.e-5f) touched |= 1u << k;
            }
        }
    }
    assert(touched == 63);
}

// Independent diagonal sum for the product on the coverage grid. Drop
// low partial products before accumulating any carries, including on
// exact half steps in the guard-band multiplier.
static void model_coverage_products(void)
{
    unsigned seed = 1297, raised = 0, lowered = 0;
    for (unsigned i = 0; i < 131072; ++i) {
        seed = seed * 1664525u + 1013904223u;
        unsigned x = 0x800000u | (seed >> 9);
        seed = seed * 1664525u + 1013904223u;
        unsigned y = i & 1 ? 0xc00000u : 0x800000u | (seed >> 9);
        uint64_t sum = 17u << 18;
        for (unsigned j = 0; j < 24; ++j)
            if ((x >> j) & 1u) sum += ((uint64_t)y << j) & ~0x3ffffull;
        unsigned shift = sum >= (1ull << 47) ? 24 : 23;
        float expected = (sum >> shift) * (shift == 24 ? 0x1p-22f : 0x1p-23f);
        float a = x * 0x1p-23f, b = y * 0x1p-23f;
        raised += expected > a*b;
        lowered += expected < a*b;
        assert(rs8_coverage_product(a, b) == expected);
        assert(rs8_coverage_product(-b, a) == -expected);
        assert(rs8_coverage_product(a * 0x1p-18f, b * 0x1p+21f) == expected * 8.f);
    }
    assert(raised && lowered);
    assert(rs8_coverage_product(0.f, 1.f) == 0.f);
    assert(rs8_coverage_product(0x1p-60f, 0x1p-60f) == 0x1p-120f);
    assert(rs8_coverage_product(0x1p-149f, 0x1p+127f) == 0x1p-22f);
    assert(isinf(rs8_coverage_product(0x1p+127f, 2.f)));

    for (uint64_t x = 127; x <= 256; ++x) {
        uint64_t t = x * (x+1), d = t * (2*x+1);
        assert(rs8_cut_control[x-127] == (((4*t-1) << 31) + d/2) / d);
    }
    // M4 Max fragment position.w on the left edge created at Z=0.
    // Include both signs of the difference from CPU division.
    static const unsigned sample[][2] = {
        {0x3f800000,0x3f800000}, {0x3f801e44,0x3f7fc387}, {0x3f80b51b,0x3f7e97c7},
        {0x3f80ffff,0x3f7e03fa}, {0x3f810000,0x3f7e03f8}, {0x3f82b5f6,0x3f7ab0dc},
        {0x3fc00000,0x3f2aaaab}, {0x3fffffff,0x3f000001}
    };
    for (unsigned i = 0; i < sizeof sample / sizeof *sample; ++i) {
        float d = rs8_float(sample[i][0]), r = rs8_float(sample[i][1]);
        assert(rs8_coverage_reciprocal(d) == r);
        assert(rs8_coverage_reciprocal(d * 128.f) == r / 128.f);
        assert(rs8_coverage_reciprocal(d / 512.f) == r * 512.f);
    }

    // At 1:6 the independently rounded weights sum to 1 + one ULP.
    // Preserve each of X, Y and W independently over the whole face.
    RS8Color a = rs8_cut_basis(0), b = rs8_cut_basis(1);
    RS8Color k = rs8_cut_weights(a, b, (RS8Color){1,-6,0,0});
    assert(k.x + k.y == 0x1.000002p0f && k.z == 0.f);
    RS8CutSource s = {{1,-1,0,1}, {1,-1,0,1}, {2,-1,0,2}};
    RS8Color p = rs8_cut_position(s, k);
    assert(p.x == k.x + k.y && p.y == -1.f && p.w == k.x + k.y);
    s.c = (RS8Color){1,-2,0,1};
    p = rs8_cut_position(s, k);
    assert(p.x == 1.f && p.y == -(k.x + k.y) && p.w == 1.f);
    assert(rs8_cut_weights(a, b, (RS8Color)0.f).w < 0.f);
    assert(rs8_cut_weights(a, b, (RS8Color)INFINITY).w < 0.f);
}

// Two faces traverse the same edge in opposite directions. Require
// identical generated positions and attributes, including shader UVs.
static void model_shared_edge(void)
{
    RS8Clip v[3] = {0}, out[2][RS8_CLIP_MAX];
    RS8PSUV uv[3] = {0}, after[2][RS8_CLIP_MAX];
    v[0].p = (RS8Vec){.75f,.625f,.4f,1};
    v[1].p = (RS8Vec){-2.3f,-.25f,.1f,.875f};
    v[2].p = (RS8Vec){-.5f,.2f,.375f,.5f};
    for (unsigned i = 0; i < 3; ++i) {
        v[i].diffuse = v[i].p.wzyx;
        v[i].secondary = v[i].p.xzyw;
        v[i].uv = v[i].p;
        v[i].uv2 = v[i].p.yx;
        v[i].fog = v[i].p.z;
        for (unsigned k = 0; k < RS8_PS20_COORDS; ++k) uv[i].t[k] = v[i].p * (float)(k+1);
    }
    RS8CutSource s = rs8_begin_cut(v, 3);
    assert(rs8_clip_attributes(v, 3, out[0], 0, uv, after[0], NULL, &s) == 4);
    rs8_end_cut(&out[0][1], &s);
    RS8Clip other[] = {v[1], v[0], v[2]};
    RS8PSUV reversed[] = {uv[1], uv[0], uv[2]};
    s = rs8_begin_cut(other, 3);
    assert(rs8_clip_attributes(other, 3, out[1], 0, reversed, after[1], NULL, &s) == 4);
    rs8_end_cut(&out[1][1], &s);
    const RS8Clip *a = &out[0][1], *b = &out[1][1];
    assert(!memcmp(&a->p, &b->p, sizeof a->p) && !memcmp(&a->diffuse, &b->diffuse, sizeof a->diffuse));
    assert(!memcmp(&a->secondary, &b->secondary, sizeof a->secondary) && a->fog == b->fog);
    assert(!memcmp(&a->uv, &b->uv, sizeof a->uv) && !memcmp(&a->uv2, &b->uv2, sizeof a->uv2));
    assert(!memcmp(&after[0][1], &after[1][1], sizeof after[0][1]));
    assert((a->outside & b->outside & RS8_CUT_COVERAGE) &&
           !memcmp(&a->coverage, &b->coverage, sizeof a->coverage));
    // With a user plane, this storage must retain the application
    // coordinates even while cutting against a standard guard plane.
    RS8Planes9 planes = {0};
    for (unsigned i = 0; i < 3; ++i) v[i].against = (RS8Vec){2, 3, 5, 7};
    assert(rs8_clip_attributes(v, 3, out[0], 0, NULL, NULL, &planes, NULL) == 4);
    assert(!(a->outside & RS8_CUT_COVERAGE));
    assert(!memcmp(&a->against, &v[0].against, sizeof a->against));
}

// The first edge meets y=0 at 2^32+1 pixels. Narrowing this to unsigned
// before clipping used to reduce the visible span to a single pixel.
static void model_wide_span(void)
{
    const V2Point p[] = {{256 - (1<<20), -(1<<20) - 1}, {256, -(1<<20)}, {1<<20, 1<<21}};
    unsigned left = 0, end = 1024;
    assert(v2_span_grid(p, (V2Point){0,0}, RS8_GRID, &left, &end));
    assert(left == 0 && end == 1024);
}

// Snapping and normalizing either winding must preserve the attributes
// of each vertex, including a shader's full set of eight coordinates.
static void model_snapped_attributes(void)
{
    RS8Packet q = {.width = 64, .height = 64, .style = {.z = 1, .cull = 1}};
    const RS8UV xy[] = {{1,2}, {12,7}, {3,16}};
    const RS8UV delta[] = {{1,-1}, {3,2}, {-3,3}};
    unsigned budget = 1u << 20;
    bool keep;
    for (unsigned mode = 0; mode < 12; ++mode) {
        RS8Vertex v[3], expected[3];
        RS8PSUV uv[3], inputs[3];
        unsigned order = mode / 2;
        bool ps = mode & 1;
        q.image.levels = !ps;
        for (unsigned i = 0; i < 3; ++i) {
            unsigned k = (order + (order < 3 ? i : 2*i)) % 3;
            float x = xy[k].x + delta[k].x/2048, y = xy[k].y + delta[k].y/2048;
            float z = .5f + (x - 2*y)/128.f, r = 1 + x/16 + y/128;
            RS8Color t = (RS8Color){x, y, x-y, x+y} / r;
            v[i] = (RS8Vertex){.x = x, .y = y, .z = z, .rw = r, .diffuse = k,
                               .u = t.x, .v = t.y, .u1 = t.z, .v1 = t.w, .u2 = -t.x, .v2 = -t.y};
            for (unsigned j = 0; j < RS8_PS20_COORDS; ++j) uv[i].t[j] = t*(j+1.f);
            inputs[k] = uv[i];
            expected[k] = v[i];
            expected[k].x = xy[k].x;
            expected[k].y = xy[k].y;
        }
        assert(rs8_order_face(&q, v, &budget, &keep, ps ? uv : NULL) && keep);
        for (unsigned i = 0; i < 3; ++i) {
            unsigned k = (order + i) % 3;
            assert(!memcmp(v+i, expected+k, sizeof(*v)));
            if (ps) assert(!memcmp(uv+i, inputs+k, sizeof(*uv)));
        }
    }
    // The area can be zero or have the opposite sign before snapping.
    // Interpolating before culling would also divide by zero here.
    q.image.levels = 0;
    const float heights[] = {6.f/2048, 5.f/2048, 7.f/2048};
    for (unsigned i = 0; i < 3; ++i) {
        RS8Vertex v[3] = {{0}, {.x = 1, .y = 3.f/2048, .z = 1}, {.x = 2, .y = heights[i]}};
        assert(rs8_face(&q, v, &budget, &keep) && keep);
        assert(v[0].z == 0 && v[1].z == 1 && v[2].z == 0 && v[2].y == 1.f/256);
    }
}

static void model_raster_profile(void)
{
    assert(!rs8_legacy_profile && !rs8_four_bit_grid && !rs8_legacy_mips && !rs8_legacy_filter);
    rs8_configure_raster("legacy", NULL, "", NULL);
    assert(rs8_legacy_profile && rs8_four_bit_grid && rs8_legacy_mips && rs8_legacy_filter);
    rs8_configure_raster("legacy", "8", "standard", NULL);
    assert(rs8_legacy_profile && !rs8_four_bit_grid && !rs8_legacy_mips && rs8_legacy_filter);
    rs8_configure_raster("standard", "4", "legacy", "standard");
    assert(!rs8_legacy_profile && rs8_four_bit_grid && rs8_legacy_mips && !rs8_legacy_filter);
    rs8_configure_raster("legacy!", NULL, NULL, NULL);
    assert(!rs8_legacy_profile && !rs8_four_bit_grid && !rs8_legacy_mips && !rs8_legacy_filter);
    rs8_configure_raster("legacy", NULL, NULL, NULL);
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    assert(!rs8_legacy_profile && !rs8_four_bit_grid && !rs8_legacy_mips && !rs8_legacy_filter);
    for (unsigned i = 0; i < 256; ++i) {
        unsigned packed = i * 0x01010101u;
        RS8Color c = rs8_rgba(packed);
        assert(__builtin_reduce_and(rs8_vertex_bytes(c) == c));
    }
    assert(rs8_pack(rs8_vertex_bytes((RS8Color){.5f, .25f, -1, 2})) == 0xff7f3f00);
}

// Software vertex processing reaches the same triangle setup as a
// projected mesh. Expanded line or point edges already use the fine grid.
static void model_grid_precision(void)
{
    assert(!rs8_four_bit_grid);
    assert(!rs8_use_four_bits(NULL) && !rs8_use_four_bits("") &&
           !rs8_use_four_bits("8") && !rs8_use_four_bits("40"));
    rs8_four_bit_grid = rs8_use_four_bits("4");
    assert(rs8_four_bit_grid);
    RS8Packet q = {.width = 16, .height = 16, .preserve_winding = 1, .style = {.cull = 1}};
    unsigned budget = 1024;
    bool keep;
    RS8Vertex v[3] = {{.x = -1.f/32, .z = .125f},
                      {.x = 2.f + 1.f/32, .z = .25f},
                      {.y = 3.f - 1.f/32, .z = .75f}};
    RS8Vertex fine[3];
    memcpy(fine, v, sizeof v);
    assert(rs8_face(&q, v, &budget, &keep) && keep);
    assert(v[0].x == -1.f/16 && v[1].x == 2.f + 1.f/16 && v[2].y == 3.f);
    assert(v[0].z == .125f && v[1].z == .25f && v[2].z == .75f);
    assert(rs8_order_face(&q, fine, &budget, &keep, NULL) && keep);
    assert(fine[0].x == -1.f/32 && fine[1].x == 2.f + 1.f/32 && fine[2].y == 3.f - 1.f/32);
    rs8_configure_raster("legacy", NULL, NULL, NULL);
    memcpy(v, fine, sizeof v);
    assert(rs8_face(&q, v, &budget, &keep) && keep);
    assert(v[0].x == 0 && v[1].x == 2 && v[2].y == 3);
    for (int i = -32768; i < 32768; ++i) {
        float tie = (2*i+1) / 32.f;
        RS8MeshGrid grid = rs8_raster_grid(true);
        assert(rs8_snap_xy(nextafterf(tie, -INFINITY), grid) == i);
        assert(rs8_snap_xy(tie, grid) == i + (i & 1));
        assert(rs8_snap_xy(nextafterf(tie, INFINITY), grid) == i+1);
    }
    // Compare both directions on a 480-pixel viewport. Round each
    // operation independently, including the conversion to clip.w.
    // Check non-unit W and a 611x467 viewport at (9,7).
    const float w0 = 11.0635404587f;
    assert(rs8_legacy_viewport(6.9226970673f + w0, w0, 1.f / w0, 512.f, 0.f) == 832.36944580078125f);
    assert(rs8_legacy_viewport(9.6598911285f + w0, w0, 1.f / w0, -384.f, 768.f) == 48.71875f);
    assert(rs8_legacy_viewport(6.9226970673f + w0, w0, 1.f / w0, 305.5f, 9.f) == 505.657928466796875f);
    assert(rs8_legacy_viewport(2.f, 1.f, 1.f, -6.5f, 14.f) == 1.0000009536743164f);
    assert(rs8_legacy_viewport(0.f, 1.f, 1.f, 5.5f, 3.f) == 3.0000009536743164f);
    const float ws[] = {1.f, 0.125f, 11.0635404587f, 3.1415927f};
    unsigned under = 0, over = 0, equal = 0;
    for (unsigned j = 0; j < sizeof(ws) / sizeof(*ws); ++j) {
        double w = ws[j];
        double inv = (float)(1. / w);
        double r = (float)(2. * inv - (float)((float)(inv * w) * inv));
        for (int i = 0; i < 480*16; ++i) {
            double midpoint = (2*i + 1) / 32.;
            for (int sign = -1; sign <= 1; sign += 2) {
                double p = (float)((midpoint - 240.) * w / (240. * sign));
                double span = (float)(p + w);
                double offset = (float)((float)(span * r) * (240. * sign));
                double origin = sign > 0 ? 1.e-6f : 480.f;
                float expected = (float)(origin + offset);
                float sample = rs8_legacy_viewport((float)p + ws[j], (float)w, 1.f / ws[j],
                                                   sign*240.f, sign > 0 ? 0.f : 480.f);
                assert(sample == expected);
                float want = expected == midpoint ? i + (i & 1) : i + (expected > midpoint);
                assert(rs8_snap_xy(sample, rs8_raster_grid(true)) == want);
                under += expected < midpoint;
                over += expected > midpoint;
                equal += expected == midpoint;
            }
        }
    }
    assert(under && over && equal);
    // At a 128-pixel viewport, x=64+1/64 snaps to 64 even if the
    // opposite coordinate lies beyond the Y guard. Keep the original
    // endpoint if snapping it would remove a cut or exceed screen bounds.
    RS8Transform viewport = {.width = 128, .height = 128};
    RS8Context context = {.t = &viewport};
    RS8Clip outer = {.p = {0x1p-12f, 2, .5f, 1}}, endpoint = outer;
    rs8_coverage_vertex(&endpoint, &context, true);
    assert(endpoint.p.x == 0 && endpoint.p.y == 2 && endpoint.p.z == .5f && endpoint.p.w == 1);
    RS8Vec unchanged[] = {{0x1p-12f, nextafterf(1.5f, 2), .5f, 1},
                          {0x1p-12f, -128, .5f, 1}, {0x1p-12f, 2, -1, 1},
                          {0x1p-12f, 2, 2, 1}, {0x1p-12f, 2, 0, 0}};
    for (unsigned i = 0; i < sizeof unchanged / sizeof *unchanged; ++i) {
        endpoint.p = unchanged[i];
        rs8_coverage_vertex(&endpoint, &context, true);
        assert(!memcmp(&endpoint.p, &unchanged[i], sizeof endpoint.p));
    }
    rs8_configure_raster("legacy", "8", NULL, NULL);
    endpoint = outer;
    rs8_coverage_vertex(&endpoint, &context, false);
    assert(!memcmp(&endpoint.p, &outer.p, sizeof outer.p));
    assert(rs8_snap_xy(1.f/512, rs8_raster_grid(false)) == 1);
    assert(rs8_snap_xy(-1.f/512, rs8_raster_grid(false)) == -1);
    rs8_configure_raster(NULL, "4", NULL, NULL);
    rs8_coverage_vertex(&endpoint, &context, true);
    assert(!memcmp(&endpoint.p, &outer.p, sizeof outer.p));
    RS8Vertex thin[3] = {{0}, {.x = 1}, {.y = 1.f/256}};
    unsigned before = budget;
    assert(rs8_face(&q, thin, &budget, &keep) && !keep && budget == before);
    rs8_four_bit_grid = false;
    assert(rs8_face(&q, thin, &budget, &keep) && keep);
}

static void model_legacy_mips(void)
{
    assert(!rs8_legacy_mips && rs8_legacy_option("legacy"));
    assert(!rs8_legacy_option(NULL) && !rs8_legacy_option("") &&
           !rs8_legacy_option("standard") && !rs8_legacy_option("legacy1"));
    assert(rs8_legacy_length((RS8UV){-32, 16}) == 37.5f);
    assert(rs8_legacy_length((RS8UV){16, -32}) == 37.5f);
    assert(rs8_legacy_lod((RS8Color){0,0,0,0}, 4, 8) < -100);
    for (int i=-12; i<=12; ++i) {
        float limit = ldexpf(111.f/64, i);
        float below = nextafterf(limit, 0), above = nextafterf(limit, INFINITY);
        assert(rs8_legacy_lod((RS8Color){0,0,0,below}, 1, 1) == i + 23.f/32);
        assert(rs8_legacy_lod((RS8Color){0,0,-limit,0}, 1, 1) == i + .75f);
        assert(rs8_legacy_lod((RS8Color){0,above,0,0}, 1, 1) == i + .75f);
        assert(rs8_legacy_lod((RS8Color){ldexpf(1.f,i),0,0,0}, 1, 1) == i);
    }
    RS8UV a = {1.5f, 2.5f}, b = {4, 5}, c = {6, 2.5f};
    assert(rs8_legacy_origin(a,b,c,8u | 8u<<16) == 0); // nearest even
    a = (RS8UV){1,-2.5f};
    b = (RS8UV){5,5.5f};
    c = (RS8UV){9,-2.5f};
    assert(rs8_legacy_origin(a,b,c,8u | 8u<<16) == 0); // left edge enters at x=2
    assert(rs8_legacy_origin(b,c,a,8u | 8u<<16) == 0);
    // Coverage is identical on both sides of a half-pixel tie.
    RS8Packet bounds = {.width=8, .height=8};
    RS8Vertex v[3] = {{.rw=1}, {.x=6, .y=3, .rw=.5f}, {.x=4, .y=6, .rw=1}};
    for (int x=-1; x<=1; ++x) for (int y=-1; y<=1; ++y) {
        v[0].x = 2.5f + x/128.f;
        v[0].y = 1.5f + y/128.f;
        unsigned group = 4u | (x > 0) | ((y < 0) << 1);
        assert(rs8_projected_origin(&bounds, v) == group);
    }
    RS8Color rhw = {1, 2, 1, 0};
    RS8Color pole = rs8_coarse_steps(1, 0, 0, (RS8UV){0,0}, rhw, 1,0,0,1,1);
    assert(!pole.x && !pole.y && !pole.z && !pole.w);
    // Helper lanes at x=-1 and y=-1 must stay signed. The four
    // covered lanes all use the same footprint, including the one at
    // the opposite corner, while another pair gets a different slope.
    rhw = (RS8Color){1, .75f, .5f, 0};
    RS8UV base = {1, 1};
    RS8Color steps = rs8_coarse_steps(3, 1, 1, base, rhw, 8, 0, 0, 8, 1.f/64);
    for (unsigned y=1; y<=2; ++y) for (unsigned x=1; x<=2; ++x) {
        RS8Color group = rs8_coarse_steps(3, x, y, base, rhw, 8, 0, 0, 8, 1.f/64);
        assert(!memcmp(&steps, &group, sizeof steps));
    }
    assert(steps.x == .75f / 7.75f && steps.w == .5f / 7.5f);
    RS8Color next = rs8_coarse_steps(3, 3, 1, base, rhw, 8, 0, 0, 8, 1.f/64);
    assert(next.x > steps.x);
    RS8Color corner = rs8_coarse_steps(3, 0, 0, base, rhw, 8, 0, 0, 8, 1.f/64);
    assert(corner.x > 0 && corner.x < steps.x && corner.w > 0 && corner.w < steps.w);

    RS8Stage stage = {.min=2, .mag=2, .mip=2};
    RS8Packet q = {.width=1024, .height=768, .primitive=RS8_SINGLE, .style={.stage=stage},
                   .image={.levels=4}};
    RS8Target r = {.q=&q};
    assert(!rs8_fixed_sampling(&r));
    rs8_legacy_mips = true;
    unsigned extent = 1024 | 768u<<16;
    assert(rs8_fixed_sampling(&r)==extent);
    q.image.levels=1;
    assert(!rs8_fixed_sampling(&r));
    r.next=(RS8Layer){.stage=stage, .image={.levels=2}};
    assert(rs8_fixed_sampling(&r)==extent);
    r.third=r.next;
    r.third.stage.mip=3;
    assert(!rs8_fixed_sampling(&r));
    r.third=r.next;
    q.style.stage.color=RS8_BUMP;
    assert(!rs8_fixed_sampling(&r));
    q.style.stage=stage;
    q.style.stage.min=1;
    assert(!rs8_fixed_sampling(&r));
    q.style.stage=stage;
    r.next.stage.v=RS8_MIP_DITHER;
    assert(!rs8_fixed_sampling(&r));
    r.next.stage.v=RS8_MIP_FLOOR;
    assert(!rs8_fixed_sampling(&r));
    r.next.stage=stage;
    q.primitive=RS8_POINTS;
    assert(!rs8_fixed_sampling(&r));
    q.primitive=RS8_LINES;
    assert(!rs8_fixed_sampling(&r));
    q.primitive=RS8_SINGLE;
    assert(rs8_fixed_sampling(&r)==extent);
    assert(!rs8_legacy_filter);
    rs8_legacy_filter = true;
    unsigned both = rs8_fixed_sampling(&r);
    assert(both == (extent | RS8_FILTER_5) && rs8_mip_extent(both) == extent);
    rs8_legacy_mips = false;
    assert(rs8_fixed_sampling(&r) == RS8_FILTER_5);
    assert(!rs8_mip_extent(0) && !rs8_mip_extent(1) && !rs8_mip_extent(RS8_FILTER_5));
    r.next.stage.v = RS8_MIP_FLOOR;
    assert(!rs8_fixed_sampling(&r));
    r.next.stage = stage;
    r.third.stage.mip = 3;
    assert(!rs8_fixed_sampling(&r));
    r.third.stage = stage;
    r.sprite = true;
    assert(!rs8_fixed_sampling(&r));
    rs8_legacy_filter = false;
    for (int i = -64; i <= 64; ++i) {
        float tie = (2*i+1) / 64.f;
        assert(rs8_five_bit_position(tie) == (i + (i&1)) / 32.f);
        assert(rs8_five_bit_position(nextafterf(tie, -INFINITY)) == i / 32.f);
        assert(rs8_five_bit_position(nextafterf(tie, INFINITY)) == (i+1) / 32.f);
    }
    for (unsigned a = 0; a < 256; ++a) for (unsigned op = 1; op <= 8; ++op) {
        float value = rs8_rgba(a << 24).w;
        for (unsigned ref = 0; ref < 256; ++ref) {
            bool ok = rs8_compare(op, a, ref);
            assert(!!rs8_alpha_test(op, value, ref, false) == ok);
            assert(!!rs8_alpha_test(op, value, ref, true) == ok);
        }
    }
}

// D3D lists the outer vertex first on fans, and keeps the leading
// strip vertex in place when reversing the odd triangles.
static void model_flat_order(void)
{
    const unsigned strip[4][3] = {{0,1,2}, {1,3,2}, {2,3,4}, {3,5,4}};
    const unsigned fan[4][3] = {{1,2,0}, {2,3,0}, {3,4,0}, {4,5,0}};
    const uint8_t ix[] = {0, 5,1, 4,2, 3,3, 2,4, 1,5, 0,6};
    RS8Packet q = {.start = 7, .style = {.shade = 1}};
    for (unsigned i = 0; i < 2; ++i) {
        q.primitive = i ? RS8_FAN : RS8_STRIP;
        for (unsigned j = 0; j < 4; ++j) for (unsigned k = 0; k < 3; ++k) {
            unsigned n = i ? fan[j][k] : strip[j][k];
            assert(rs8_vertex_index(&q, NULL, j, k) == 7 + n);
            assert(rs8_vertex_index(&q, ix + 1, j, k) == 7 + (5-n) + 256*(1+n));
        }
    }
}

// Both products round to one in the Metal transform. Contracting either
// multiplication with the add would leave a spurious residual of 2^-26.
// The view subtracts a large translation only after combining X and Y.
// The offset is exactly half a binary32 ULP at 4096. It moves both the
// vertex and the point light and must also survive vertex blending.
static void model_camera_precision(RS8Model m)
{
    RS8Packet *q = &m.packet;
    RS8Transform *t = &m.tl;
    const float shift = 0x1p-12f;
    t->world[12] = 0x45800000; // 4096
    t->world[13] = 0x39800000; // 2^-12
    t->view[2] = t->view[4] = t->view[6] = 0x3f800000;
    t->view[12] = t->view[14] = 0xc5800000;
    t->view[13] = 0xb9800000;
    RS8Light *light = t->lights;
    light->kind = 1;
    memcpy(light->position, t->world + 12, 3*sizeof(float));
    light->range = light->attenuation[0] = 0x3f800000;
    RS8Context c = {0};
    assert(rs8_camera(&c, t, q, NULL, NULL));
    RS8Vec p = c.camera.row[3];
    assert(p.x == shift && p.y == 0 && p.z == shift && p.w == 1);
    assert(!memcmp(&c.lights[0].position, &p, sizeof p));
    const float vertex[] = {0,0,.5f,.5f,0,0,-1};
    RS8Vec pos = rs8_vector(vertex, 12, 1);
    assert(rs8_weighted(&c, (const BYTE *)vertex, pos, false).z == .5f + shift);

    q->stride += 4;
    q->fvf = 0x16;
    q->weights = 1;
    RS8Skin skin = {.fields = 1, .count = 1};
    memcpy(&skin.camera[0], t->world, sizeof skin.camera[0]);
    skin.camera[0].row[3].y = shift/2;
    c = (RS8Context){.skin = &skin};
    assert(rs8_camera(&c, t, q, NULL, NULL));
    assert(skin.camera[0].row[3].x == shift/2);
    assert(rs8_weighted(&c, (const BYTE *)vertex, pos, false).z == .5f + .75f*shift);
}

// Synthetic offset camera. Direct3D 8 and 9 software DrawPrimitiveUP
// and DrawIndexedPrimitive agree at (9,7) in a 611x467 viewport. D3D8
// fixed-function ProcessVertices differs by one or two ULPs on both axes.
static void model_legacy_projection(void)
{
    const RS8Matrix world = {.row = {
        {0.932642639f, -0.360048354f, 0.0232998934f, 0},
        {0.205621123f, 0.477339804f, -0.854322374f, 0},
        {0.296475381f, 0.801568389f, 0.519221008f, 0},
        {479.259003f, -442.719757f, 598.223999f, 1}}};
    const RS8Matrix view = {.row = {
        {0.943608165f, 0.0547771677f, -0.32650125f, 0},
        {0.16683805f, 0.773151577f, 0.6118837f, 0},
        {0.28595221f, -0.631851315f, 0.720413208f, 0},
        {-549.352661f, 693.953674f, -0.426803678f, 1}}};
    const RS8Matrix projection = {.row = {
        {1.19377995f, 0, 0, 0}, {0, 1.59170997f, 0, 0},
        {0, 0, 1.0005002f, 1}, {0, 0, -0.0500250012f, 0}}};
    RS8Transform t = {.x = 9, .y = 7, .width = 611, .height = 467,
                      .near_z = 0x3e800000, .far_z = 0x3f400000};
    memcpy(t.world, &world, sizeof world);
    memcpy(t.view, &view, sizeof view);
    memcpy(t.projection, &projection, sizeof projection);
    RS8Packet q = {.width = 1024, .height = 768, .primitive = RS8_SINGLE, .stride = 12, .fvf = 2};
    RS8Context c = {0};
    rs8_configure_raster("legacy", NULL, NULL, NULL);
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && c.folded);
    const float xyz[] = {-0.571193635f, 0.304113239f, -0.313505918f};
    RS8Clip clip[3] = {0};
    assert(rs8_transform(&c, (const uint8_t *)xyz, clip));
    RS8Vec p = clip[0].p;
    assert(p.x == -0.666615963f && p.y == 0.397341013f && p.z == 3.05227637f && p.w == 3.1007185f);
    clip[1] = clip[2] = clip[0];
    RS8Vertex v[3] = {0};
    rs8_legacy_positions(&c, clip, v);
    assert(v[0].x == 248.821289f && v[0].y == 210.578217f);
    assert(v[0].z == 0.742188573f && v[0].far_z == 0.f);
    assert(rs8_legacy_depth(41.f, 41.f, 1.f/41.f, 0.f, 1.f) == 1.f);
    assert(rs8_legacy_distance(41.f, 41.f, 1.f/41.f) == 0.f);
    assert(rs8_legacy_distance(42.f, 41.f, 1.f/41.f) == 0.f);
    assert(rs8_legacy_distance(40.f, 41.f, 1.f/41.f) == (float)(1. - 40. * (1.f/41.f)));
    q.style.fog = RS8_FOG_FACTOR;
    v[0].fog = .25f;
    rs8_legacy_positions(&c, clip, v);
    assert(v[0].fog == .25f);
    q.style.fog = 0;
    q.viewport_order = RS8_SCALE_MATRIX;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && c.folded == RS8_FOLD_SCALE);
    assert(rs8_transform(&c, (const uint8_t *)xyz, clip));
    clip[1] = clip[2] = clip[0];
    rs8_legacy_positions(&c, clip, v);
    assert(v[0].x == 248.821304f && v[0].y == 210.578186f);
    assert(v[0].z == 0.742188573f);
    // Older drivers can leave a previous clear or bone count here.
    q.clear = 7;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && c.folded == RS8_FOLD_SHIFT);
    q.weights = RS8_INDEXED_WEIGHTS | 1;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && c.folded == RS8_FOLD_SHIFT);

    // Lighting still uses eye space. Do not compose a user clip
    // transform, projective world or overflowing matrix in-place.
    RS8Matrix camera = c.camera;
    q.primitive = RS8_POINTS;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && !c.folded);
    q.primitive = RS8_LINES;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && !c.folded);
    q.primitive = RS8_SINGLE;
    RS8Skin skin = {.fields = 1};
    c.skin = &skin;
    q.fvf = 6;
    q.stride = 16;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && !c.folded);
    c.skin = NULL;
    q.fvf = 2;
    q.stride = 12;
    RS8Planes9 planes = {0};
    c.planes = &planes;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && !c.folded);
    assert(!memcmp(&c.projection, &projection, sizeof projection));
    c.planes = NULL;
    t.world[3] = 0x3f800000;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && !c.folded);
    t.world[3] = 0;
    t.projection[0] = t.projection[3] = 0x7f7fffff;
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && !c.folded);
    assert(!memcmp(&c.projection, t.projection, sizeof projection));
    memcpy(t.projection, &projection, sizeof projection);
    rs8_configure_raster("legacy", "8", NULL, NULL);
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && !c.folded);
    rs8_configure_raster("standard", "4", NULL, NULL);
    assert(rs8_camera(&c, &t, &q, NULL, NULL) && !c.folded);
    assert(!memcmp(&c.camera, &camera, sizeof camera));
    rs8_configure_raster(NULL, NULL, NULL, NULL);
}

static void model_matrix_rounding(void)
{
    volatile float step = 0x1p-13f;
    float a = 1.f + step, b = 1.f - step;
    RS8Matrix m = {.row = {{b,0,0,0}, {-b,0,0,0}, {0,0,1,0}, {0,0,0,1}}};
    RS8Vec p = rs8_mul((RS8Vec){a,a,.25f,1}, &m);
    assert(p.x == 0 && p.z == .25f && p.w == 1);

    // A product rounding to one, and small offsets before, between
    // and after cancelling large terms. All final values fit in float.
    RS8Context c = {.camera.row = {{b,4096,step,0}, {-1,step,4096,0},
                                   {0,-4096,-4096,0}, {0,-.5f,0,1}}};
    p = rs8_weighted(&c, NULL, (RS8Vec){a,1,1,1}, false);
    assert(p.x == -0x1p-26f && p.y == step && p.z == step*a && p.w == 1);

    c.camera = (RS8Matrix){.row = {{4096,0,0,0}, {-4096,0,0,0},
                                   {0,0,0,0}, {step,0,0,1}}};
    p = rs8_weighted(&c, NULL, (RS8Vec){a,a,0,1}, false);
    assert(p.x == step && p.w == 1);
    c.normal = c.camera;
    p = rs8_weighted(&c, NULL, (RS8Vec){a,a,0,0}, true);
    assert(p.x == 0 && p.w == 0);
}

// Keep the sign of Z' = Z * Q - W * N across the near plane, even
// when both products round to one before subtraction.
static void model_projection_precision(void)
{
    const float a = 1.f + 0x1p-13f, b = 1.f - 0x1p-13f;
    RS8Packet q = {.fvf = 2};
    RS8Context c = {.q = &q, .camera.row = {{1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1}},
                    .projection.row = {{1,0,0,0}, {0,1,0,0}, {0,0,a,1}, {0,0,-1,0}}};
    float xyz[] = {.25f, -.25f, b};
    RS8Clip v;
    assert(rs8_transform(&c, (const uint8_t *)xyz, &v));
    assert(v.p.z == -0x1p-26f && v.p.w == b && v.outside);

    xyz[2] = c.projection.row[2].z = 1.f;
    c.camera.row[3].w = a;
    c.projection.row[3].z = -b;
    assert(rs8_transform(&c, (const uint8_t *)xyz, &v));
    assert(v.p.z == 0x1p-26f && v.p.w == 1.f && !v.outside);
}

// At 64 ms in Tide, vertex 1713 lands one FP32 step below a
// half-grid tie. Windows software processing lands on the tie.
// Keep both operation orders explicit, with the same clip input.
static void model_viewport_tie(void)
{
    RS8Transform t = {.width = 640, .height = 480};
    RS8Packet q = {.style = {.shade = RS8_SHADE_PERSPECTIVE}};
    RS8Context ctx = {.t = &t, .q = &q, .z1 = 1.f};
    RS8Clip p = {.p = {0x1.adcd3ep3f, 0x1.05a08ap1f, 0x1.9e1846p3f, 0x1.b7b1ep3f}};
    RS8Vertex v;
    assert(rs8_project(&ctx, &p, &p, &v));
    float sw = rs8_legacy_axis(&ctx, &p, 1, v.rw, -240.f, 480.f);
    assert(sw == 52300.5f / 256 && v.y == nextafterf(sw, -INFINITY));
    RS8MeshGrid grid = rs8_raster_grid(false);
    assert(rs8_snap_xy(v.x, grid) == 161997);
    assert(rs8_snap_xy(v.y, grid) == 52300);
    assert(rs8_snap_xy(sw, grid) == 52301);

    // VS 3.0 uses the Direct3D 9 software VP order even on the fine grid.
    RS8VS20 ext = {0};
    RS8VS shader = {.extended=&ext};
    ctx.program = &shader;
    ext.program.extended = RS8_VS30_MODE;
    assert(rs8_project(&ctx, &p, &p, &v));
    assert(v.y == sw && rs8_snap_xy(v.y, grid) == 52301);

    // All four coordinates differ by one FP32 step on this vertex.
    p.p = (RS8Vec){0x1.200006p2f, -0x1.d6d84p-4f, 0x1.0f7d3ap2f, 0x1.42b06ep2f};
    assert(rs8_project(&ctx, &p, &p, &v));
    assert(v.x == 0x1.2ecccep9f && v.y == 0x1.eaf188p7f);
    assert(v.z == 0x1.aec34p-1f && v.rw == 0x1.962fc2p-3f);
    shader.extended = NULL;
    assert(rs8_project(&ctx, &p, &p, &v));
    assert(v.x == 0x1.2eccccp9f && v.y == 0x1.eaf186p7f);
    assert(v.z == 0x1.aec33ep-1f && v.rw == 0x1.962fcp-3f);

    // Windows 2000 software VP with an offset, odd dimensions and a
    // restricted depth range. All coordinates distinguish the two paths.
    t.x = 21; t.y = 13; t.width = 599; t.height = 421;
    ctx.z0 = .125f; ctx.z1 = .875f;
    p.p = (RS8Vec){-0x1.e57a0cp-6f, -0x1.0ce6a2p1f, 0x1.833ap0f, 0x1.afp1f};
    shader.extended = &ext;
    ext.program.extended = 1; // vs_2_x
    assert(rs8_project(&ctx, &p, &p, &v));
    assert(v.x == 0x1.3ddd4ap8f && v.y == 0x1.62d4bap8f);
    assert(v.z == 0x1.d9p-2f && v.rw == 0x1.301c82p-2f);
    ext.program.extended = RS8_VS30_MODE;
    assert(rs8_project(&ctx, &p, &p, &v));
    assert(v.x == 0x1.3ddd4cp8f && v.y == 0x1.62d4b8p8f);
    assert(v.z == 0x1.d90002p-2f && v.rw == 0x1.301c84p-2f);

    p.outside = RS8_CUT_COVERAGE;
    p.coverage = p.p;
    assert(rs8_project(&ctx, &p, &p, &v));
    RS8Vertex cut = v;
    ctx.program = NULL;
    assert(rs8_project(&ctx, &p, &p, &v));
    assert(v.x == cut.x && v.y == cut.y && v.z == cut.z && v.rw == cut.rw);
    ctx.program = &shader;
    p.outside = 0;
    p.p.z = p.p.w;
    assert(rs8_project(&ctx, &p, &p, &v) && v.z == ctx.z1);
    p.p.z = -0x1p-26f;
    assert(rs8_project(&ctx, &p, &p, &v) && v.z == ctx.z0);
}

static void model_flat_attributes(void)
{
    RS8Packet q = {.style = {.shade = 1}};
    RS8Transform t = {.width = 16, .height = 16};
    RS8Context ctx = {.t = &t, .q = &q};
    RS8Clip first = {.p = {-2, 0, 0, 1}, .diffuse = {0, 1, 0, 0},
                     .secondary = {1, 0, 0, 0}};
    RS8Clip corner = {.p = {-1, 0, 0, 1}, .diffuse = {1, 0, 1, 1},
                      .secondary = {0, 1, 1, .5f}};
    for (unsigned fog = 0; fog < 2; ++fog) {
        RS8Vertex v;
        q.style.fog = fog;
        assert(rs8_project(&ctx, &corner, &first, &v));
        assert(v.diffuse == 0x0000ff00);
        assert(v.secondary == (fog ? 0x80ff0000 : 0x00ff0000));
    }
}

// A clipped triangle expands a full vertex allocation. Preserve the
// origins on both sides of the new pair, including the earlier face.
static void model_origin_growth(RS8Model model)
{
    Machine m = {0};
    ND2 d = {.page=fetch_page, .context=&m};
    RS8Packet *q = &model.packet;
    q->primitive = RS8_SINGLE;
    q->count = 3;
    q->bytes = 9*q->stride;
    q->style.cull = 1;
    q->style.shade = RS8_SHADE_PERSPECTIVE; // retain RHW even without texture coordinates
    model.tl.projection[11] = 0x3e800000;
    float p[3][6] = {{-.95f,.8f,.3f,0,0,-1}, {.8f,.8f,.2f,0,0,-1}, {-.8f,-.8f,.4f,0,0,-1}};
    for (unsigned i=0; i<3; ++i) {
        p[0][2] = i == 1 ? -.1f : .3f;
        if (i == 2) p[0][0] = -.8f;
        memcpy(m.pages[0] + 1 + i*sizeof p, p, sizeof p);
    }
    RS8ClipBatch clipped = {.pregrid=true};
    rs8_four_bit_grid = true;
    RS8Vertex *out = rs8_model_vertices(&d, q, &model.tl, NULL, NULL, &clipped);
    rs8_four_bit_grid = false;
    assert(out && q->count == 4 && clipped.origins);
    assert(clipped.origins[0] == 5 && clipped.origins[3] == 4);
    assert(!clipped.origins[1] && !clipped.origins[2]);
    free(clipped.data);
    free(out);
}

// Compare an indexed stream against the same primitives expanded as
// an unindexed list. Corners 0 and 256 alias in both transform caches.
// Move a corner outside the viewport to mix clipped and shared vertices.
static void model_reuse(RS8Model model)
{
    Machine m = {0};
    ND2 d = {.page = fetch_page, .context = &m};
    static const uint16_t ix[] = {0,256,1, 1,256,2, 2,256,0, 0,1,2};
    float p[4][6] = {{-.8f,.8f,.5f,0,0,-1}, {.8f,.8f,.2f,1,0,-1},
                     {-.8f,-.8f,.3f,1,0,0}, {.8f,-.8f,.4f,0,1,-1}};
    BYTE *ram = (BYTE *)m.pages;
    memcpy(ram + 0x1fe1, ix, sizeof ix);
    for (unsigned clip = 0; clip < 2; ++clip) {
        p[0][0] = clip ? -2 : -.8f;
        for (unsigned i = 0; i < 12; ++i) {
            const float *v = p[ix[i] == 256 ? 1 : ix[i] ? ix[i] + 1 : 0];
            memcpy(ram + 1 + ix[i]*24, v, 24);
            memcpy(ram + 301 + i*24, v, 24);
        }
        for (unsigned shade = 1; shade <= 2; ++shade) {
            RS8Packet a = model.packet;
            a.style.shade = shade;
            a.style.cull = 1;
            a.primitive = RS8_SINGLE;
            a.count = 4;
            a.bytes = 257 * 24;
            a.indices = 0x5fe1;
            a.index_stride = 6;
            RS8Packet b = a;
            b.vertices = 0x4000 + 301;
            b.bytes = 12 * 24;
            b.indices = b.index_stride = 0;
            RS8Vertex *va = rs8_model_vertices(&d, &a, &model.tl, NULL, NULL, NULL);
            RS8Vertex *vb = rs8_model_vertices(&d, &b, &model.tl, NULL, NULL, NULL);
            assert(va && vb && a.count == b.count && a.count >= 4);
            assert(!memcmp(va, vb, a.count * 3 * sizeof(*va)));
            // Restrict the input span to the records after a positive
            // MinIndex. Both the lower and the upper bound must hold
            // before an empty projection-cache tag can match.
            RS8Packet biased = model.packet;
            biased.style = a.style;
            biased.primitive = RS8_SINGLE;
            biased.count = 4;
            biased.bytes = 257 * 24;
            biased.indices = a.indices;
            biased.index_stride = a.index_stride;
            biased.start = 0u - 3;
            uint16_t shifted[12];
            for (unsigned i = 0; i < 12; ++i) shifted[i] = ix[i] + 3;
            memcpy(ram + 0x1fe1, shifted, sizeof shifted);
            RS8Packet saved = biased;
            RS8Vertex *vc = rs8_model_vertices(&d, &biased, &model.tl, NULL, NULL, NULL);
            assert(vc && biased.count == a.count && !memcmp(va, vc, a.count * 3 * sizeof(*va)));
            free(vc);
            for (unsigned i = 0; i < 2; ++i) {
                shifted[0] = i ? 260 : 2;
                memcpy(ram + 0x1fe1, shifted, sizeof shifted);
                biased = saved;
                assert(!rs8_model_vertices(&d, &biased, &model.tl, NULL, NULL, NULL));
            }
            memcpy(ram + 0x1fe1, ix, sizeof ix);
            free(va);
            free(vb);
        }
    }
}

#if defined(__APPLE__)
// Worker boundaries fall between triangles, not necessarily between
// strips or fans. Compare the complete stream after culling and compaction.
static void model_spans(RS8Model model)
{
    Machine m = {0};
    ND2 d = {.page = fetch_page, .context = &m};
    const float p[4][6] = {{-.8f,.8f,.5f,0,0,-1}, {.8f,.8f,.2f,1,0,-1},
                            {-.8f,-.8f,.3f,1,0,0}, {.8f,-.8f,.4f,0,1,-1}};
    memcpy(m.pages[0] + 1, p, sizeof p);
    RS8Packet *q = &model.packet;
    q->style.cull = 1;
    q->bytes = sizeof p;
    q->count = 12347;
    unsigned room = 3 * q->count;
    uint8_t *ix = malloc(room * 2);
    assert(ix);
    for (unsigned i = 0; i < room; ++i) {
        ix[2*i] = (i % 31 == 1) ? 0 : i & 3;
        ix[2*i+1] = 0;
    }
    RS8Context ctx = {0};
    assert(rs8_camera(&ctx, &model.tl, q, NULL, NULL));
    RS8Span a = {.ctx = &ctx, .ix = ix, .end = q->count, .out = malloc(room * sizeof(RS8Vertex))};
    RS8Span b = a;
    b.out = malloc(room * sizeof(RS8Vertex));
    assert(a.out && b.out);
    for (unsigned prim = RS8_SINGLE; prim <= RS8_FAN; ++prim) {
        q->primitive = prim;
        q->index_stride = prim == RS8_SINGLE ? 6 : 2;
        assert(rs8_project_span(&a, &d) && rs8_distribute(&b, &d));
        assert(a.written && a.written < q->count && a.written == b.written);
        assert(!memcmp(a.out, b.out, 3 * a.written * sizeof(*a.out)));
    }
    // Vary W and the left edge. Compaction after culling must keep
    // each surviving origin beside the corresponding triangle.
    q->style.shade = RS8_SHADE_PERSPECTIVE; // retain RHW even without texture coordinates
    model.tl.projection[11] = 0x3e800000;
    float left = -.95f;
    memcpy(m.pages[0] + 1 + 2 * q->stride, &left, sizeof left);
    assert(rs8_camera(&ctx, &model.tl, q, NULL, NULL));
    q->primitive = RS8_SINGLE;
    q->index_stride = 6;
    free(a.out);
    free(b.out);
    a.out = rs8_vertex_storage(NULL, 0, q->count, &a.origins, 0);
    b.out = rs8_vertex_storage(NULL, 0, q->count, &b.origins, 0);
    assert(a.out && b.out);
    rs8_four_bit_grid = true;
    assert(rs8_project_span(&a, &d) && rs8_distribute(&b, &d));
    rs8_four_bit_grid = false;
    assert(a.written && a.written < q->count && a.written == b.written);
    assert(!memcmp(a.out, b.out, 3 * a.written * sizeof(*a.out)));
    assert(!memcmp(a.origins, b.origins, a.written * sizeof(*a.origins)));
    unsigned seen = 0;
    for (unsigned i=0; i<a.written; ++i) {
        assert(a.origins[i] >= 4 && a.origins[i] < 8);
        seen |= 1u << (a.origins[i] & 1);
    }
    assert(seen == 3);
    q->style.shade = 2;
    model.tl.projection[11] = 0;
    memcpy(m.pages[0] + 1, p, sizeof p);
    assert(rs8_camera(&ctx, &model.tl, q, NULL, NULL));
    // An unreferenced hole prevents bulk staging but not ordinary drawing.
    q->bytes = ND2_PAGE;
    m.deny = 1;
    assert(!rs8_distribute(&b, &d) && rs8_project_span(&a, &d));
    q->bytes = sizeof p;
    m.deny = 0;
    ix[room/3] = 9;
    assert(!rs8_distribute(&b, &d) && !rs8_project_span(&a, &d));
    // The bounding boxes exceed the whole budget. A serial retry
    // counts just the centres covered by these 4096 triangles.
    q->primitive = RS8_SINGLE;
    q->index_stride = 6;
    q->count = a.end = b.end = 4096;
    for (unsigned i = 0; i < 3 * q->count; ++i) {
        ix[2*i] = i % 3;
        ix[2*i+1] = 0;
    }
    q->width = q->height = model.tl.width = model.tl.height = 256;
    model.tl.x = model.tl.y = 0;
    assert(rs8_camera(&ctx, &model.tl, q, NULL, NULL));
    assert(!rs8_distribute(&b, &d) && rs8_project_span(&a, &d));
    assert(a.written == a.end && a.cost <= RS8_AREA_LIMIT);
    // Offset samples cannot be bounded by a centre-only count.
    q->preserve_winding = 2;
    assert(!rs8_project_span(&a, &d));
    q->preserve_winding = 0;
    // The larger draw exceeds the limit even at exact coverage.
    // Each worker individually still fits.
    q->count = a.end = b.end = 8192;
    memcpy(ix + 4096 * 6, ix, 4096 * 6);
    assert(!rs8_distribute(&b, &d) && !rs8_project_span(&a, &d));
    free(a.out);
    free(b.out);
    free(ix);
}
#endif

static void model_triangle_budget(void)
{
    RS8Packet q = {.width = 2048, .height = 2048, .primitive = RS8_SINGLE};
    unsigned budget = RS8_AREA_LIMIT;
    bool keep;
    // The same full-target box can contain a narrow diagonal or half
    // the screen. Repeated full halves must still exhaust the budget.
    for (unsigned i = 0; i < 4096; ++i) {
        RS8Vertex v[3] = {{0}, {.x = 2048, .y = 2048}, {.x = 2046, .y = 2048}};
        unsigned before = budget;
        assert(rs8_face(&q, v, &budget, &keep) && keep);
        assert(before - budget >= 2048 && before - budget < 16384);
    }
    budget = RS8_AREA_LIMIT;
    RS8Vertex full[3] = {{0}, {.x = 2048}, {.y = 2048}};
    for (unsigned i = 0; i < RS8_AREA_LIMIT / (2048 * 2048); ++i)
        assert(rs8_face(&q, full, &budget, &keep) && keep);
    assert(!budget && !rs8_face(&q, full, &budget, &keep));

    // Opposite windings and a shared diagonal, clipped at all four
    // edges. The second count must not include the first face again.
    RS8Vertex pair[6] = {
        {.x = -1, .y = -1}, {.x = 2049, .y = -1}, {.x = -1, .y = 2049},
        {.x = 2049, .y = 2049}, {.x = 2049, .y = -1}, {.x = -1, .y = 2049}
    };
    q.preserve_winding = 1;
    unsigned next = 0;
    budget = q.width * q.height;
    assert(rs8_span_recount(&q, pair, 1, &next, &budget));
    assert(next == 1 && budget && budget < q.width * q.height);
    assert(rs8_span_recount(&q, pair, 2, &next, &budget));
    assert(next == 2 && !budget);
    next = 0;
    budget = q.width * q.height - 1;
    assert(!rs8_span_recount(&q, pair, 2, &next, &budget));

    // Count the union of every sample pattern on clipped, nearly
    // collinear triangles in both windings and on both vertex grids.
    q.width = q.height = 64;
    q.preserve_winding = 2;
    for (int i = -64; i <= 128; ++i) for (int j = -5; j <= 5; ++j) {
        RS8Vertex v[3] = {{.x = -7.25f, .y = i}, {.x = 72, .y = 64-i},
                          {.x = 32.375f, .y = 32 + j/8.f}};
        budget = 64 * 64;
        assert(rs8_order_corners(&q, v, &budget, &keep, NULL, NULL, i & 1));
        if (!keep) continue;
        V2Point grid[3];
        for (unsigned k = 0; k < 3; ++k)
            grid[k] = (V2Point){(int)(v[k].x * RS8_GRID), (int)(v[k].y * RS8_GRID)};
        unsigned touched = 0;
        for (int y = 0; y < 64; ++y) {
            uint64_t row = 0;
            for (unsigned k = 0; k < 16; ++k) {
                RS8Offset o = rs8_offset(k);
                V2Point at = {o.x, y * RS8_GRID + o.y};
                unsigned left = 0, right = 64;
                if (v2_span_grid(grid, at, RS8_GRID, &left, &right))
                    for (unsigned x = left; x < right; ++x) row |= UINT64_C(1) << x;
            }
            touched += __builtin_popcountll(row);
        }
        assert(touched <= 64 * 64 - budget);
    }
}

// Specular power and spotlight falloff use the same curve. Check
// monotonicity and accuracy before scaling the sum of the lights.
static void model_light_power(void)
{
    assert(rs8_light_power(0, 0) == 1 && rs8_light_power(0, .25f) == 0);
    assert(rs8_light_power(2, 3) == 8 && rs8_light_power(.5f, 0) == 1);
    assert(rs8_light_power(0x1.f43b98p-1f, 0x1.ae89fap+5f) == 0x1.24ff20p-2f);
    assert(rs8_light_power(0x1.fffffcp-1f, .25f) == 0x1.fffffep-1f);
    assert(rs8_light_power(0x1.fffffcp-5f, .25f) == 0x1.fffffep-2f);
    const float powers[] = {.1f, .25f, .5f, .9f, 1.5f, 3.f, 16.f, 53.8173714f, 127.75f};
    for (unsigned i = 0; i < sizeof powers/sizeof powers[0]; ++i) {
        float previous = 0;
        for (unsigned j = 1; j <= 16384; ++j) {
            float base = j / 16384.f;
            float actual = rs8_light_power(base, powers[i]);
            float ref = (float)pow((double)base, (double)powers[i]);
            assert(actual >= previous && actual <= 1.f);
            assert(actual >= nextafterf(ref, 0.f) && actual <= nextafterf(ref, 1.f));
            previous = actual;
        }
    }
}

static void model_test(ND2 *d, V2Card *pair, unsigned cards)
{
    const unsigned one = 0x3f800000;
    RS8Model model = {
        .packet = {
            .size = sizeof(RS8Packet), .version = RS8_VERSION, .cards = cards, .op = RS8_MODEL_PROBE,
            .width = 8, .height = 8, .vertices = 0x4001, .bytes = 96, .stride = 24, .fvf = 0x12,
            .primitive = RS8_STRIP, .count = 2,
            .style = {.cull = 3, .shade = 2, .z = 1, .write_z = 1, .compare_z = 8}
        },
        .tl = {.x = 1, .y = 1, .width = 6, .height = 6, .far_z = one, .lighting = 1,
               .count = 1, .normalize = 1}
    };
    Machine *m = d->context;
    RS8Transform *t = &model.tl;
    RS8Packet *q = &model.packet;
    for (unsigned i = 0; i < 16; i += 5)
        t->world[i] = t->view[i] = t->projection[i] = t->texture[i] = one;
    t->surface.diffuse[0] = t->surface.diffuse[3] = one;
    RS8Light *l = t->lights;
    l->kind = 3;
    l->direction[2] = one;
    l->diffuse[0] = one;
    float vertices[4][6] = {{-2,2,.5f,0,0,-2}, {2,2,.5f,0,0,-2},
                            {-2,-2,.5f,0,0,-2}, {2,-2,.5f,0,0,-2}};
    memcpy(m->pages[0] + 1, vertices, sizeof(vertices));
    assert(object8(d, &model) == ND2_OK);
    q->op = RS8_MODEL;
    model_reuse(model);
    model_origin_growth(model);
    model_wrap(model);
    model_clip_attributes();
    model_line_colors();
    model_clip_w_range();
    model_coverage_products();
    model_shared_edge();
    model_wide_span();
    model_snapped_attributes();
    model_triangle_budget();
    model_raster_profile();
    model_grid_precision();
    model_legacy_mips();
    model_flat_order();
    model_light_power();
    model_matrix_rounding();
    model_legacy_projection();
    model_projection_precision();
    model_viewport_tie();
    model_camera_precision(model);
    model_flat_attributes();
#if defined(__APPLE__)
    model_spans(model);
#endif
    m->deny = 1;
    assert(object8(d, &model) == ND2_INVALID);
    m->deny = 0;
    uint64_t written = pair[0].fragments + pair[cards - 1].fragments * (cards == 2);
    assert(object8(d, &model) == ND2_OK);
    assert(pair[0].fragments + pair[cards - 1].fragments * (cards == 2) - written == 36);
    for (unsigned i = 0; i < cards; ++i) {
        V2Surface s;
        assert(v2_surface(pair + i, &s));
        for (unsigned y = i; y < 8; y += cards) for (unsigned x = 1; x < 7; ++x) {
            if (!y || y == 7) continue;
            assert(pair[i].frame[v2_index(&s, pair[i].front ^ 1, x, y)] == 0xf800);
            assert(pair[i].frame[v2_index(&s, 2, x, y)] == 32768);
        }
    }
    uint64_t before = pair->fragments;
    t->count = RS8_LIGHTS + 1;
    assert(object8(d, &model) == ND2_INVALID);
    t->count = 1;
    t->view[0] = 0x7fc00000;
    assert(object8(d, &model) == ND2_INVALID);
    t->view[0] = one;
    t->projection[14] = 0xbf800000; // Entirely behind z = 0
    assert(object8(d, &model) == ND2_OK);
    assert(pair->fragments == before);
    t->projection[14] = 0;
    t->world[0] = 0x40000000;
    t->lighting = 1;
    RS8Context c = {0};
    RS8Clip o;
    assert(rs8_camera(&c, t, q, NULL, NULL));
    vertices[0][3] = 4;
    assert(rs8_transform(&c, (BYTE *)vertices, &o));
    assert(fabsf(o.diffuse.x - sqrtf(.5f)) < .00001f); // inverse transpose
    t->world[0] = one;
    t->fog_start = 0;
    t->fog_end = one;
    t->fog_mode = 3;
    q->style.fog = 1;
    q->image.levels = 1;
    q->style.stage.coord = 1 << 16;
    t->transform = 2;
    t->texture[12] = 0x3f000000;
    vertices[0][3] = 0;
    l->kind = 2; // Spotlight along +z, eye at origin
    l->range = one;
    l->attenuation[0] = one;
    l->attenuation[1] = 0x40000000;
    l->theta = 0x3f000000;
    l->phi = one;
    l->falloff = one;
    vertices[0][0] = vertices[0][1] = 0;
    assert(rs8_camera(&c, t, q, NULL, NULL) && rs8_transform(&c, (BYTE *)vertices, &o));
    assert(o.diffuse.x == .5f && o.uv.x == .5f && o.secondary.w == .5f);
    vertices[0][0] = 1;
    assert(rs8_transform(&c, (BYTE *)vertices, &o) && o.diffuse.x == 0);
    l->kind = 1;
    l->range = 0x40000000;
    assert(rs8_camera(&c, t, q, NULL, NULL) && rs8_transform(&c, (BYTE *)vertices, &o));
    assert(o.diffuse.x > .13f && o.diffuse.x < .15f);
}
