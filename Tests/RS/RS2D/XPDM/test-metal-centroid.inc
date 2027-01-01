// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// v9 packs a regular x, centroid y and implicit centroid COLOR0.zw.
// Every enabled plane uses the same interpolants but has its own Z.
static unsigned centroid_channel(float x, int offset, bool perspective)
{
    float dx = x+offset/256.f-32.0625f;
    float t = .265625f+.25f*(perspective ? 2*dx/(1+dx/64) : dx);
    return t>=1 ? 255 : (unsigned)(t*255+.5f);
}

static void pixel_centroid(unsigned n, unsigned mask, bool replay, bool compute, bool perspective, bool center_only)
{
    enum { W = 128, H = 96 };
    unsigned saved = state, before = submissions;
    ND2 a = {.pixels=calloc(1,XPDM_BYTES), .gpu=calloc(n,ND2_GPU_BYTES), .gpu_capacity=n};
    ND2 b = {.pixels=a.pixels, .gpu=calloc(n,ND2_GPU_BYTES), .gpu_capacity=n};
    RS8Packet q = {.version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1, .preserve_winding=3,
        .width=W, .height=H, .count=1, .style={.cull=1,.shade=2,.z=1,.write_z=1,.compare_z=8}};
    RS8Target cpu, gpu;
    assert(rs8_target(&cpu,NULL,1,&a,&q) && rs8_target(&gpu,NULL,1,&b,&q));
    cpu.aa = gpu.aa = sample_bits8(n, mask) |
                      (center_only ? RS8_AA_CENTER : 0);
    const unsigned code[] = {
        0x0200001f,0x80000005,0x90010009,
        0x0200001f,0x80010005,0x90420009,
        0x0200001f,0x8000000a,0x900c0009,
        0x02000001,0x800f0800,0x90e40009
    };
    RS8PS20State s = {.base.model20=2, .outputs=1};
    RS8PS2Controls controls = {0};
    RS8PS30Loop loop = {0};
    RS8PS20Info info;
    assert(rs8_ps_parse_mode(&info,s.inst,code,sizeof code/4,3,&controls,&loop));
    s.base.program.count = info.count;
    s.base.program.coords = info.coords;
    s.input = info.input;
    memcpy(s.centroid,info.input.centroid,sizeof s.centroid);
    assert(s.centroid[1] == 0xe0);
    RS8Vertex v[6];
    quad(v,32.0625f,0,64,64,1);
    RS8PSFace face = {0};
    for (unsigned i=0; i<3; ++i) {
        float t = (v[i].x-31)*.25f;
        v[i].z = .25f + (v[i].x-32)/128;
        v[i].rw = perspective && i==1 ? 2.f : 1.f;
        face.v[i].t[9] = (RS8Color){t,t,t,1};
    }
    if (perspective) rs8_reverse(v,face.v);
    assert(rs8_ps_coords(&s.base,v,&face));
    rs8_raster(&cpu,v,&s.base,&face);
    RS8PSBatch batch = {.position=v,.face=&face,.visible=1,.capacity=1};
    assert(rs8_ps_enqueue(&gpu,&s.base,&batch));
    compute_only = compute;
    failed = false;
    fail = replay;
    rs8_drain(NULL);
    fail = compute_only = false;
    assert(failed == replay && submissions == before+(unsigned)__builtin_popcount(mask));
    assert(!rs8_pending());
    for (unsigned i=0; i<n; ++i) {
        RS8View c = rs8_sample_view(cpu.view[0],i), g = rs8_sample_view(gpu.view[0],i);
        const int offsets[] = {64,-64,-32,96,-96,32,-80,0,80,-80,0,80,-80,0,80};
        unsigned start = n == 2 ? 0 : n == 4 ? 2 : 6;
        for (unsigned x=32; x<=34; ++x) {
            unsigned at = 16*c.stride+x, expected = 0, depth = 0;
            int dx = center_only ? 0 : offsets[start+i];
            if ((mask & (1u<<i)) && (x>32 || dx>0)) {
                int offset = 0;
                if (!center_only && (x==32 || mask!=(1u<<n)-1)) {
                    for (unsigned j=0; j<n; ++j) if (mask & (1u<<j)) {
                        offset = offsets[start+j];
                        if (offset>0 || x>32) break;
                    }
                }
                // t interpolates from .265625 to 16.265625 over 64 pixels.
                unsigned center = centroid_channel(x,0,perspective);
                unsigned covered = centroid_channel(x,offset,perspective);
                expected = (center<<16) | covered*257;
                depth = rs8_z(.25f + ((float)x-32+dx/256.f)/128);
            }
            unsigned p = c.xrgb[at]&0xffffff, m = g.xrgb[at]&0xffffff;
            if (p!=expected || m!=expected) fprintf(stderr,
                "centroid %ux mask=%x sample=%u x=%u expected=%06x CPU=%06x Metal=%06x\n",
                n,mask,i,x,expected,p,m);
            assert(p==expected && m==expected);
            assert(c.depth[at]==depth && g.depth[at]==depth);
        }
    }
    assert(!memcmp(a.gpu,b.gpu,n*ND2_GPU_BYTES));
    state = saved;
    free(a.pixels);
    free(a.gpu);
    free(b.gpu);
}
