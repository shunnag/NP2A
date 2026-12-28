// Check the mip selection against a rational texture coordinate, not
// against another renderer. Each level has its own solid grey value.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// One component stays constant on the final texel of a 4096-texel
// row. A one-ULP drift at this repeat wraps around to black. Exercise
// each texture stage both with and without perspective division.
static void repeat_boundary(unsigned sampler, bool replay)
{
    enum { X = 4, Y = 8, W = 8, H = 128 };
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Image image = {.width = 4096, .height = 4, .format = RS8_8888};
    assert(rs8_append_level(&image, XPDM_HEAP, 16384));
    for (unsigned y = 0; y < 4; ++y) d.pixels[XPDM_HEAP/4 + y*4096 + 4095] = 0xff18a2fb;
    RS8Stage stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 1, .v = 1, .mag = 1, .min = 1, .mip = 1};
    RS8Packet q = {.version = RS8_VERSION_XRGB, .size = sizeof q, .cards = 1,
        .width = 64, .height = 144, .count = 2, .image = image, .style = {.cull = 1, .shade = 2, .stage = stage}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    if (sampler) target.next = (RS8Layer){.image = image, .stage = stage};
    if (sampler == 2) target.third = target.next;
    uint32_t seed = state;
    for (unsigned k = 0; k < 4; ++k) {
        RS8Vertex v[6];
        quad(v, X + W*k - .5f, Y - .5f, W, H, 1);
        for (unsigned i = 0; i < 6; ++i) {
            if ((k & 2) && v[i].y > Y) v[i].rw = .109375f;
            float t = (k & 1 ? -4096.f : 4095.f) + 4095.f/4096.f;
            v[i].u = sampler == 0 ? t : 0;
            v[i].u1 = sampler == 1 ? t : 0;
            v[i].u2 = sampler == 2 ? t : 0;
        }
        assert(rs8_enqueue(&target, v));
    }
    state = seed;
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    unsigned wrong[2] = {0};
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W*4; ++x)
        if ((target.view[0].xrgb[(Y+y)*ND2_GPU_PITCH + X+x] & 0xffffff) != 0x18a2fb)
            ++wrong[x / (2*W)];
    printf("RS-GPU last texel stage %u %s: %u affine and %u perspective of %u wrong\n",
           sampler, replay ? "replay" : "Metal", wrong[0], wrong[1], 4*W*H);
    assert(!wrong[0] && !wrong[1]);
    free(d.gpu);
    free(d.pixels);
}

