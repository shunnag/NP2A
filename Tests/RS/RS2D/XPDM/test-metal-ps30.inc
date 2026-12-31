// Compare separate CPU and Metal targets with an analytic result, then
// repeat after overwriting the input records and forcing a late replay.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void pixel_program30(bool replay, bool perspective, bool clip)
{
    enum { width=128, height=64 };
    uint8_t *ram = calloc(1,XPDM_BYTES);
    ND2 a = {.pixels=(uint32_t *)ram, .gpu=calloc(1,ND2_GPU_BYTES)};
    ND2 b = {.pixels=(uint32_t *)ram, .gpu=calloc(1,ND2_GPU_BYTES)};
    assert(ram && a.gpu && b.gpu);
    RS8Packet q = {.version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
                   .width=width, .height=height, .count=2, .style={.cull=1, .shade=2}};
    RS8Target cpu, gpu;
    assert(rs8_target(&cpu,NULL,1,&a,&q) && rs8_target(&gpu,NULL,1,&b,&q));
    unsigned before = submissions;
    RS8Vertex v[6];
    quad(v,0,0,width,height,1);
    rs8_reverse(v+3,NULL);
    q.preserve_winding = 1;
    cpu.clip_tl = gpu.clip_tl = clip;
    // Z test is disabled. Exactly Z=0 and Z=1 must remain visible.
    if (clip) for (unsigned i=0; i<6; ++i) v[i].z = v[i].x / 64.f - .5f;

    // R = x >= 64 ? 2*abs(v9.x)+abs(v8.x) : 0, G = front,
    // B = LOD 1. Derivatives of the odd and even pixel centres agree.
    const unsigned code[] = {
        0x0200001f,0x80000005,0x900f0008,
        0x0200001f,0x80010005,0x900f0009,
        0x0200001f,0x80000000,0x90031000,
        0x0200001f,0x80000000,0x900f1001,
        0x0200001f,0x90000000,0xa00f080f,
        0x02000001,0x800f001f,0xa0e400df,
        0x0300005f,0x800f001f,0x80e4001f,0xa0e4080f,
        0x0200005b,0x800f001e,0x90001000,
        0x02030029,0x90001000,0xa0000000,
        0x0200001b,0xf0e40800,0xf0e4000f,
        0x05000004,0x8001001f,0x8000001f,0xa0550000,0x9b002008,0xf0e40800,29,
        43,0x02010029,0x90e41001,0xa0aa0000,
        0x02000001,0x8002001f,0x8000001e,43,
        0x02000001,0x800f0800,0x80e4001f
    };
    RS8PS20State s = {.base.model20=2, .outputs=1};
    RS8PS2Controls controls = {.count={[15]=2}};
    RS8PS30Loop loop = {.first={[15]=1},.step={[15]=~0u}};
    RS8PS20Info info;
    assert(rs8_ps_parse_mode(&info,s.inst,code,sizeof code/4,3,&controls,&loop));
    s.base.program.count = info.count;
    s.base.program.coords = info.coords;
    s.base.program.samples = info.samples;
    s.helpers = info.dependent;
    assert(s.helpers == RS8_PS2A_QUAD && info.samples == 0x8000);
    s.constants[0] = (RS8Color){64,2,0,1};
    // The 2D read must retain W = 1 even with an oversized spare Z.
    s.high[191] = (RS8Color){.25f,.25f,perspective ? 0x1p110f : 0.f,1};
    RS8PSMap *map = rs8_ps_mutable(&s.base,15);
    map->stage = (RS8Stage){.u=1,.v=1,.min=1,.mag=1,.mip=2};
    map->face[0] = (RS8Image){.width=2,.height=2,.format=RS8_8888,.levels=2,
                              .offset={XPDM_HEAP,XPDM_HEAP+16},.pitch={8,4}};
    ((uint32_t *)(ram+XPDM_HEAP))[4] = 0xff0000ff;
    RS8PSFace face[2] = {0};
    for (unsigned i=0; i<6; ++i) {
        RS8PSUV *tex = &face[i/3].v[i%3];
        tex->t[8].x = -.5f;
        tex->t[9].x = -.25f;
        if (perspective) v[i].rw *= i+1;
    }
    for (unsigned i=0; i<2; ++i) {
        assert(rs8_ps_coords(&s.base,v+3*i,face+i));
        rs8_raster(&cpu,v+3*i,&s.base,face+i);
    }
    RS8PSBatch batch = {.position=v,.face=face,.visible=2,.capacity=2};
    assert(rs8_ps_enqueue(&gpu,&s.base,&batch) && submissions == before);
    memset(&s,0,sizeof s);
    memset(v,0,sizeof v);
    memset(face,0,sizeof face);
    memset(ram+XPDM_HEAP,0,20);
    fail = replay;
    rs8_drain(NULL);
    fail = false;
    assert(submissions == before+1 && !rs8_pending());
    for (unsigned y=0; y<height; ++y) for (unsigned x=0; x<width; ++x) {
        unsigned expected = (x >= 64 ? 0xff0000 : 0) | (x+2*y < width ? 0xff00 : 0) | 0xff;
        if (clip && (x < 32 || x > 96)) expected = 0;
        unsigned at = y*cpu.view[0].stride+x;
        assert((cpu.view[0].xrgb[at]&0xffffff) == expected);
        assert((gpu.view[0].xrgb[at]&0xffffff) == expected);
    }
    free(a.gpu);
    free(b.gpu);
    free(ram);
}

