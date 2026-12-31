// Coverage, depth, masks, ordered replay and query counts on every
// private plane, before the display resolve can hide a discrepancy.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Independent offsets in units of 1/256 pixel for the coverage oracle.
static const int dx8[] = {64,-64, -32,96,-96,32, -80,0,80,-80,0,80,-80,0,80};
static const int dy8[] = {64,-64, -96,-32,32,96, -80,-80,-80,0,0,0,80,80,80};
static unsigned origin8(unsigned n) { return n == 2 ? 0 : n == 4 ? 2 : 6; }

// Two translucent passes on the same destination. Multiplication
// and source-alpha blending do not commute. Check each sample before
// resolve, including the strips where only one quad covers a sample.
static void layer_samples8(unsigned n, bool reverse, bool split, bool compute, bool replay)
{
    enum { W = 96, H = 64 };
    unsigned saved = state, before = submissions, draws = rendered;
    ND2 a = {.pixels=calloc(1,XPDM_BYTES), .gpu=calloc(n,ND2_GPU_BYTES), .gpu_capacity=n};
    ND2 b = {.pixels=a.pixels, .gpu=calloc(n,ND2_GPU_BYTES), .gpu_capacity=n};
    RS8Packet q = {.op=RS8_DRAW | RS8_D24S8, .version=RS8_VERSION_XRGB, .size=sizeof q,
        .cards=1, .width=W, .height=H, .count=2, .fvf=0x44,
        .style={.shade=2, .cull=1, .z=1, .compare_z=8, .blend=1, .stage={.color=1,.alpha=1}}};
    RS8Target cpu, gpu;
    assert(a.pixels && a.gpu && b.gpu && !rs8_pending());
    assert(rs8_target(&cpu,NULL,1,&a,&q) && rs8_target(&gpu,NULL,1,&b,&q));
    cpu.aa = gpu.aa = sample_bits8(n, (1u<<n)-1);
    for (unsigned i = 0; i < n; ++i) {
        RS8View c = rs8_sample_view(cpu.view[0],i), g = rs8_sample_view(gpu.view[0],i);
        assert(c.d24s8 && g.d24s8 && c.stride == g.stride);
        for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned j = y*c.stride+x;
            c.xrgb[j] = g.xrgb[j] = 0x3f4f6b;
            c.d24s8[j] = g.d24s8[j] = 0x12345678;
        }
    }
    compute_only = compute;
    failed = false;
    fail = replay;
    for (unsigned k = 0; k < 2; ++k) {
        bool alpha = k != (unsigned)reverse;
        RS8Vertex v[6];
        quad(v,alpha ? 24.0625f : 8.0625f,0,48,32,1);
        for (unsigned j = 0; j < 6; ++j) v[j].diffuse = alpha ? 0x80701f44 : 0xffbff5fa;
        q.style.source = alpha ? 5 : 9;       // SRCALPHA or DESTCOLOR
        q.style.destination = alpha ? 6 : 1;  // INVSRCALPHA or ZERO
        rs8_triangle(&cpu,v);
        rs8_triangle(&cpu,v+3);
        assert(rs8_enqueue(&gpu,v));
        if (split || k) rs8_drain(NULL);
    }
    fail = compute_only = false;
    unsigned passes = (split ? 2 : 1)*n;
    assert(!rs8_pending() && failed == replay && submissions == before+passes);
    assert(rendered == draws + (compute ? 0 : passes));
    // Round to 8 bits after each pass, including when both share
    // one encoder. Red differs by 14 and blue by 1 in the overlap.
    const int *dx = dx8 + origin8(n), *dy = dy8 + origin8(n);
    for (unsigned i = 0; i < n; ++i) {
        RS8View c = rs8_sample_view(cpu.view[0],i), g = rs8_sample_view(gpu.view[0],i);
        for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
            int px = 256*(int)x + dx[i], py = 256*(int)y + dy[i];
            bool dark = py >= 0 && py < 32*256 && px >= 8*256+16 && px < 56*256+16;
            bool alpha = py >= 0 && py < 32*256 && px >= 24*256+16 && px < 72*256+16;
            unsigned want = dark && alpha ? (reverse ? 0x423555 : 0x503556) :
                            dark ? 0x2f4c69 : alpha ? 0x583757 : 0x3f4f6b;
            unsigned j = y*c.stride+x;
            if (c.xrgb[j] != want || g.xrgb[j] != want)
                fprintf(stderr,"layers n=%u reverse=%u split=%u tap=%u xy=%u,%u want=%06x CPU=%06x Metal=%06x\n",
                        n,reverse,split,i,x,y,want,c.xrgb[j],g.xrgb[j]);
            assert(c.xrgb[j] == want && g.xrgb[j] == want);
            assert(c.d24s8[j] == 0x12345678 && g.d24s8[j] == 0x12345678);
        }
    }
    assert(!memcmp(a.gpu,b.gpu,n*ND2_GPU_BYTES));
    state = saved;
    free(b.gpu);
    free(a.gpu);
    free(a.pixels);
}