// The three input layouts, both RHW paths and both signs of the
// divisor must all yield u = 64t/(1+t). Compute the footprint in
// double precision across the independently aligned pair of pixels.
static void projected_mips(unsigned unit, bool replay)
{
    enum { W = 128, H = 16, X = 8, Y = 6 };
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Image image = {.width = 8, .height = 8, .format = RS8_8888};
    unsigned at = XPDM_HEAP;
    for (unsigned n = 8; n; n >>= 1) {
        unsigned level = image.levels;
        assert(rs8_append_level(&image, at, n*4));
        for (unsigned i = 0; i < n*n; ++i) d.pixels[at/4+i] = 0xffbca014 + level*0x00010320;
        at += n*n*4;
    }
    RS8Stage stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 1, .v = 1, .mag = 1, .min = 1, .mip = 2};
    RS8Packet q = {.version = RS8_VERSION_XRGB, .size = sizeof q, .cards = 1,
        .width = 160, .height = 128, .count = 2, .style = {.cull = 1, .shade = 2}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    uint32_t seed = state;
    for (unsigned strip = 0; strip < 6; ++strip) {
        unsigned count = 2 + strip/2;
        RS8Vertex v[6];
        quad(v, X-.5f, Y+strip*H-.5f, W, H, 1);
        RS8PSFace faces[2] = {0};
        RS8PSBatch batch = {.position=v, .face=faces, .visible=2, .capacity=2};
        RS8PSState ps = {.projection = count << (3*unit)};
        ps.program.addressing = unit + 1;
        ps.program.samples = ps.program.coords = (1u << (unit+1)) - 1;
        ps.program.phase14 = unit >= 4;
        if (!unit && count == 4) {
            RS8PSCode fn = {.size=5, .code={66,0xb00f0000,1,0x800f0000,0xb0e40000}};
            assert(rs8_ps_decode(&ps.program, &fn));
        }
        for (unsigned j = 0; j <= unit; ++j) {
            ps.map[j].face[0] = image;
            ps.map[j].stage = stage;
        }
        for (unsigned i = 0; i < 6; ++i) {
            bool right = v[i].x > X;
            float scale = 1;
            if (strip & 1) {
                if (right) v[i].rw *= .5f;
                scale = right ? -2 : -1;
            }
            RS8Color t = {right ? 64.f : 0.f, .5f, .5f, .5f};
            t[count-1] = right ? 2 : 1;
            faces[i/3].v[i%3].t[unit] = scale*t;
        }
        for (unsigned i = 0; i < 2; ++i) assert(rs8_ps_coords(&ps, v + i*3, faces + i));
        assert(rs8_ps_enqueue(&target, &ps, &batch));
    }
    state = seed;
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    unsigned errors = 0, seen = 0;
    for (unsigned x = 0; x < W; ++x) {
        double t = ((x & ~1u) + .5) / W, u = t + 1. / W;
        double extent = 8. * (64.*u/(1.+u) - 64.*t/(1.+t));
        unsigned l = (unsigned)(log2(extent) + .5);
        seen |= 1u << l;
        unsigned expected = 0xbca014 + l*0x00010320;
        for (unsigned y = 0; y < 6*H; ++y)
            errors += (target.view[0].xrgb[(y+Y)*ND2_GPU_PITCH + X+x] & 0xffffff) != expected;
    }
    printf("RS-GPU projected stage %u %s: %u of %u wrong\n", unit, replay ? "replay" : "Metal", errors, W*6*H);
    assert(!errors && seen == 7);
    free(d.gpu);
    free(d.pixels);
}