// The two branches have the same register declarations. A skipped
// output must leave the previous surface untouched, even with RT0 bound.
static void outputs30(bool replay, bool all)
{
    enum { width=128, height=64, pitch=width*4+16, span=pitch*height };
    uint8_t *ram = calloc(1,XPDM_BYTES);
    ND2 a = {.pixels=(uint32_t *)ram, .gpu=calloc(1,ND2_GPU_BYTES)};
    ND2 b = {.pixels=(uint32_t *)ram, .gpu=calloc(1,ND2_GPU_BYTES)};
    assert(ram && a.gpu && b.gpu);
    RS8Packet q = {.version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
                   .width=width, .height=height, .count=2, .style={.cull=1, .shade=2}};
    RS8Target cpu, gpu;
    assert(rs8_target(&cpu,NULL,1,&a,&q) && rs8_target(&gpu,NULL,1,&b,&q));
    RS8Multiple9 left = {.mask=7}, right = {.mask=7};
    cpu.multiple = &left;
    gpu.multiple = &right;
    unsigned before = submissions;
    for (unsigned k=0; k<3; ++k) {
        uint8_t *base = ram + XPDM_BYTES - (k+1)*2*span;
        memset(base,0x50+k,2*span);
        left.extra[k] = (RS8Attachment9){base,pitch,RS8_DEST_ALPHA,0};
        right.extra[k] = (RS8Attachment9){base+span,pitch,RS8_DEST_ALPHA,0};
    }
    for (unsigned y=0; y<height; ++y) for (unsigned x=0; x<width; ++x) {
        unsigned at = y*cpu.view[0].stride+x;
        cpu.view[0].xrgb[at] = gpu.view[0].xrgb[at] = 0x334455;
    }

    const unsigned code[] = {
        0x0200001f,0x80030005,0x90030000,
        0x0200001f,0x90000000,0xa00f080b,
        0x0200005b,0x80030000,0x90e40000,
        0x0200005c,0x800c0000,0x90440000,
        0x0500005d,0x800f0801,0x90e40000,0xa0e4080b,0x80e40000,0x80ee0000,
        0x01000028,0xe0e40800,
        0x02000001,0x800f0800,0xa0e40000,
        0x02000001,0x800f0001,0xa0e40001,
        0x03000005,0x800f0802,0x80e40001,0xa0e40002,43,
        0x02000001,0x80030803,0xa0e40000,
        0x02000001,0x800f0001,0xa0e40001,
        0x03000002,0x800c0803,0x80e40001,0xa0e40002
    };
    RS8PS20State s = {.base.model20=2};
    RS8PS2Controls controls = {.booleans=all};
    RS8PS30Loop loop = {0};
    RS8PS20Info info;
    assert(rs8_ps_parse_mode(&info,s.inst,code,sizeof code/4,3,&controls,&loop));
    assert(info.outputs == 15 && info.samples == (1u<<11));
    s.outputs = info.outputs;
    s.base.program.count = info.count;
    s.base.program.coords = info.coords;
    s.base.program.samples = info.samples;
    s.helpers = info.dependent;
    s.constants[0] = (RS8Color){1,0,0,1};
    s.constants[1] = (RS8Color){0,1,1,1};
    s.constants[2] = (RS8Color){1,1,0,1};
    RS8PSMap *map = rs8_ps_mutable(&s.base,11);
    map->stage = (RS8Stage){.u=3,.v=3,.min=1,.mag=1,.mip=1};
    map->face[0] = (RS8Image){.width=2,.height=2,.format=RS8_8888,.levels=1,
                               .offset={XPDM_HEAP},.pitch={8}};
    const unsigned rgb[] = {0xff00ff00,0xff0000ff,0xffff0000,0xffffffff};
    memcpy(ram+XPDM_HEAP,rgb,sizeof rgb);
    RS8Vertex v[6];
    quad(v,0,0,width,height,1);
    RS8PSFace face[2] = {0};
    for (unsigned i=0; i<6; ++i)
        face[i/3].v[i%3].t[0] = (RS8Vec){(v[i].x+.5f)/width,(v[i].y+.5f)/height,0,1};
    for (unsigned i=0; i<2; ++i) {
        assert(rs8_ps_coords(&s.base,v+3*i,face+i));
        rs8_raster(&cpu,v+3*i,&s.base,face+i);
    }
    RS8PSBatch batch = {.position=v,.face=face,.visible=2,.capacity=2};
    assert(rs8_ps_enqueue(&gpu,&s.base,&batch) && submissions == before);
    memset(&s,0,sizeof s);
    memset(face,0,sizeof face);
    memset(ram+XPDM_HEAP,0,sizeof rgb);
    fail = replay;
    rs8_drain(&gpu);
    fail = false;
    assert(submissions == before+1 && !rs8_pending());
    for (unsigned y=0; y<height; ++y) {
        for (unsigned x=0; x<width; ++x) {
            unsigned at = y*cpu.view[0].stride+x, primary = all ? 0xff0000 : 0x334455;
            assert((cpu.view[0].xrgb[at]&0xffffff) == primary);
            assert((gpu.view[0].xrgb[at]&0xffffff) == primary);
            unsigned expected[] = {rgb[(x>=64)+2*(y>=32)],all ? 0xff00ff00 : 0x51515151,0xffff00ff};
            for (unsigned k=0; k<3; ++k) {
                assert(((unsigned *)(left.extra[k].pixels+y*pitch))[x] == expected[k]);
                assert(((unsigned *)(right.extra[k].pixels+y*pitch))[x] == expected[k]);
            }
        }
        for (unsigned k=0; k<3; ++k) for (unsigned j=width*4; j<pitch; ++j) {
            assert(left.extra[k].pixels[y*pitch+j] == 0x50+k);
            assert(right.extra[k].pixels[y*pitch+j] == 0x50+k);
        }
    }
    free(a.gpu);
    free(b.gpu);
    free(ram);
}