static void metal_samples8(unsigned n, bool compute, bool replay)
{
    enum { W = 128, H = 96, N = 192 };
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu_capacity = n};
    uint16_t *gpu = calloc(n, ND2_GPU_BYTES), *cpu = calloc(n, ND2_GPU_BYTES);
    RS8Packet q = {.op=RS8_DRAW, .version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1, .width=W, .height=H,
                   .count=N, .fvf=0x44, .style={.shade=2, .cull=1, .z=1, .write_z=1, .compare_z=8,
                   .stage={.color=1,.alpha=1}}};
    RS8Target a, b;
    unsigned initial = state, before = submissions, draws = rendered;
    d.gpu = gpu;
    assert(gpu && cpu && d.pixels && !rs8_pending() && rs8_target(&a, NULL, 1, &d, &q));
    d.gpu = cpu;
    assert(rs8_target(&b, NULL, 1, &d, &q));
    RS8Vertex v[3*(N+2)];
    q.count += 2;
    compute_only = compute;
    failed = false;
    fail = replay;
    unsigned passes = 0;
    for (unsigned mode = 0; mode < 4; ++mode) {
        unsigned mask = mode == 2 ? 1u << (n-1) : (1u << n) - 1;
        a.aa = b.aa = sample_bits8(n, mask) |
                      (mode == 3 ? RS8_AA_CENTER : 0);
        passes += mode == 2 ? 1 : n;
        a.samples = b.samples = 0;
        a.counting = b.counting = compute;
        // A diagonal crosses the sample pattern at x+y = 128.125.
        // Leave a different colour on each side, including in replay.
        quad(v, -1280, -1280, 2688.125f, 2688.125f, 1);
        for (unsigned k = 0; k < 6; ++k) {
            v[k].diffuse = k < 3 ? 0xff2d3241 : 0xffdfde77;
            v[k].z = k < 3 ? .25f : .75f;
        }
        rs8_triangle(&b, v);
        rs8_triangle(&b, v+3);
        for (unsigned j = 0; j < N/2; ++j) {
            RS8Vertex *face = v + 6*(j+1);
            // Includes very thin primitives on both sides of tile boundaries.
            float x = (j%12)*10 + (mode & 1 && j%12 ? -.25f : .125f);
            float y = (j/12)*12 - .375f;
            quad(face, x, y, j%3 ? 8.25f : .25f, 9.5f, 1);
            for (unsigned k = 0; k < 6; ++k) {
                face[k].diffuse = 0xff006030 + mode*0x410004 + (k < 3 ? 0 : 0x200);
                face[k].z = (mode + 1) * .125f;
            }
            rs8_triangle(&b, face);
            rs8_triangle(&b, face+3);
        }
        assert(rs8_enqueue(&a, v));
        rs8_drain(compute ? &a : NULL);
        assert(!rs8_pending() && !memcmp(cpu, gpu, n*ND2_GPU_BYTES));
        if (compute) assert(b.samples && a.samples == b.samples);
    }
    fail = compute_only = false;
    assert(failed == replay && submissions == before+passes && rendered == draws+(compute ? 0 : passes));
    state = initial;
    free(cpu);
    free(gpu);
    free(d.pixels);
}

