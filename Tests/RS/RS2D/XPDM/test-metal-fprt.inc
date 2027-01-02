// Extended outputs can have a different width from the emulated desktop.
// Exercise narrow and wide, sparse, mixed and full four-output batches.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void float_outputs(bool replay, bool packed, unsigned f, unsigned mode)
{
    enum { width=64, height=48, pitch=width*16+16, span=pitch*height };
    uint8_t *ram = calloc(1,XPDM_BYTES);
    ND2 a = {.pixels=(uint32_t *)ram, .gpu=calloc(1,ND2_GPU_BYTES)};
    ND2 b = {.pixels=(uint32_t *)ram, .gpu=calloc(1,ND2_GPU_BYTES)};
    assert(ram && a.gpu && b.gpu);
    bool wide = f == RS8_565 || rs8_target_bytes(f) == 4;
    RS8Packet q = {.version=wide ? RS8_VERSION_XRGB : RS8_VERSION, .size=sizeof q, .cards=1,
                   .width=width, .height=height, .count=2, .op=packed ? RS8_D24S8 : 0,
                   .style={.cull=1, .shade=2, .z=1, .write_z=1, .compare_z=8, .source=2, .destination=2}};
    if (f == RS8_565 && mode == 4) q.style.dither = 1;
    RS8Target cpu, gpu;
    assert(rs8_target(&cpu,NULL,1,&a,&q) && rs8_target(&gpu,NULL,1,&b,&q));
    RS8Multiple9 left = {0}, right = {0};
    cpu.multiple = &left;
    gpu.multiple = &right;
    unsigned before = submissions, passes = rendered;
    RS8PS20Code code = {0};
    RS8PS20State s = {.base.model20=1};
    RS8Color initial = {.125f,.25f,-.5f,.5f};
    for (unsigned k=0; k<(mode ? 4u : 1u); ++k) {
        if (k == 3) {
            code.code[code.size++] = 0x02000001; // mov_sat r0, c3
            code.code[code.size++] = 0x801f0000;
            code.code[code.size++] = 0xa0e40003;
        }
        code.code[code.size++] = 0x02000001;
        code.code[code.size++] = 0x800f0800 + k;
        code.code[code.size++] = k == 3 ? 0x80e40000 : 0xa0e40000 + k;
        s.constants[k] = (RS8Color){-.5f-k,1.5f+k,.25f,.75f};
        if (k == 2 && mode == 1) continue;
        unsigned format = f;
        if (k == 1 && rs8_target_bytes(f) <= 4 && mode == 2) format = 0;
        if (k == 2 && wide) format = f == RS8_R32F ? RS8_G16R16F : RS8_R32F;
        if (mode == 3 && k) {
            static const unsigned others[] = {0,RS8_R16F,RS8_ABGR32F,RS8_G32R32F};
            format = others[k];
        }
        if (mode == 4 && k) format = k == 1 ? 0 : k == 2 ? RS8_ABGR16F : RS8_R32F;
        bool srgb = mode >= 5 && k == mode - 4;
        if (srgb) {
            format = 0;
            s.constants[k] = (RS8Color){.25f, .25f, .25f, .75f};
        }
        unsigned blend = rs8_target_alpha(format) ? RS8_DEST_ALPHA : 0;
        if (srgb) blend = RS8_POST_SRGB | (k == 1 ? 0 : RS8_DEST_ALPHA);
        if (mode) blend |= 1u | (k ? (8u << k) : 0u);
        unsigned stride = pitch - k*4;
        uint8_t *base = ram + XPDM_BYTES - (k+1)*2*span;
        memset(base,0x5a,span);
        if (format) {
            left.extended |= 1u << k;
            if (rs8_float_bytes(format)) left.floating |= 1u << k;
            for (unsigned y=0; y<height; ++y) for (unsigned x=0; x<width; ++x)
                rs8_extended_write(base+y*stride+x*rs8_target_bytes(format),format,0,initial);
        }
        memcpy(base+span,base,span);
        RS8Attachment9 *l = k ? left.extra+k-1 : &left.first;
        RS8Attachment9 *r = k ? right.extra+k-1 : &right.first;
        *l = (RS8Attachment9){base,stride,blend,format};
        *r = (RS8Attachment9){base+span,stride,blend,format};
        if (k) left.mask |= 1u << (k-1);
        else q.style.blend = blend;
    }
    right.mask = left.mask;
    right.extended = left.extended;
    right.floating = left.floating;
    RS8PS20Info info;
    assert(rs8_ps20_decode(&info,s.inst,&code));
    s.outputs = info.outputs;
    s.base.program.count = info.count;
    assert(s.outputs == (mode ? 15 : 1));
    RS8Vertex v[6];
    quad(v,5,7,54,38,1);
    RS8PSFace face[2] = {0};
    for (unsigned i=0; i<6; ++i) v[i].z = .5f;
    for (unsigned i=0; i<2; ++i) {
        assert(rs8_ps_coords(&s.base,v+3*i,face+i));
        rs8_raster(&cpu,v+3*i,&s.base,face+i);
    }
    RS8PSBatch batch = {.position=v,.face=face,.visible=2,.capacity=2};
    assert(rs8_ps_enqueue(&gpu,&s.base,&batch));
    memset(&s,0,sizeof s);
    fail = replay;
    rs8_drain(&gpu);
    fail = false;
    assert(submissions == before+1 && rendered == passes && !rs8_pending());
    assert(!memcmp(a.gpu,b.gpu,ND2_GPU_BYTES));
    for (unsigned k=0; k<4; ++k) if (!k || (left.mask & (1u << (k-1)))) {
        RS8Attachment9 *l = k ? left.extra+k-1 : &left.first;
        RS8Attachment9 *r = k ? right.extra+k-1 : &right.first;
        if (l->format) {
            unsigned step = rs8_target_bytes(l->format);
            RS8Color p = rs8_texel(l->pixels + 19*l->pitch + 28*step,l->format);
            if (l->format == RS8_565) {
                uint16_t value;
                memcpy(&value, l->pixels + 19*l->pitch + 28*step, 2);
                // Initial RGB = (4,16,0). Slot 1 keeps green. The other slots
                // clamp red, add blue and saturate green.
                if (mode != 4) assert(value == ((mode ? 4u : 0u) << 11 |
                                      (k == 1 ? 16u : 63u) << 5 | 8u));
                assert(p.w == 1 && l->pixels[width*2] == 0x5a);
            } else if (l->format < RS8_R16F) {
                // Negative red must be clamped before additive blending.
                // Keep the masked component at its stored precision.
                bool ten = l->format == RS8_A2B10G10R10 || l->format == RS8_A2R10G10B10;
                unsigned r = mode ? (ten ? 128 : 8192) : 0;
                unsigned g = k == 1 ? (ten ? 256 : 16384) : (ten ? 1023 : 65535);
                unsigned b = k == 2 ? 0 : (ten ? 256 : 16384);
                unsigned a = !mode ? (ten ? 2 : 49151) :
                             k == 3 ? (ten ? 2 : 32768) : (ten ? 3 : 65535);
                uint32_t want[2] = {r | (g << 16), b | (a << 16)};
                if (ten) {
                    unsigned lo = l->format == RS8_A2B10G10R10 ? r : b;
                    unsigned hi = l->format == RS8_A2B10G10R10 ? b : r;
                    want[0] = lo | (g << 10) | (hi << 20) | (a << 30);
                }
                assert(!memcmp(l->pixels + 19*l->pitch + 28*step, want, step));
            } else {
                assert(p.x == (mode ? initial.x : 0.f) + (k == 3 ? 0.f : -.5f-k));
                assert(rs8_texel(l->pixels,l->format).x == initial.x);
            }
        }
        if (mode >= 5 && !l->format) {
            // Add 0.25 in linear space to sRGB 90/255, then encode
            // to 160. Preserve G, B or A according to the slot.
            const unsigned want[] = {0, 0x00a05aa0, 0xffa0a05a, 0x5aa0a0a0};
            unsigned pixel;
            memcpy(&pixel, l->pixels + 19*l->pitch + 28*4, 4);
            assert(pixel == want[k]);
        }
        assert(!memcmp(l->pixels,r->pixels,span));
    }
    // A single extended attachment also accepts pre-SM2 shading. It must
    // never take the path that writes packed colour to the desktop.
    if (!mode) for (unsigned ps=0; ps<2; ++ps) {
        const RS8PSCode mov = {.size=3, .code={1,0x800f0000,0x90e40000}};
        RS8PSState env = {0};
        if (ps) assert(rs8_ps_decode(&env.program,&mov));
        for (unsigned i=0; i<6; ++i) v[i].diffuse = ps ? 0xff00ff00 : 0xffff0000;
        for (unsigned i=0; i<2; ++i) {
            if (ps) {
                assert(rs8_ps_coords(&env,v+3*i,face+i));
                rs8_raster(&cpu,v+3*i,&env,face+i);
            } else rs8_triangle(&cpu,v+3*i);
        }
        if (ps) assert(rs8_ps_enqueue(&gpu,&env,&batch));
        else assert(rs8_enqueue(&gpu,v));
        fail = replay;
        rs8_drain(&gpu);
        fail = false;
        assert(submissions == before+2+ps && rendered == passes && !rs8_pending());
        assert(!memcmp(a.gpu,b.gpu,ND2_GPU_BYTES));
        assert(!memcmp(left.first.pixels,right.first.pixels,span));
        assert(rs8_texel(left.first.pixels + 19*pitch + 28*rs8_target_bytes(f),f).x == (ps ? 0.f : 1.f));
    }
    free(a.gpu);
    free(b.gpu);
    free(ram);
}

static void test_float_outputs(void)
{
    for (unsigned m=0; m<5; ++m)
        for (unsigned i=0; i<4; ++i) float_outputs(i & 1, i & 2, RS8_565, m);
    for (unsigned f=RS8_A2B10G10R10; f<RS8_FLOAT_END; ++f)
        for (unsigned m=0; m<5; ++m)
            for (unsigned i=0; i<4; ++i) float_outputs(i & 1, i & 2, f, m);
    for (unsigned m=5; m<=7; ++m)
        for (unsigned i=0; i<4; ++i) float_outputs(i & 1, i & 2, RS8_R32F, m);
    puts("RS-GPU R32F + sRGB: slots 1-3, X8/A8, linear blend, masks and replay OK");
    puts("RS-GPU packed 565, UNORM10/16 and FP16/32 outputs: D16 and D24S8, sparse and mixed-width MRT, masks, saturation, blend and replay OK");
}
