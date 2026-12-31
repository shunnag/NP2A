// Opposite winding and different slopes on adjacent wireframe triangles.
// Compare both stencil operations and every colour/depth sample.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void polygon_grid(unsigned samples, unsigned path, bool point, bool smooth, bool counted)
{
    // 33 * 33 distinct consecutive slopes cross the 1024-material
    // boundary. Keep the output descriptor beyond the larger vertex list.
    const unsigned N = counted ? 33 : 8, W = 16*N;
    bool fp = counted && samples == 1;
    unsigned base = 3 * XPDM_HEAP, span = 4 * W * W;
    unsigned bytes = samples*ND2_GPU_BYTES;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1,XPDM_BYTES), .page=mesh_page, .context=input,
             .gpu=calloc(1,bytes), .gpu_capacity=samples};
    d.state.active = ND2_XRGB;
    d.gpu_samples = samples > 1 ? samples : 0;
    d.state.mode = 2;
    // An offscreen target requires a valid paged desktop.
    if (fp) {
        d.output = calloc(1, ND2_SIZE);
        assert(d.output);
    }
    ND2 cpu = d;
    if (fp) cpu.pixels = calloc(1, XPDM_BYTES);
    cpu.gpu = calloc(1,bytes);
    assert(input && d.pixels && cpu.pixels && d.gpu && cpu.gpu && !rs8_pending());
    d.state.address = cpu.state.address = 0x100001;
    RS8PointDraw call = {.state={.size=0x40400000, .minimum=0x3f800000, .maximum=0x42000000}};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.version=RS8_VERSION_XRGB, .size=sizeof *q, .cards=1,
        .op=RS8_DRAW|RS8_OUTPUT9|RS8_D24S8, .output=0x120203,
        .width=W, .height=W, .vertices=0x100ffc, .fvf=0x44, .stride=20,
        .bytes=N*N*60, .count=N*N, .primitive=RS8_SINGLE|(point ? RS8_FILL_POINT : RS8_FILL_WIRE),
        .style={.cull=1, .shade=2, .z=1, .write_z=1, .compare_z=8,
                .stage={.color=2, .alpha=2}}};
    if (counted) q->op |= RS8_COUNT_SAMPLES;
    if (fp) q->op |= RS8_FLOAT_TARGETS;
    if (smooth) {
        assert(!point);
        q->primitive |= RS8_LINE_AA;
        q->style.blend = 1;
        q->style.source = 5;
        q->style.destination = 6;
    }
    if (samples > 1) q->op |= (samples == 2 ? RS8_AA2 : RS8_AA4) |
                                (((1u << samples)-1) << RS8_AA_SHIFT);
    model->tl = (RS8Transform){.width=W, .height=W, .far_z=0x3f800000};
    memcpy(input+1, &call, sizeof call);
    RS8OutputDS9 out = {.output={.channels=31, .bias=0x3d000000, .slope=0x3f000000},
                         .depth={rs8_two_sided(8,1,1,4),8,1,1,3,0x5d,255,255}};
    RS8OutputFP9 state = {.clip.state=out,
                          .targets={.base=base, .pitch=4*W, .z=base+span, .z_pitch=4*W},
                          .formats={RS8_R32F}};
    memcpy(input+0x20203, &state, sizeof state);
    for (unsigned i=0; i<N*N; ++i) {
        float x = 3 + (i%N)*16, y = 3 + (i/N)*16;
        unsigned color = 0xff102038 + 0x10101*i;
        struct { float x,y,z,w; unsigned color; } v[] = {
            {x,y,.25f,1,color}, {x+9+.25f*(i%4),y,.25f,1,color}, {x,y+9,(2+i%5)*.125f,1,color}};
        if (i & 1) {
            uint8_t tmp[20];
            memcpy(tmp,v+1,20);
            memcpy(v+1,v+2,20);
            memcpy(v+2,tmp,20);
        }
        memcpy(input+4092+60*i, v, sizeof v);
    }
    v2_unavailable = true;
    assert(rs8_issue(&cpu,NULL,1) == ND2_OK && !rs8_pending());
    v2_unavailable = false;
    compute_only = path == 1;
    failed = false;
    fail = path == 2;
    unsigned before = submissions;
    assert(rs8_issue(&d,NULL,1) == ND2_OK && rs8_pending() == !counted);
    memset(input, 0xcd, MESH8_DATA);
    rs8_flush();
    assert(failed == fail);
    compute_only = fail = false;
    unsigned front = 0, back = 0;
    const uint32_t *stencil = rs8_packed_depth(&cpu, true);
    for (unsigned y=0; y<W; ++y) for (unsigned x=0; x<W; ++x) {
        unsigned s = stencil[y*ND2_GPU_PITCH+x] & 255;
        if (s == 0x5d) ++front;
        if (s == 1) ++back;
    }
    assert(front && back);
    assert(!memcmp(d.gpu,cpu.gpu,bytes));
    if (counted) {
        assert(submissions - before >= 2 * samples);
        assert(cpu.state.address && d.state.address == cpu.state.address);
    }
    if (fp) {
        assert(!memcmp((uint8_t *)d.pixels+base, (uint8_t *)cpu.pixels+base, span));
        free(cpu.pixels);
        free(d.output);
    }
    free(d.pixels);
    free(cpu.gpu);
    free(d.gpu);
    free(input);
}
