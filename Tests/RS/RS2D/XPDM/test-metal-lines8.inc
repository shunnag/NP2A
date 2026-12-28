// Diamond tangencies, terminal samples and collapsed segments. Submit
// through the real command reader, then reuse its pages before a flush.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Exercise staging without submitting 65,535 overlapping segments.
// Reverse every other segment, so last-sample flags must survive growth.
static void line_long_strip(void)
{
    uint8_t *input = calloc(1, MESH8_DATA);
    uint16_t unused = 0;
    ND2 d = {.page=mesh_page, .context=input, .gpu=&unused};
    assert(input);
    d.state.address = 0x100001;
    RS8PointDraw call = {0};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.version=RS8_VERSION_XRGB, .size=sizeof *q, .cards=1,
        .op=RS8_DRAW, .width=16, .height=16, .vertices=0x101001, .fvf=0x44,
        .stride=20, .bytes=40, .count=RS8_MAX_PRIMITIVES, .indices=0x103fff, .index_stride=2,
        .style={.cull=1, .shade=2, .stage={.color=2, .alpha=2}}};
    model->tl = (RS8Transform){.width=16, .height=16, .far_z=0x3f800000};
    struct { float x,y,z,w; unsigned color; } v[] = {{3,6,.5f,1,~0u},{7,6,.5f,1,~0u}};
    memcpy(input+0x1001, v, sizeof v);
    for (unsigned i=0; i<=q->count; ++i) input[0x3fff+2*i] = i&1;
    for (unsigned last=0; last<2; ++last) {
        q->primitive = last ? RS8_LINE_STRIP_LAST : RS8_LINE_STRIP;
        memcpy(input+1, &call, sizeof call);
        RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
        assert(rs8_points(&d, q, &batch, NULL, false, false, false));
        unsigned omitted = q->count/2;
        assert(batch.visible == (last ? 4*q->count : 2*q->count + 2*omitted));
        unsigned skip = 0;
        for (unsigned i=0; i<batch.visible; ++i) skip += batch.skip_last[i] == 2;
        assert(skip == (last ? 0 : 2*omitted));
        free(batch.position);
    }
    free(input);
}

// A mix of affine and projected stripes crossing a mip threshold.
// Reuse the texture and vertex pages before the delayed Metal pass.
static void line_texture_grid(unsigned path)
{
    enum { N = 8, W = 32, COUNT = N*N };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1,XPDM_BYTES), .page=mesh_page, .context=input,
             .gpu=calloc(1,ND2_GPU_BYTES), .gpu_capacity=1};
    d.state.active = ND2_XRGB;
    d.state.address = 0x100001;
    ND2 cpu = d;
    cpu.gpu = calloc(1,ND2_GPU_BYTES);
    assert(input && d.pixels && d.gpu && cpu.gpu && !rs8_pending());
    RS8PointDraw call = {0};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.version=RS8_VERSION_XRGB, .size=sizeof *q, .cards=1,
        .op=RS8_DRAW, .width=N*W, .height=N*W, .vertices=0x100ffc, .fvf=0x104,
        .stride=24, .bytes=COUNT*48, .count=COUNT, .primitive=RS8_LINES_LAST | RS8_LINE_AA,
        .image={.width=8,.height=1,.levels=2,.format=RS8_8888,
                .offset={XPDM_HEAP,XPDM_HEAP+32},.pitch={32,16}},
        .style={.cull=1,.shade=2,.z=1,.write_z=1,.compare_z=8,.test=1,.compare=5,.reference=24,
                .blend=1,.source=5,.destination=6,
                .stage={.color=2,.color1=2,.alpha=2,.alpha1=2,.u=3,.v=3,.min=1,.mag=1,.mip=2}}};
    model->tl = (RS8Transform){.width=N*W,.height=N*W,.far_z=0x3f800000};
    memcpy(input+1, &call, sizeof call);
    for (unsigned i=0; i<12; ++i)
        d.pixels[XPDM_HEAP/4+i] = i<8 ? 0xff000000u | (i+1)*0x102030 : 0xffff0044u;
    for (unsigned i=0; i<COUNT; ++i) {
        float x=8 + (i%N)*W, y=8 + (i/N)*W;
        float dx=4 + i%N, dy=(i>>4)*2;
        float rw=(i&8)? .5f : 1.f;
        struct { float x,y,z,w,u,v; } v[]={{x+dx,y+dy,.25f,1,1,0},{x,y,.25f,rw,0,0}};
        memcpy(input+4092+48*i, v, sizeof v);
    }
    v2_unavailable = true;
    assert(rs8_issue(&cpu,NULL,1) == ND2_OK && !rs8_pending());
    v2_unavailable = false;
    unsigned *out = (unsigned *)cpu.gpu + ND2_GPU_WORDS;
    assert((out[8*ND2_GPU_PITCH+10]&0xffffff) == 0xff0044);
    assert((out[8*ND2_GPU_PITCH+4*W+13]&0xffffff) == 6*0x102030);
    compute_only = path==1;
    failed = false;
    fail = path==2;
    assert(rs8_issue(&d,NULL,1) == ND2_OK && rs8_pending());
    memset(input,0xcd,MESH8_DATA);
    memset(d.pixels+XPDM_HEAP/4,0xab,48);
    rs8_flush();
    assert(failed == fail);
    compute_only = fail = false;
    assert(!memcmp(d.gpu,cpu.gpu,ND2_GPU_BYTES));
    free(d.pixels);
    free(cpu.gpu);
    free(d.gpu);
    free(input);
}