// Coverage and Z move with the sample. A texture and the resulting
// alpha test do not. Use a cutout that passes exactly on the midpoint.
enum SampleLayout8 { MS8, SS8_565, SS8_1555, SS8_8888 };

static void texture_samples8(unsigned n, unsigned mode, bool perspective, bool compute, bool replay,
                             enum SampleLayout8 layout)
{
    bool super=layout!=MS8, five=layout==SS8_1555, wide=layout==SS8_8888;
    enum { W=96, H=96 };
    unsigned saved=state, before=submissions, mask=(1u<<n)-1;
    ND2 a = {.pixels=calloc(1,XPDM_BYTES),.gpu=calloc(n,ND2_GPU_BYTES),.gpu_capacity=n};
    ND2 b = {.pixels=a.pixels,.gpu=calloc(n,ND2_GPU_BYTES),.gpu_capacity=n};
    RS8Packet q = {.op=RS8_DRAW,.version=RS8_VERSION_XRGB,.size=sizeof q,.cards=1,.width=W,.height=H,
        .count=1,.fvf=0x144,.style={.shade=2,.cull=1,.z=1,.write_z=1,.compare_z=8,
            .test=1,.compare=7,.reference=127,
            .stage={.color=2,.color1=2,.alpha=2,.alpha1=2,.u=3,.v=3,.min=2,.mag=2,.mip=1}},
        .image={.width=2,.height=1,.levels=1,.format=RS8_8888,.offset={XPDM_HEAP},.pitch={8}}};
    assert(a.pixels && a.gpu && b.gpu && !rs8_pending());
    unsigned rgb=five ? 0x00ff00 : 0xffffff;
    a.pixels[XPDM_HEAP/4] = rgb;
    a.pixels[XPDM_HEAP/4+1] = 0xff000000 | rgb;
    if (five) q.style.dither=RS8_GLIDE_1555 | (4 << 2);
    if (super) {
        if (wide) {
            q.op |= RS8_D24S8;
            q.style.blend = RS8_DEST_ALPHA;
        } else q.version=RS8_VERSION;
        // 126.504 rounds to 127 at x=37.75. Use the first
        // passing byte above that tap to distinguish it from 38.25.
        q.style.reference=128;
    }
    RS8Target cpu,gpu;
    assert(rs8_target(&cpu,NULL,1,&a,&q) && rs8_target(&gpu,NULL,1,&b,&q));
    cpu.aa = gpu.aa = sample_bits8(n, mask) | (super ? RS8_GLIDE_SS : 0);
    RS8Vertex v[6];
    RS8PSFace face = {0};
    quad(v,6,6,64,64,1);
    for (unsigned i=0; i<3; ++i) {
        float u = i==1 ? .75f : .25f;
        v[i].rw = perspective && i==1 ? 2.f : 1.f;
        v[i].z = i==1 ? .75f : .25f;
        v[i].u=u; v[i].v=.5f;
        face.v[i].t[0]=(RS8Color){u,.5f,0,1};
    }
    if (!mode) {
        rs8_triangle(&cpu,v);
        assert(rs8_enqueue(&gpu,v));
    } else {
        RS8PSState p={0};
        if (mode==1) {
            RS8PSCode fn={.size=5,.code={66,0xb00f0000,1,0x800f0000,0xb0e40000}};
            assert(rs8_ps_decode(&p.program,&fn));
        } else {
            RS8PS14Code fn={.size=4,.code={RS8_PS14,66,0x800f0000,0xb0e40000}};
            assert(rs8_ps14_decode(&p.program,&fn));
        }
        p.map[0].face[0]=q.image;
        p.map[0].stage=q.style.stage;
        q.image=(RS8Image){0};
        assert(rs8_ps_coords(&p,v,&face));
        rs8_raster(&cpu,v,&p,&face);
        RS8PSBatch batch={.position=v,.face=&face,.visible=1,.capacity=1};
        assert(rs8_ps_enqueue(&gpu,&p,&batch));
    }
    compute_only=compute;
    failed=false;
    fail=replay;
    rs8_drain(NULL);
    fail=compute_only=false;
    assert(failed==replay && submissions==before+n && !rs8_pending());
    for (unsigned i=0; i<n; ++i) {
        RS8View c=rs8_sample_view(cpu.view[0],i), g=rs8_sample_view(gpu.view[0],i);
        unsigned j=origin8(n)+(super && n==4 ? 3-i : i);
        int dx=dx8[j], dy=dy8[j];
        if (n == 8) {
            static const int sx[] = {6,4,14,10,2,12,10,6}, sy[] = {2,6,6,4,10,10,14,12};
            dx = (8 - sx[i]) * 16;
            dy = (8 - sy[i]) * 16;
        }
        for (int y=5; y<72; ++y) for (int x=5; x<72; ++x) {
            int a256=(x-6)*256+dx, b256=(y-6)*256+dy;
            bool inside=a256>=0 && b256>=0 && a256+b256<64*256;
            // With twice the RHW at the right end, equal weights
            // meet a third of the way across the 64-pixel span.
            int u256=super ? a256 : (x-6)*256;
            bool hit=inside && (perspective ? 3*u256>=64*256 : u256>=32*256);
            unsigned at=y*c.stride+x;
            unsigned left=c.xrgb ? c.xrgb[at] : c.color[at], right=g.xrgb ? g.xrgb[at] : g.color[at];
            unsigned zc=wide ? c.d24s8[at] : c.depth[at], zg=wide ? g.d24s8[at] : g.depth[at];
            float z=.25f+a256/32768.f;
            unsigned depth=hit ? (wide ? rs8_z24(z)<<8 : rs8_z(z)) : 0;
            unsigned want=hit ? (five ? 0x83e0 : c.xrgb ? 0xffffff : 0xffff) : 0;
            if (wide && hit) {
                // The ramp uses an alpha of 0 at u=.25 and 255 at .75.
                float t=(float)u256/(64*256);
                float alpha=255.f*(perspective ? 2*t/(1+t) : t);
                assert((left>>24)>=128 && fabsf((float)(left>>24)-alpha)<1.f);
                want |= left & 0xff000000;
            }
            if (left!=want || right!=want || zc!=depth || zg!=depth)
                fprintf(stderr,"%s texture %u %ux perspective=%d sample=%u (%d,%d): expected=%08x/%u CPU=%08x/%u Metal=%08x/%u\n",
                        wide ? "ARGB8888" : five ? "ARGB1555" : super ? "RGB565" : "MSAA",
                        mode,n,perspective,i,x,y,want,depth,left,zc,right,zg);
            assert(left==want && right==want && zc==depth && zg==depth);
        }
    }
    assert(!memcmp(a.gpu,b.gpu,n*ND2_GPU_BYTES));
    state=saved;
    free(a.pixels);
    free(a.gpu);
    free(b.gpu);
}

