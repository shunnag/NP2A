// Exercise independent W addressing, a 1x1xN mip tail and a footprint
// entirely along Z. Compare the delayed Metal draw and CPU replay with
// analytically chosen colours after overwriting the original allocation.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "test-volume-span.inc"

static void volume_span_metal8(unsigned mode, unsigned test, bool replay)
{
    enum { W = 32, H = 24 };
    ND2 d = {.pixels=calloc(1,XPDM_BYTES), .gpu=calloc(1,ND2_GPU_BYTES)};
    RS8Packet q = {.version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
                   .width=W, .height=H, .count=H, .style={.cull=1, .shade=2}};
    RS8Target target;
    assert(d.pixels && d.gpu && !rs8_pending() && rs8_target(&target,NULL,1,&d,&q));
    RS8PS20State s = {0};
    uint32_t *pixels = (uint32_t *)((uint8_t *)d.pixels + XPDM_HEAP);
    volume_span8(&s,mode,XPDM_HEAP,pixels,test);
    RS8PSFace faces[H] = {0};
    RS8Vertex v[3*H];
    uint32_t seed = state;
    for (unsigned y = 0; y < H; y += 2) {
        // D3D8 pixel centres are at integer coordinates.
        quad(v+3*y,-.5f,y-.5f,W,2,1);
        for (unsigned i = 0; i < 6; ++i)
            faces[y+i/3].v[i%3].t[0] = volume_span_coord8(test,v[3*y+i].y-y);
    }
    state = seed;
    for (unsigned i = 0; i < H; ++i) assert(rs8_ps_coords(&s.base,v+3*i,faces+i));
    RS8PSBatch batch = {.position=v, .face=faces, .visible=H, .capacity=H};
    assert(rs8_ps_enqueue(&target,&s.base,&batch));
    memset(pixels,0xee,VOLUME_SPAN_WORDS*sizeof *pixels);
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned want = volume_span_rgb8(test,y&1);
        unsigned got = target.view[0].xrgb[y*ND2_GPU_PITCH+x] & 0xffffff;
        if (got != want) fprintf(stderr,"Volume mode %u test %u pair %u replay %u at %u,%u expected %06x got %06x\n",
                                 mode,test,y/2,replay,x,y,want,got);
        assert(got == want);
    }
    free(d.pixels);
    free(d.gpu);
}

static unsigned slice_value(unsigned level, unsigned slice, bool odd)
{
    // A step of 32 keeps the 1/32 W interpolation exact with 19 slices.
    return 32 + level*32 + (odd ? ((3*slice + slice/8) % 5)*32 : 8*slice);
}