static void line_grid_alpha(unsigned fraction, bool last, unsigned path, unsigned samples, bool smooth)
{
    enum { N = 13, W = N*16 };
    unsigned bytes = samples*ND2_GPU_BYTES;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1,XPDM_BYTES), .page=mesh_page, .context=input,
             .gpu=calloc(1,bytes), .gpu_capacity=samples};
    d.state.active = ND2_XRGB;
    d.gpu_samples = samples > 1 ? samples : 0;
    ND2 cpu = d;
    cpu.gpu = calloc(1,bytes);
    assert(input && d.pixels && d.gpu && cpu.gpu && !rs8_pending());
    d.state.address = cpu.state.address = 0x100001;
    RS8PointDraw call = {0};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.version=RS8_VERSION_XRGB, .size=sizeof *q, .cards=1,
        .op=RS8_DRAW, .width=W, .height=W, .vertices=0x100ffc, .fvf=0x44,
        .stride=20, .bytes=N*N*40, .count=N*N, .primitive=last ? RS8_LINES_LAST : RS8_LINES,
        .style={.cull=3, .shade=2, .z=1, .write_z=1, .compare_z=8,
                .stage={.color=2, .alpha=2}}};
    if (smooth) {
        q->primitive |= RS8_LINE_AA;
        q->style.blend = 1;
        q->style.source = 5;
        q->style.destination = 6;
    }
    if (samples > 1) q->op |= (samples == 2 ? RS8_AA2 : RS8_AA4) |
                                (((1u << samples)-1) << RS8_AA_SHIFT);
    model->tl = (RS8Transform){.width=W, .height=W, .far_z=0x3f800000};
    memcpy(input+1, &call, sizeof call);
    for (int i = 0; i < N*N; ++i) {
        float x = 7 + (i%N)*16, y = 7 + (i/N)*16;
        unsigned color = 0xff102038 + 0x10101*i;
        struct { float x,y,z,w; unsigned color; } v[] = {
            {x,y,.25f,1,color}, {x+i%N-6+.25f*fraction,y+i/N-6,.25f,1,color}};
        memcpy(input+4092+40*i, v, sizeof v);
    }
    v2_unavailable = true;
    assert(rs8_issue(&cpu,NULL,1) == ND2_OK && !rs8_pending());
    v2_unavailable = false;
    compute_only = path == 1;
    failed = false;
    fail = path == 2;
    assert(rs8_issue(&d,NULL,1) == ND2_OK && rs8_pending());
    memset(input, 0xcd, MESH8_DATA);
    rs8_flush();
    assert(failed == fail);
    compute_only = fail = false;
    unsigned wrong = 0;
    for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned at = ND2_GPU_WORDS + y*ND2_GPU_PITCH+x;
        unsigned a = ((unsigned *)cpu.gpu)[at], b = ((unsigned *)d.gpu)[at];
        if (a != b && wrong++ < 4) fprintf(stderr, "line grid %u last=%u path=%u at %u,%u CPU %08x Metal %08x\n",
                                          fraction,last,path,x,y,a,b);
    }
    assert(!wrong && !memcmp(d.gpu,cpu.gpu,bytes));
    free(d.pixels);
    free(cpu.gpu);
    free(d.gpu);
    free(input);
}