// A colour used for alpha test must be shared by all covered samples.
// The first column only covers the positive X taps. At x=48 the
// centre passes by half a code, but the right taps would fail.
static void color_samples8(unsigned n, unsigned mask, unsigned mode, bool compute, bool replay)
{
    unsigned saved=state, before=submissions;
    ND2 a = {.pixels=calloc(1,XPDM_BYTES),.gpu=calloc(n,ND2_GPU_BYTES),.gpu_capacity=n};
    ND2 b = {.pixels=a.pixels,.gpu=calloc(n,ND2_GPU_BYTES),.gpu_capacity=n};
    RS8Packet q = {.op=RS8_DRAW,.version=RS8_VERSION_XRGB,.size=sizeof q,.cards=1,
        .width=96,.height=96,.count=1,.fvf=0x44,
        .style={.shade=2,.cull=1,.z=1,.write_z=1,.compare_z=8,
            .test=1,.compare=5,.reference=127,.stage={.color=1,.alpha=1}}};
    RS8Target cpu,gpu;
    assert(a.pixels && a.gpu && b.gpu && !rs8_pending());
    assert(rs8_target(&cpu,NULL,1,&a,&q) && rs8_target(&gpu,NULL,1,&b,&q));
    cpu.aa = gpu.aa = sample_bits8(n, mask);
    RS8Vertex v[6];
    quad(v,32.0625f,0,32,64,1);
    for (unsigned i=0; i<3; ++i) {
        v[i].diffuse = i==1 ? 0x00ff0040 : 0xff00ff40;
        v[i].z = i==1 ? .75f : .25f;
        v[i].rw = 1.f;
    }
    RS8PSState p = {0};
    RS8PSFace face = {0};
    if (!mode) {
        rs8_triangle(&cpu,v);
        assert(rs8_enqueue(&gpu,v));
    } else {
        if (mode==1) {
            RS8PSCode mov={.size=3,.code={1,0x800f0000,0x90e40000}};
            assert(rs8_ps_decode(&p.program,&mov));
        } else {
            RS8PS14Code mov={.size=4,.code={RS8_PS14,1,0x800f0000,0x90e40000}};
            assert(rs8_ps14_decode(&p.program,&mov));
        }
        assert(rs8_ps_coords(&p,v,&face));
        rs8_raster(&cpu,v,&p,&face);
        RS8PSBatch batch={.position=v,.face=&face,.visible=1,.capacity=1};
        assert(rs8_ps_enqueue(&gpu,&p,&batch));
    }
    compute_only=compute;
    failed=false;
    fail=replay;
    rs8_drain(NULL);
    fail=compute_only=false;
    assert(failed==replay && submissions==before+(unsigned)__builtin_popcount(mask) && !rs8_pending());
    const int *offset=dx8+origin8(n);
    for (unsigned i=0; i<n; ++i) {
        RS8View c=rs8_sample_view(cpu.view[0],i), g=rs8_sample_view(gpu.view[0],i);
        for (unsigned x=32; x<=49; ++x) {
            unsigned at=8*c.stride+x, rgb=0, z=0;
            if ((mask & (1u<<i)) && (x>32 || offset[i]>0)) {
                int dx=0;
                if ((mode || !rs8_legacy_profile) && (x==32 || mask!=(1u<<n)-1)) {
                    for (unsigned j=0; j<n; ++j) if ((mask & (1u<<j)) && (x>32 || offset[j]>0)) {
                        dx=offset[j];
                        break;
                    }
                }
                float t=((int)x-32)*256-16;
                unsigned red=(unsigned)(fmaxf(0.f,t+dx)*255/8192+.5f);
                if (255-red>127) {
                    rgb=(red<<16)|((255-red)<<8)|64;
                    z=rs8_z(.25f+(t+offset[i])/16384);
                }
            }
            if (c.xrgb[at]!=rgb || g.xrgb[at]!=rgb || c.depth[at]!=z || g.depth[at]!=z)
                fprintf(stderr,"colour %ux mask=%x shader=%u tap=%u x=%u want=%06x/%u CPU=%06x/%u Metal=%06x/%u\n",
                        n,mask,mode,i,x,rgb,z,c.xrgb[at],c.depth[at],g.xrgb[at],g.depth[at]);
            assert(c.xrgb[at]==rgb && g.xrgb[at]==rgb && c.depth[at]==z && g.depth[at]==z);
        }
    }
    assert(!memcmp(a.gpu,b.gpu,n*ND2_GPU_BYTES));
    state=saved;
    free(a.pixels);
    free(a.gpu);
    free(b.gpu);
}

