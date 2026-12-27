// The grid includes a centre on the viewport boundary, clipped Z and
// four distinct texels. It checks both the native point path and a
// forced retry after the application has already reused its buffer.
static void point_grid(bool wide, bool recovery, unsigned draws, bool tint, unsigned samples)
{
    uint8_t *input = calloc(1, MESH8_DATA);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    unsigned bytes = samples * ND2_GPU_BYTES;
    uint16_t *cpu = malloc(bytes);
    ND2 d = {.pixels = (uint32_t *)ram, .page = mesh_page, .context = input,
             .gpu = malloc(bytes), .gpu_capacity = samples};
    assert(input && ram && cpu && d.gpu);
    memset(d.gpu, 0xff, bytes);
    memset(cpu, 0xff, bytes);
    d.state.address = 0x100001;
    RS8PointDraw call = {.state={.size=0x40800000, .sprite=1, .minimum=0x3f800000, .maximum=0x43800000}};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.op=RS8_MODEL, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
        .cards=1, .size=sizeof(*q), .width=1024, .height=512, .primitive=RS8_POINTS,
        .vertices=0x100000+4092, .count=32768, .stride=20, .fvf=0x62, .bytes=32768*20,
        .style={.z=1, .write_z=1, .compare_z=4, .cull=3, .shade=2,
                .stage={.color=4, .color1=2, .color2=1, .alpha=2, .alpha1=2,
                        .u=3, .v=3, .min=1, .mag=1, .mip=1}},
        .image={.width=2, .height=2, .levels=1, .format=RS8_565, .offset={XPDM_HEAP}, .pitch={4}}};
    const uint16_t colors[4] = {0xf800, 0x07e0, 0x001f, 0x0000};
    uint32_t argb[] = {0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xff000000u};
    if (wide) {
        q->image.format = RS8_8888;
        q->image.pitch[0] = 8;
        memcpy(ram + XPDM_HEAP, argb, sizeof argb);
    } else memcpy(ram + XPDM_HEAP, colors, sizeof colors);
    if (tint) {
        assert(wide);
        q->style.stage = (RS8Stage){.color=4, .color1=2, .alpha=4, .alpha1=2,
                                    .u=1, .v=1, .min=2, .mag=2, .mip=2};
        q->style.test = 1;
        q->style.compare = 7; // alpha >= 50
        q->style.reference = 50;
        assert(rs8_append_level(&q->image, XPDM_HEAP + 16, 4));
        memset(ram + XPDM_HEAP + 16, 0x42, 4);
    }
    model->tl = (RS8Transform){.width=q->width, .height=q->height, .far_z=0x3f800000};
    for (unsigned i=0; i<4; ++i)
        model->tl.world[5*i] = model->tl.view[5*i] = model->tl.projection[5*i] = 0x3f800000;
    assert(sizeof call + 1 < 4092);
    memcpy(input + 1, &call, sizeof call);
    for (unsigned i=0; i<q->count; ++i) {
        float v[] = {(float)(i % 256)/128 - 1, 1 - (float)(i / 256)/64,
                     i==9 ? -1.f : .25f, 1.f + (float)((i/7) % 4)};
        memcpy(input + 4092 + i * 20, v, 16);
        memset(input + 4092 + i * 20 + 16, tint ? 0x80 : 0xff, 4);
    }
    RS8Target test, ref;
    assert(rs8_target(&test, NULL, 1, &d, q));
    if (samples > 1) {
        q->preserve_winding = 2;
        test.aa = (samples == 4 ? RS8_AA4 : RS8_AA2) | (((1u << samples) - 1) << RS8_AA_SHIFT);
    }
    ref = test;
    ref.view[0].color = cpu;
    ref.view[0].depth = cpu + ND2_GPU_WORDS;
    ref.view[0].xrgb = wide ? (uint32_t *)cpu + ND2_GPU_WORDS : NULL;
    RS8Packet copy = *q;
    ref.q = &copy;
    RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
    assert(rs8_points(&d, &copy, &batch, NULL, false, false, false) && batch.visible > q->count);
    for (unsigned i=0; i<batch.visible; ++i) rs8_triangle(&ref, batch.position + 3*i);
    free(batch.position);
    RS8Stats before = rs8_stats;
    mesh_error = recovery;
    uint64_t start = now();
    for (unsigned j=0; j<draws; ++j) assert(rs8_mesh_points(&d, &test));
    memset(input, 0xcc, MESH8_DATA);
    memset(ram + XPDM_HEAP, 0xff, tint ? sizeof argb + 4 : wide ? sizeof argb : sizeof colors);
    uint64_t mid = now();
    rs8_flush();
    uint64_t end = now();
    mesh_error = false;
    assert(rs8_stats.replays == before.replays + recovery * samples && rs8_stats.refused == before.refused);
    assert(rs8_stats.points == before.points + (recovery ? 0 : samples * draws * q->count));
    if (memcmp(cpu, d.gpu, bytes)) {
        unsigned mismatch = 0;
        for (unsigned i=0; i<bytes/2; ++i) if (cpu[i] != d.gpu[i] && mismatch++ < 8)
            fprintf(stderr, "Point grid %u recovery %u word %u: CPU %04x Metal %04x\n",
                    wide, recovery, i, cpu[i], d.gpu[i]);
        fprintf(stderr, "Point grid %u differing words\n", mismatch);
        abort();
    }
    printf("RS-GPU: %u points, %u-bit, %ux, %s, %.3f ms staging, %.3f ms rendering\n",
           q->count * draws, wide ? 32 : 16, samples, recovery ? "replay" : "Metal",
           (mid-start) * 1.e-6, (end-mid) * 1.e-6);
    free(input);
    free(ram);
    free(cpu);
    free(d.gpu);
}