static void volume_program(unsigned program, unsigned mode, unsigned filter, bool replay,
                           unsigned format, unsigned finest, bool alpha, bool odd)
{
    enum { W = 64, H = 16 };
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
                   .width=W, .height=H, .count=2, .style={.cull=1, .shade=2}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8PS20State state20 = {0};
    RS8PSState *ps = &state20.base;
    unsigned sampler = program == 3 ? 15 : 0;
    if (!program) {
        ps->program.addressing = 1;
    } else if (program == 1) {
        RS8PSCode fn = {.size=5,.code={66,0xb00f0000,1,0x800f0000,0xb0e40000}};
        assert(rs8_ps_decode(&ps->program, &fn));
    } else if (program == 2) {
        RS8PS14Code fn = {.size=4,.code={RS8_PS14,66,0x800f0000,0xb0e40000}};
        assert(rs8_ps14_decode(&ps->program, &fn));
    } else {
        RS8PS20Code fn = {.size=13, .code={
            0x0200001f,0x80000000,0xb00f0000, 0x0200001f,0xa0000000,0xa00f080f,
            0x03000042,0x800f0000,0xb0e40000,0xa0e4080f, 0x02000001,0x800f0800,0x80e40000}};
        if (alpha) fn.code[12] = 0x80ff0000; // mov oC0, r0.aaaa
        RS8PS20Info info;
        assert(rs8_ps20_decode(&info, state20.inst, &fn) && info.cubes == 0x80000000u);
        state20.outputs = info.outputs;
        ps->model20 = 1;
        ps->program.count = info.count;
    }
    ps->cubes = rs8_volume_bit(sampler);
    ps->program.samples = 1u << sampler;
    ps->program.coords = 1;
    RS8PSMap *map = rs8_ps_mutable(ps, sampler);
    map->stage = (RS8Stage){.color=2,.color1=2,.alpha=2,.alpha1=2,.u=3,.v=3,
                            .min=filter ? 2 : 1,.mag=filter ? 2 : 1,.mip=3};
    if (filter == 2) rs8_set_levels(&map->stage, 0x3f000000, 0); // +0.5
    if (format) rs8_set_levels(&map->stage, 0, finest);
    map->depth = odd ? 19 : 16;
    map->address_w = mode;
    map->border = odd ? 0xff000000 : 0xff101010;
    RS8Image *image = map->face;
    *image = (RS8Image){.width=odd ? 11 : 4, .height=odd ? 7 : 2, .format=RS8_8888};
    if (format) *image = (RS8Image){.width=8,.height=8,.format=format};
    unsigned at = XPDM_HEAP;
    for (unsigned i = 0; i < 5; ++i) {
        if (format) {
            unsigned block = rs8_block_bytes(format);
            unsigned step = block ? block : rs8_pixel_bytes(format);
            unsigned n = i < 3 ? 8 >> i : 1, units = block ? (n+3)/4 : n;
            unsigned pitch = units*step + 16;
            assert(rs8_append_level(image, at, pitch));
            for (unsigned z = 0; z < (16u >> i); ++z) {
                // Alternate white and transparent black in Z. At the
                // top level, test a constant UV right on a texel edge.
                for (unsigned y = 0; y < units; ++y) {
                    for (unsigned x = 0; x < units; ++x) {
                        bool white = ((z+i+1)&1) && (i || (x == units*3/4 && y == units*3/4));
                        uint8_t *p = (uint8_t *)d.pixels + at + x*step;
                        memset(p, white ? 255 : 0, step);
                        if (white && rs8_signed_uv(format)) {
                            // Positive endpoints, with X=0 on X8L8V8U8.
                            uint32_t one = format == RS8_V8U8 ? 0x7f7f : format == RS8_L6V5U5 ? 0xfdef :
                                           format == RS8_X8L8V8U8 ? 0xff7f7f :
                                           format == RS8_Q8W8V8U8 ? 0x7f7f7f7f : 0x7fff7fff;
                            memcpy(p, &one, step);
                        }
                        if (white && rs8_snorm_bytes(format)) {
                            uint64_t one = format == RS8_CXV8U8 ? 0x7f7f :
                                           format == RS8_A2W10V10U10 ?
                                (3u<<30) | (511u<<20) | (511u<<10) | 511u : UINT64_C(0x7fff7fff7fff7fff);
                            memcpy(p, &one, step);
                        }
                        if (white && rs8_float_bytes(format)) {
                            unsigned size = format < RS8_R32F ? 2 : 4, one = size == 2 ? 0x3c00 : 0x3f800000;
                            for (unsigned j = 0; j < step; j += size) memcpy(p+j, &one, size);
                        }
                        // Equal DXT1 endpoints use selector 3 for transparent black.
                        if (format == RS8_DXT1) memset(p + 4, white ? 0 : 255, 4);
                    }
                    at += pitch;
                }
            }
            at += 16;
            continue;
        }
        unsigned w = rs8_volume_dim(image->width,i), h = rs8_volume_dim(image->height,i), dcount = map->depth >> i;
        unsigned pitch = 4*w + 12;
        assert(rs8_append_level(image, at, pitch));
        for (unsigned z = 0; z < dcount; ++z) {
            unsigned value = slice_value(i,z,odd);
            for (unsigned y = 0; y < h; ++y) {
                for (unsigned x = 0; x < w; ++x) d.pixels[at/4+x] = 0xff000000 | value*0x10101;
                at += pitch;
            }
        }
        at += 16;
    }
    assert(rs8_volume_valid(image, map->depth, XPDM_HEAP, at-16));
    assert(!rs8_volume_valid(image, map->depth, XPDM_HEAP, at-17));
    RS8Vertex v[6];
    RS8PSFace extra[2] = {0};
    uint32_t seed = state;
    if (format) quad(v, -.5f, -.5f, W, 18, 1);
    else quad(v, 0, 0, W, H, 1);
    state = seed;
    for (unsigned j = 0; j < 6; ++j) {
        float z = (v[j].x + (format ? .5f : 0.f)) / (filter == 2 ? 4.f : 32.f) - .5f;
        float uv = format ? .75f : .5f;
        extra[j/3].v[j%3].t[0] = (RS8Color){uv,uv,z,1.f};
    }
    for (unsigned i = 0; i < 2; ++i) assert(rs8_ps_coords(ps, v + i*3, extra+i));
    RS8PSBatch batch = {.position=v, .face=extra, .visible=2, .capacity=2};
    assert(rs8_ps_enqueue(&target, ps, &batch));
    memset((uint8_t *)d.pixels + XPDM_HEAP, 0xee, at - XPDM_HEAP);
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    for (unsigned x = 0; x < W; ++x) {
        float z = x / (filter == 2 ? 4.f : 32.f) - .5f;
        unsigned expected = 0;
        for (unsigned i = filter == 2 ? 2 : 0; i <= (filter == 2 ? 3u : 0u); ++i) {
            int n = (odd ? 19 : 16) >> i;
            float coord = z*n - (filter ? .5f : 0.f);
            int first = (int)floorf(coord);
            float sum = 0;
            for (int j = 0; j <= !!filter; ++j) {
                int k = first + j;
                if (mode == 1) k = (k + n) % n;
                if (mode == 2) {
                    k = (k + 2*n) % (2*n);
                    if (k >= n) k = 2*n - 1 - k;
                }
                if (mode == 5 && k < 0) k = -1 - k;
                if (mode == 3 || mode == 5) k = k < 0 ? 0 : k < n ? k : n-1;
                float value = k < 0 || k >= n ? (odd ? 0 : 16) : slice_value(i,k,odd);
                float t = coord - first;
                sum += value * (!filter ? 1.f : j ? t : 1.f-t);
            }
            expected += (unsigned)sum;
        }
        if (filter == 2) expected /= 2;
        if (format) {
            int n = 16 >> finest, k = (int)floorf(z*n);
            k = k < 0 ? 0 : k < n ? k : n-1;
            bool opaque = format == RS8_565 || format == RS8_X1555 || format == RS8_X8888 ||
                          format == RS8_L8 || format == RS8_R332 || format == RS8_X4444 ||
                          format == RS8_CXV8U8 || format == RS8_L16 || format == RS8_XBGR8 || format == RS8_G16R16 ||
                          (rs8_signed_uv(format) && format != RS8_Q8W8V8U8) ||
                          (rs8_float_bytes(format) && !rs8_float_alpha(format));
            bool white = (k+finest+1)&1;
            expected = (alpha ? (white || opaque) : (white && format != RS8_A8)) ? 255 : 0;
        }
        for (unsigned y = 0; y < H; ++y) {
            unsigned got = target.view[0].xrgb[y * ND2_GPU_PITCH + x] & 0xffffff;
            unsigned missing = format == RS8_R16F || format == RS8_R32F ? 0xffff :
                               format == RS8_V8U8 || format == RS8_V16U16 || format == RS8_G16R16 ||
                               format == RS8_G16R16F || format == RS8_G32R32F ? 255 : 0;
            if (format == RS8_CXV8U8 && !alpha)
                assert(got == (expected ? 0xffff00 : 0x0000ff));
            else
                assert(got == ((expected * 0x10101) | missing));
        }
    }
    free(d.pixels);
    free(d.gpu);
}

static void volume_formats(void)
{
    unsigned runs = 0;
    for (unsigned f = RS8_565; f < RS8_SNORM_END; ++f) {
        if (!rs8_volume_format(f,RS8_VOLUME_ALL)) continue;
        for (unsigned i = 0; i < 20; ++i) {
            volume_program(3, 3, 0, i >= 10, f, i%5, (i/5)&1, false);
            ++runs;
        }
    }
    assert(runs == 780);
    puts("RS-GPU volume formats: 798720 pixels, 39 formats, five levels, RGB, alpha and replay exact");
}
