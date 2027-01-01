// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Hand-derived pixels check the private combiner through the same
// decoder, samplers and snapshot path used by ps_1_4.
static void h5_combiner(bool compute, bool replay)
{
    enum { W = 128, H = 96 };
    unsigned saved = state;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    ND2 cpu = {.pixels = d.pixels, .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && cpu.gpu && !rs8_pending());
    RS8Packet q = {.op=RS8_PS14_DRAW, .version=RS8_VERSION_XRGB, .size=sizeof q,
        .width=W, .height=H, .cards=1, .count=2, .preserve_winding=1,
        .style={.cull=1, .shade=2, .test=1, .compare=3, .factor=RS8_H5_FACTOR}};
    RS8Target ref, test;
    assert(rs8_target(&ref,NULL,1,&cpu,&q) && rs8_target(&test,NULL,1,&d,&q));
    compute_only = compute;
    const unsigned texture[] = {0x806441ff, 0xbb152138};
    const unsigned expected[] = {0x7f7e84c0,0x806441ff,0xbb152138,0x803c31ce,
                                 0,0x803c31ce,0x808f03ff,0x80474747,
                                 0x809b9b9b,0x00242424,0xc9808080,0x80699999};
    for (unsigned n = 0; n < sizeof expected / sizeof *expected; ++n) {
        unsigned mask = n < 3 ? n : n < 6 ? 3 : 1;
        unsigned local = RS8_H5_TEX << 12, other = RS8_H5_OTHER << 12;
        unsigned through = (mask & 1) ? local : other;
        RS8H5State h = {.stage = {{local, local, 0},
                                  {through, through, 0xff474747},
                                  {local, local, 0}}};
        if (!mask) h.stage[2][0] = h.stage[2][1] = RS8_H5_RGB << 12;
        if (mask == 3) {
            // floor((tex0 - tex1) * (iterated+1) / 256) + tex1
            h.stage[1][0] = rs8_h5_channel_word(RS8_H5_TEX,1,RS8_H5_OTHER,3,RS8_H5_RGB,0,
                                                  RS8_H5_OTHER,0,0,0);
            if (n >= 4) {
                h.key[0] = 16 | RS8_H5_TEX;
                h.key[1] = 0x3c3000;
                h.key[2] = n == 4 ? 0x3c31ce : 0x3c31cd;
            }
        }
        if (n == 6) {
            // 255 - clamp(4 * (128 - texel)), with signed B and inverted D.
            h.stage[2][2] = 0xff7f7f7f;
            h.stage[2][0] = rs8_h5_channel_word(0,0,RS8_H5_TEX,3,0,1,RS8_H5_COLOR,1,2,1);
        }
        if (n == 7) h.stage[1][0] = RS8_H5_COLOR << 12;
        if (n == 8) h.stage[1][0] = RS8_H5_DETAIL << 12;
        if (n == 9) {
            h.stage[2][0] = RS8_H5_Z << 12;
            h.stage[1][1] = RS8_H5_FRACTION << 12;
        }
        if (n == 10) {
            h.stage[2][0] = RS8_H5_TEX_A << 12;
            // A = 128, C = 255, D = 73. Check the separate alpha sum.
            h.stage[2][1] = rs8_h5_channel_word(RS8_H5_TEX,1,0,0,RS8_H5_ONE,0,RS8_H5_COLOR_A,0,0,0);
            h.stage[2][2] = 0x49000000;
        }
        if (n == 11) {
            h.stage[2][0] = RS8_H5_LIGHT << 12;
            h.stage[2][2] = 0x00699999;
        }
        RS8PS14Code code = {0};
        code.size = rs8_h5_shader(code.code, mask);
        RS8PSState env = {0};
        RS8PSBinding binding = {.cubes=RS8_PS_H5};
        rs8_h5_encode(&h, binding.constants);
        assert(rs8_ps14_decode(&env.program, &code) && env.program.samples == mask);
        assert(!rs8_h5_open(&env.program, &code, 0, &binding));
        binding.cubes |= 1;
        assert(!rs8_h5_open(&env.program, &code, q.style.factor, &binding));
        binding.cubes = RS8_PS_H5;
        code.code[code.size-1] ^= 1;
        assert(!rs8_h5_open(&env.program, &code, q.style.factor, &binding));
        code.code[code.size-1] ^= 1;
        assert(rs8_h5_open(&env.program, &code, q.style.factor, &binding));
        for (unsigned j = 0; j < 2; ++j) if (mask & (1u << j)) {
            unsigned offset = XPDM_HEAP + 16*j;
            env.map[j].stage = (RS8Stage){.u=1,.v=1,.min=1,.mag=1,.color=4};
            env.map[j].face[0] = (RS8Image){.width=1,.height=1,.levels=1,.pitch={4},
                                            .format=RS8_8888,.offset={offset}};
            if (n == 8 || n == 9) env.map[j].stage.color = rs8_tmu_word(155 | (16 << 8) | (7 << 14), 8, 3, 0);
            d.pixels[offset/4] = texture[j];
        }
        q.style.reference = n == 4 ? 128 : expected[n] >> 24;
        RS8Vertex v[6];
        quad(v,-.5f,-.5f,W,H,1);
        RS8PSFace extra[2] = {0};
        RS8PSBatch batch = {.position=v, .face=extra, .visible=2, .capacity=2};
        for (unsigned j = 0; j < 6; ++j) {
            v[j].diffuse = 0x7f7e84c0;
            v[j].secondary = 0xff240000;
            extra[j/3].v[j%3] = (RS8PSUV){.t={{.5f,.5f,0,1},{.25f,.25f,0,.5f}}};
        }
        memset(d.gpu,0,ND2_GPU_BYTES);
        memset(cpu.gpu,0,ND2_GPU_BYTES);
        for (unsigned j = 0; j < 2; ++j) {
            assert(rs8_ps_coords(&env, v+3*j, extra+j));
            rs8_raster(&ref, v+3*j, &env, extra+j);
        }
        assert((ref.view[0].xrgb[W/2 + (H/2)*ref.view[0].stride] & 0xffffff) == (expected[n] & 0xffffff));
        unsigned before = submissions;
        assert(rs8_ps_enqueue(&test,&env,&batch));
        memset(&env,0,sizeof env);
        memset((uint8_t *)d.pixels+XPDM_HEAP,0,32);
        failed = false;
        fail = replay;
        rs8_flush();
        assert(submissions == before+1 && failed == fail && !rs8_pending());
        fail = false;
        assert(!memcmp(d.gpu,cpu.gpu,ND2_GPU_BYTES));
    }
    compute_only = false;
    free(cpu.gpu);
    free(d.gpu);
    free(d.pixels);
    state = saved;
}