static void perspective_mips(unsigned sampler, unsigned mip, bool replay, bool clipped,
                             float bias, unsigned finest, unsigned glide, unsigned aniso)
{
    enum { SIDE = 64, X = 5, Y = 3 };
    bool pixel = sampler == 3, vertical = (sampler & 1) != replay;
    bool single = mip == 1;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Image image = {.width = SIDE, .height = single ? 2 : SIDE, .format = RS8_8888};
    unsigned at = XPDM_HEAP;
    for (unsigned size = SIDE; size; size >>= 1) {
        uint32_t color = 0xff000000u | (image.levels + 1) * 0x001f1f1fu;
        assert(rs8_append_level(&image, at, size * 4));
        if (single) {
            // Sample the exact boundary between a black and a white
            // row. Point magnification and linear minification must
            // differ even with mipmapping disabled.
            for (unsigned i = 0; i < 2*SIDE; ++i) d.pixels[at/4 + i] = i < SIDE ? 0xff000000 : 0xffffffff;
            break;
        }
        for (unsigned i = 0; i < size * size; ++i) d.pixels[at/4 + i] = color;
        at += size * size * 4;
    }
    RS8Stage stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 1, .v = 1, .mag = 1, .min = single ? 2 : 1, .mip = mip};
    rs8_set_levels(&stage, __builtin_bit_cast(unsigned, bias), finest);
    if (aniso) stage.min = 2 + aniso;
    stage.v |= glide;
    assert(rs8_address_valid(&stage));
    RS8Packet q = {.version = RS8_VERSION_XRGB, .size = sizeof q, .cards = 1,
        .width = 80, .height = 80, .count = 2, .style = {.cull = 1, .shade = 2, .stage = stage}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    if (clipped) target.scissor = (RS8Rect){13, 9, 63, 65};
    RS8Vertex v[6];
    RS8PSState ps = {0};
    RS8PSFace extra[2] = {0};
    uint32_t seed = state;
    quad(v, X, Y, SIDE, SIDE, 1);
    state = seed;
    for (unsigned i = 0; i < 6; ++i) {
        bool far = vertical ? v[i].y != Y : v[i].x != X;
        v[i].rw = far ? .125f : 1;
        float u = far ? 4.f : 0.f;
        v[i].u = sampler == 0 ? u : 0.f;
        v[i].u1 = sampler == 1 ? u : 0.f;
        v[i].u2 = sampler == 2 ? u : 0.f;
        v[i].v = v[i].v1 = v[i].v2 = .5f;
        extra[i/3].v[i%3].t[0] = (RS8Color){u, .5f, 0, 1};
    }
    if (pixel) {
        // ps_1_1: tex t0, mov r0, t0
        RS8PSBatch batch = {.position = v, .face = extra, .visible = 2, .capacity = 2};
        RS8PSCode fn = {.size = 5, .code = {66, 0xb00f0000, 1, 0x800f0000, 0xb0e40000}};
        assert(rs8_ps_decode(&ps.program, &fn));
        ps.map[0].face[0] = image;
        ps.map[0].stage = stage;
        for (unsigned i = 0; i < 2; ++i) assert(rs8_ps_coords(&ps, v + i*3, extra + i));
        assert(rs8_ps_enqueue(&target, &ps, &batch));
    } else {
        q.image = image;
        if (sampler) target.next = (RS8Layer){.image = image, .stage = stage};
        if (sampler == 2) target.third = target.next;
        assert(rs8_enqueue(&target, v));
    }
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    unsigned errors = 0, seen = 0;
    for (unsigned y = 0; y < SIDE; ++y) for (unsigned x = 0; x < SIDE; ++x) {
        // u in texels = 32k/(64 - 7k/8). Use the other sample in the
        // aligned pair, even when it is outside the quad or the face.
        int k = vertical ? (int)y : (int)x, origin = vertical ? Y : X;
        int other = k + (((k + origin) & 1) ? -1 : 1);
        double span = 2048. / ((64. - .875*k) * (64. - .875*other));
        double raw = log2(span);
        seen |= 1u << (unsigned)(fmax(0, raw) + .5);
        static const unsigned dither[4][4] = {{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
        double delta = glide == RS8_MIP_DITHER ? dither[(Y+y)%4][(X+x)%4] / 16. : 0;
        // This projection has a single nonzero derivative. Divide
        // its length by the independently calculated tap count.
        double taps = aniso && span > 1 ? ceil(fmin(aniso, span) - .00001) : 1;
        double lod = fmin(6, fmax(finest, log2(span / taps) + bias + delta));
        unsigned nearest = (unsigned)(lod + (glide ? 0 : .5));
        int expected = single ? (raw + bias > 0 ? 128 : 255) : (int)(31 * (1 + (mip == 3 ? lod : nearest)) + .5);
        if (clipped && (X+x < 13 || Y+y < 9 || X+x >= 63 || Y+y >= 65)) expected = 0;
        unsigned rgb = target.view[0].xrgb[(Y+y)*ND2_GPU_PITCH + X+x];
        for (unsigned j = 0; j < 3; ++j)
            if ((int)(rgb >> (8*j) & 255) != expected) { ++errors; break; }
    }
    printf("RS-GPU perspective mip%s: %u %s %s %s, bias %g finest %u AF %u, %u of %u wrong\n", clipped ? " scissor" : "", sampler,
           vertical ? "Y" : "X", glide == RS8_MIP_DITHER ? "TMU dither" : glide ? "TMU nearest" :
           single ? "min/mag" : mip == 3 ? "linear" : "point", replay ? "replay" : "Metal",
           bias, finest, aniso, errors, SIDE * SIDE);
    assert(seen == 63 && !errors);
    free(d.pixels);
    free(d.gpu);
}

// Two indexed triangles agree on UV along the diagonal, but their
// slopes differ. Each 2x2 quad straddling the edge must extend the
// current face to the helper lanes instead of using its neighbour's UV.
// The lower/right triangle owns samples exactly on x+y=128.
static void mesh_adjacent_mips(void)
{
    enum { W = 128 };
    typedef struct { float x, y, z; uint32_t diffuse; float u, v; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Image image = {.width = 64, .height = 64, .format = RS8_8888};
    unsigned at = XPDM_HEAP;
    for (unsigned n = 64; n; n >>= 1) {
        uint32_t color = 0xff000000u | (image.levels+1)*0x1f1f1fu;
        assert(rs8_append_level(&image, at, n*4));
        for (unsigned j = 0; j < n*n; ++j) d.pixels[at/4+j] = color;
        at += n*n*4;
    }
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[i*5] = t.view[i*5] = t.projection[i*5] = 0x3f800000;
    RS8Packet q = {.version = RS8_VERSION_XRGB, .cards = 1, .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .bytes = 4*sizeof(Vertex), .indices = 0x110000, .index_stride = 6,
        .primitive = RS8_SINGLE, .count = 192, .stride = sizeof(Vertex), .fvf = 0x142, .image = image,
        .style = {.cull = 1, .shade = 2, .z = 1, .write_z = 1, .compare_z = 8,
            .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .mip = 2, .u = 1, .v = 1, .mag = 2, .min = 2}}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input = {3, (16 << 8) | 2}, .size = 6,
                      .code = {1, 0xc00f0000, 0x90e40000, 1, 0xe00f0000, 0x90e40001}};
    for (unsigned k = 0; k < 448; ++k) {
        bool close = k & 1, replay = k & 8, program = k & 16;
        bool repeat = k >= 128, aniso = k >= 96 && !repeat;
        bool clipped = k >= 192, vertical = clipped && (k & 32), perspective = k >= 160 && !clipped;
        bool cut_tip = k >= 256, hexagon = k >= 320 && k < 384, depth = k >= 384;
        if (repeat && !replay && !rs8_metal_alpha_supported()) continue;
        q.style.stage.min = aniso ? 6 : 2;
        rs8_set_levels(&q.style.stage, k < 96 && (k & 32) ? 0x3f800000 : 0, k < 96 && (k & 64) ? 2 : 0);
        // 1.375 and 1.5 texels straddle sqrt(2). The wider pair is
        // 0.25 and 4 texels, requiring mip levels zero and two.
        float a = close ? 2.75f : .5f, b = close ? 3.f : 8.f;
        // Parallel dU/dx, dU/dy. The far triangle needs mip 1
        // when its length is 6*sqrt(2) texels and AF is limited to 4.
        if (aniso && !close) b = 12.f;
        Vertex v[] = {{-1,1,.5f,~0u,-a,0}, {1,1,.5f,~0u,0,0},
                      {-1,-1,.5f,~0u,0,0}, {1,-1,.5f,~0u,b,0}};
        // At a large repeat, rounding two interpolated values before
        // subtraction can move the footprint across sqrt(2). Widening
        // the viewport coverage keeps dU/dy as the largest derivative.
        if (clipped) {
            // Clip at the two remote corners, at the tip or at all
            // three corners. Finally combine a tip cut with near/far Z.
            // Keep the UV slope constant across the new diagonal.
            float origin = k & 2 ? -48.f : 48.f;
            float end = origin + (close ? 5.65705f : 5.65665f);
            assert(((end-origin)*64.0/(2*W) > sqrt(2.0)) == close);
            t.projection[10] = t.projection[15] = 0x3f800000;
            t.projection[11] = 0;
            vs->input[0] = 3;
            q.fvf = 0x142;
            float tip = cut_tip ? -2.75f : -1.5f, side = hexagon ? 2.f : cut_tip ? 1.375f : 1.75f;
            v[0] = (Vertex){tip,0,.5f,~0u,origin,0};
            v[1] = (Vertex){tip+4,side,.5f,~0u,end,0};
            v[2] = (Vertex){tip+4,-side,.5f,~0u,end,0};
            if (depth) v[0].z = k & 2 ? 1.5f : -.5f;
            if (vertical) for (unsigned i = 0; i < 3; ++i) {
                float x = v[i].x;
                v[i].x = v[i].y;
                v[i].y = -x;
            }
        } else if (perspective) {
            // Left W=1, right W=1/2. In a pair beginning at even x,
            // U(x) = origin + span * 2x/(W+x). Put the pair 32..33
            // either side of the level boundary, using the rounded
            // vertex coordinates for the independent double reference.
            float origin = k & 2 ? -48.f : 48.f;
            float end = origin + (close ? 2.22357f : 2.22347f);
            t.projection[10] = 0x3f000000;
            t.projection[11] = 0x3f800000;
            t.projection[15] = 0;
            vs->input[0] = 4;
            q.fvf = program ? 3 : 0x142;
            for (unsigned i = 0; i < 4; ++i) {
                float w = i & 1 ? .5f : 1.f;
                v[i].x *= w;
                v[i].y *= w;
                v[i].z = program ? .5f*w : w;
                if (program) memcpy(&v[i].diffuse, &w, sizeof w);
                v[i].u = i & 1 ? end : origin;
            }
            assert(((end-origin)*128.0*W/(160*161) > sqrt(2.0)) == close);
        } else if (repeat) {
            float origin = k & 2 ? -48.f : 48.f;
            for (unsigned i = 0; i < 4; ++i) {
                v[i].u = origin;
                if (close) v[i].x *= 1.5f;
            }
            v[0].u -= 2.82835f;
            v[3].u += 2.82851f;
            assert((origin - v[0].u)*64.0/W < sqrt(2.0));
            assert((v[3].u - origin)*64.0/W > sqrt(2.0));
        }
        uint16_t ix[192*3] = {0,1,2,2,1,3};
        if (clipped) {
            ix[3] = ix[4] = ix[5] = 0;
            if (k & 2) { ix[0] = 1; ix[1] = 0; }
        } else if (k & 2) { ix[3] = 1; ix[4] = 3; ix[5] = 2; }
        memcpy(input, v, sizeof v);
        memcpy(input+0x10000, ix, sizeof ix);
        q.op = (program ? RS8_VS_DRAW : RS8_MODEL) | (k & 4 ? RS8_D24S8 : 0);
        RS8Target r;
        assert(rs8_target(&r, NULL, 1, &d, &q));
        RS8View view = r.view[0];
        memset(view.xrgb, 0, W*view.stride*4);
        if (clipped) {
            if (k & 4) memset(view.d24s8, 0x5a, W*view.stride*4);
            else memset(view.depth, 0x5a, W*view.stride*2);
        }
        RS8Stats before = rs8_stats;
        mesh_error = replay;
        assert(rs8_mesh_triangles(&d, &r, &t, program ? &bind : NULL));
        rs8_flush();
        mesh_error = false;
        assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + replay);
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned level = x+y < W ? 0 : close ? 1 : 2;
            if ((k & 32) && (close || x+y >= W)) ++level;
            if (k & 64) level = 2;
            if (aniso) level = x+y >= W && !close;
            if (clipped) {
                int along = (vertical ? y : x) + (cut_tip ? 112 : 32), across = (int)(vertical ? x : y) - 64;
                int rise = (hexagon ? 16 : cut_tip ? 11 : 14) * along;
                // Both slanted edges of the right-facing wedge are
                // left edges. After rotation only the left one is.
                unsigned at = y*view.stride+x;
                if ((depth && along < 128) || rise < -32*across || rise < 32*across + vertical) {
                    if (k & 4) assert(view.d24s8[at] == 0x5a5a5a5a);
                    else assert(view.depth[at] == 0x5a5a);
                    assert(!view.xrgb[y*view.stride+x]);
                    continue;
                }
                // The near or far plane cuts exactly at along=128.
                // Check depth independently of the selected texture.
                float z = depth ? (along-128)*(1.f/256.f) : .5f;
                if (k & 2) z = 1.f - z;
                if (k & 4) {
                    assert((view.d24s8[at] & 255) == 0x5a);
                    assert(abs((int)(view.d24s8[at] >> 8) - (int)rs8_z24(z)) <= 1);
                } else assert(abs((int)view.depth[at] - (int)rs8_z(z)) <= 1);
                level = close;
            } else if (perspective) {
                double t0 = W + (x & ~1u);
                double length = (v[1].u - v[0].u)*128.0*W/(t0*(t0+1));
                level = length > sqrt(2.0);
            } else if (repeat) level = close ? 2*x+3*y >= 320 : x+y >= W;
            assert(view.xrgb[y*view.stride+x] == (level+1)*0x1f1f1fu);
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}