// At x=32, the first column lies 1/8 pixel to the left of this
// one-pixel-wide triangle. The positive taps can still be covered.
// Red extrapolates above one, green specular below zero. Both clamp
// before modulation/addition, while blue stays inside the colour range.
static void legacy_color_samples8(unsigned n, bool compute, bool replay)
{
    unsigned saved = state, before = submissions;
    ND2 a = {.pixels=calloc(1,XPDM_BYTES), .gpu=calloc(n,ND2_GPU_BYTES), .gpu_capacity=n};
    ND2 b = {.pixels=a.pixels, .gpu=calloc(n,ND2_GPU_BYTES), .gpu_capacity=n};
    RS8Packet q = {.op=RS8_DRAW, .version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
        .width=64, .height=64, .count=1, .fvf=0x1c4,
        .style={.shade=2, .cull=1, .specular=1,
            .stage={.color=4, .color1=2, .color2=0, .alpha=2, .alpha1=2,
                    .u=3, .v=3, .min=1, .mag=1, .mip=1}},
        .image={.width=1, .height=1, .levels=1, .format=RS8_8888, .offset={XPDM_HEAP}, .pitch={4}}};
    RS8Target cpu, gpu;
    assert(a.pixels && a.gpu && b.gpu && !rs8_pending() && rs8_legacy_profile);
    a.pixels[XPDM_HEAP/4] = 0xff808080;
    assert(rs8_target(&cpu,NULL,1,&a,&q) && rs8_target(&gpu,NULL,1,&b,&q));
    cpu.aa = gpu.aa = sample_bits8(n, (1u<<n)-1);
    RS8Vertex v[6];
    quad(v,32.125f,0,1,64,1);
    for (unsigned i = 0; i < 3; ++i) {
        v[i].diffuse = i==1 ? 0xff008000 : 0xffff8080;
        v[i].secondary = i==1 ? 0x0000ff00 : 0;
        v[i].u = v[i].v = .5f;
        v[i].rw = 1.f;
    }
    compute_only = compute;
    failed = false;
    fail = replay;
    rs8_triangle(&cpu,v);
    assert(rs8_enqueue(&gpu,v));
    rs8_drain(NULL);
    fail = compute_only = false;
    assert(failed==replay && submissions==before+n && !rs8_pending());
    for (unsigned i = 0; i < n; ++i) {
        RS8View c=rs8_sample_view(cpu.view[0],i), g=rs8_sample_view(gpu.view[0],i);
        unsigned at=8*c.stride+32, expected=dx8[origin8(n)+i]>=32 ? 0x804048 : 0;
        if (c.xrgb[at]!=expected || g.xrgb[at]!=expected)
            fprintf(stderr,"legacy colour %ux tap=%u want=%06x CPU=%06x Metal=%06x\n",
                    n,i,expected,c.xrgb[at],g.xrgb[at]);
        assert(c.xrgb[at]==expected && g.xrgb[at]==expected);
    }
    assert(!memcmp(a.gpu,b.gpu,n*ND2_GPU_BYTES));
    state=saved;
    free(a.pixels);
    free(a.gpu);
    free(b.gpu);
}

