// Mixed stencil states share a single batch. Compare the full private
// image, including the unused portions of both colour and depth rows.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void metal_depth9(bool wide, bool compute, bool replay)
{
    unsigned saved = state, before = submissions, draws = rendered;
    state = 37;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = malloc(ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_DRAW | RS8_D24S8, .version = wide ? RS8_VERSION_XRGB : RS8_VERSION,
                   .size = sizeof q, .width = 131, .height = 97, .cards = 1, .count = 2};
    RS8Target gpu, cpu;
    assert(rs8_target(&gpu, NULL, 1, &d, &q));
    memset(d.gpu, 0xac, ND2_GPU_BYTES);
    for (unsigned y = 0; y < q.height; ++y) for (unsigned x = 0; x < q.width; ++x)
        gpu.view[0].d24s8[y*ND2_GPU_PITCH+x] = (random_word() & ~255u) | ((x + y*131) & 255);
    uint16_t *original = d.gpu;
    d.gpu = malloc(ND2_GPU_BYTES);
    assert(d.gpu && rs8_target(&cpu, NULL, 1, &d, &q));
    memcpy(d.gpu, original, ND2_GPU_BYTES);
    cpu.scissor = gpu.scissor = (RS8Rect){1, 3, 130, 96};
    compute_only = compute;
    for (unsigned i = 0; i < 32; ++i) {
        RS8Vertex v[6];
        quad(v, 0, 0, 131, 97, 1);
        q.style = (RS8Style){.shade = 2, .cull = 1, .z = !!(i % 5), .write_z = i & 1,
                             .compare_z = 1+i%8, .test = !!(i%3), .compare = 7, .reference = 113,
                             .stage = {.color = 1, .alpha = 1}};
        cpu.depth = gpu.depth = (RS8Depth9){1, 1+(i/4), 1+i%8, 1+(i+2)%8, 1+(i+5)%8,
                                            7*i, i & 2 ? 0x33 : 255, i & 4 ? 0x5a : 255};
        if (i == 31) cpu.depth = gpu.depth = (RS8Depth9){.d24s8=1};
        rs8_triangle(&cpu, v);
        rs8_triangle(&cpu, v+3);
        assert(rs8_enqueue(&gpu, v));
    }
    failed = false;
    fail = replay;
    rs8_flush();
    fail = compute_only = false;
    assert(failed == replay && submissions == before+1 && rendered == draws + !compute);
    assert(!memcmp(d.gpu, original, ND2_GPU_BYTES));
    free(d.pixels);
    free(d.gpu);
    free(original);
    state = saved;
}
