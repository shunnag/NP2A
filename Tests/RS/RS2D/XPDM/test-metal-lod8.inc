// Check the mip selection against a rational texture coordinate, not
// against another renderer. Each level has its own solid grey value.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void perspective_mips(unsigned sampler, unsigned mip, bool replay, bool clipped)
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
        double lod = fmax(0, log2(span));
        unsigned nearest = (unsigned)(lod + .5);
        seen |= 1u << nearest;
        int expected = single ? (span > 1 ? 128 : 255) : (int)(31 * (1 + (mip == 3 ? lod : nearest)) + .5);
        if (clipped && (X+x < 13 || Y+y < 9 || X+x >= 63 || Y+y >= 65)) expected = 0;
        unsigned rgb = target.view[0].xrgb[(Y+y)*ND2_GPU_PITCH + X+x];
        for (unsigned j = 0; j < 3; ++j)
            if ((int)(rgb >> (8*j) & 255) != expected) { ++errors; break; }
    }
    printf("RS-GPU perspective mip%s: %u %s %s %s, %u of %u wrong\n", clipped ? " scissor" : "", sampler,
           vertical ? "Y" : "X", single ? "min/mag" : mip == 3 ? "linear" : "point", replay ? "replay" : "Metal",
           errors, SIDE * SIDE);
    assert(seen == 63 && !errors);
    free(d.pixels);
    free(d.gpu);
}