static void mesh_samples8(bool recovery, bool deferred)
{
    enum { W = 128, H = 128, N = 192 };
    typedef struct { float x, y, z; uint32_t diffuse; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .page=mesh_page, .context=input,
             .gpu=calloc(4, ND2_GPU_BYTES), .gpu_capacity=4};
    assert(input && d.gpu && d.pixels && !rs8_pending());
    RS8Packet q = {.op=RS8_MODEL | RS8_D24S8, .version=RS8_VERSION_XRGB, .cards=1,
        .size=sizeof q, .width=W, .height=H, .vertices=0x100000, .bytes=3*sizeof(Vertex),
        .indices=0x110000, .index_stride=6, .primitive=RS8_SINGLE, .count=N,
        .stride=sizeof(Vertex), .fvf=0x42, .style={.cull=1, .shade=2,
            .stage={.color=1, .alpha=1}, .z=1, .write_z=1, .compare_z=8}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    target.aa = RS8_AA4 | RS8_AA_MASK;
    RS8Transform t = {.width=W, .height=H, .far_z=0x3f800000u};
    for (unsigned j = 0; j < 4; ++j) t.world[5*j] = t.view[5*j] = t.projection[5*j] = 0x3f800000;
    Vertex v[] = {{-.875f,.875f,.25f,~0u},{.875f,.875f,.25f,~0u},{-.875f,-.875f,.25f,~0u}};
    if (rs8_legacy_profile) {
        // A two-pixel-wide ramp starting at x=8+1/8. Each tap sees
        // the same colour even when the centre is outside the mesh.
        v[0].x = v[2].x = 8.125f / 64.f - 1.f;
        v[1].x = 10.125f / 64.f - 1.f;
        v[0].diffuse = v[2].diffuse = 0xff8000ff;
        v[1].diffuse = 0xff0080ff;
    }
    memcpy(input, v, sizeof v);
    for (unsigned j = 0; j < N*3; ++j) ((uint16_t *)(input+0x10000))[j] = j%3;
    if (!rs8_metal_alpha_supported()) {
        assert(!rs8_mesh_triangles(&d, &target, &t, NULL) && !rs8_pending());
        free(input);
        free(d.gpu);
        free(d.pixels);
        return;
    }
    assert(rs8_mesh_triangles(&d, &target, &t, NULL));
    mesh_error = recovery;
    RS8Stats before = rs8_stats;
    memset(input, 0xff, MESH8_DATA);
    if (deferred) {
        d.state.active = ND2_XRGB;
        d.gpu_finish = rs8_flush;
        d.gpu_samples = 4;
        late_error = recovery;
        assert(rs8_submit_end(&d) && d.fence && rs8_pending());
        unsigned polls = 0;
        while (d.fence->busy()) {
            assert(++polls < 10000000);
            if (!(polls & 255)) nanosleep(&(struct timespec){.tv_nsec=10000}, NULL);
        }
        assert(rs8_stats.replays == before.replays + (recovery ? 3 : 0));
    }
    rs8_flush();
    mesh_error = late_error = false;
    assert(!rs8_pending() && !d.fence);
    assert(rs8_stats.replays == before.replays + (recovery ? 4 : 0) && rs8_stats.refused == before.refused);
    for (unsigned i = 0; i < 4; ++i) {
        RS8View plane = rs8_sample_view(target.view[0], i);
        RS8Offset p = rs8_offset(3+i);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            int u = x*256+p.x, v = y*256+p.y;
            bool hit = u >= 8*256 && v >= 8*256 && u+v < W*256;
            unsigned rgb = 0xffffff;
            if (rs8_legacy_profile) {
                int dx = u - (8*256+32), dy = v - 8*256;
                hit = dx >= 0 && dy >= 0 && dx*56 + dy < 112*256;
                if (hit) {
                    unsigned red = 136 - 64*(x-8), green = x == 8 ? 0 : 64*(x-8) - 8;
                    rgb = (red<<16) | (green<<8) | 255;
                }
            }
            unsigned at = y*plane.stride+x;
            assert(plane.xrgb[at] == (hit ? rgb : 0));
            assert(plane.d24s8[at] == (hit ? 0x40000000u : 0));
        }
    }
    free(input);
    free(d.gpu);
    free(d.pixels);
}
