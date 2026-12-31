// Direct, projected and dependent reads. A full-register overwrite must
// use the old coordinates of every helper lane, even after the source
// textures and program have been overwritten for a later frame.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "test-cube-lod.inc"

// The two rows of a quad sample a single face or start at its edge.
static void cube_span_path8(unsigned mode, unsigned test, bool replay, bool warming)
{
    enum { W = 32, H = 24 };
    ND2 d = {.pixels=calloc(1,XPDM_BYTES), .gpu=calloc(1,ND2_GPU_BYTES)};
    RS8Packet q = {.version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
                   .width=W, .height=H, .count=H, .style={.cull=1, .shade=2}};
    RS8Target target;
    assert(d.pixels && d.gpu && !rs8_pending() && rs8_target(&target,NULL,1,&d,&q));
    RS8PS20State s = {0};
    uint16_t *pixels = (uint16_t *)((uint8_t *)d.pixels + XPDM_HEAP);
    cube_span8(&s,mode,XPDM_HEAP,pixels,test);
    RS8PSFace faces[H] = {0};
    RS8Vertex v[3*H];
    uint32_t seed = state;
    for (unsigned y = 0; y < H; y += 2) {
        // D3D8 pixel centres are at integer coordinates.
        quad(v+3*y,-.5f,y-.5f,W,2,1);
        for (unsigned i = 0; i < 6; ++i)
            faces[y+i/3].v[i%3].t[0] = cube_span_coord8(y/2,v[3*y+i].y-y+cube_span_t8(test,0));
    }
    state = seed;
    for (unsigned i = 0; i < H; ++i) assert(rs8_ps_coords(&s.base,v+3*i,faces+i));
    RS8PSBatch batch = {.position=v, .face=faces, .visible=H, .capacity=H};
    if (warming) {
        // A missing pipeline is an ordinary CPU draw. Never submit a
        // partially built PS 2.0 or sample-position pipeline for replay.
        target.aa = RS8_AA2;
        assert(!rs8_enqueue(&target, v) && !rs8_pending());
        target.aa = 0;
        assert(!rs8_ps_enqueue(&target, &s.base, &batch) && !rs8_pending());
        RS8Stats before = rs8_stats;
        rs8_submit_expanded(&target, &q, &s.base, &batch);
        assert(!rs8_pending() && rs8_stats.direct == before.direct + H &&
               rs8_stats.metal == before.metal && rs8_stats.replays == before.replays &&
               rs8_stats.refused == before.refused);
    } else {
        assert(rs8_ps_enqueue(&target,&s.base,&batch));
    }
    memset(pixels,0xee,6*CUBE_SPAN_WORDS*sizeof *pixels);
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned want = cube_span_rgb8(test,y&1);
        unsigned got = target.view[0].xrgb[y*ND2_GPU_PITCH+x] & 0xffffff;
        if (got != want) fprintf(stderr,"Cube mode %u test %u face %u replay %u at %u,%u expected %06x got %06x\n",
                                 mode,test,y/4,replay,x,y,want,got);
        assert(got == want);
    }
    free(d.pixels);
    free(d.gpu);
}


static void cube_span_metal8(unsigned mode, unsigned test, bool replay)
{
    cube_span_path8(mode, test, replay, false);
}

// Keep each direction inside one implicit quad or cross a seam in the
// middle of it. Also vary only Z (two texels) and only the vector length.
static void cube_lod_metal8(unsigned mode, unsigned sample, bool replay)
{
    bool dependent = mode >= STEP_AR;
    unsigned W = 32, H = dependent ? 2 : 4;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
                   .width=W, .height=H, .count=2, .style={.cull=1, .shade=2}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8PS20State s = {0};
    uint16_t *pixels = (uint16_t *)((uint8_t *)d.pixels + XPDM_HEAP);
    cube_levels8(pixels);
    if (dependent) dependent_program8(&s, mode, XPDM_HEAP, pixels);
    else cube_program8(&s, mode, XPDM_HEAP);
    RS8PSFace faces[2] = {0};
    RS8Vertex v[6];
    uint32_t seed = state;
    quad(v, 0, 0, W, H, 1);
    state = seed;
    for (unsigned i = 0; i < 6; ++i) {
        if (dependent) {
            dependent_input8(&faces[i/3].v[i%3], mode, sample ? v[i].y : 0.f);
            continue;
        }
        RS8Color t = {1, 0, 0, 1};
        if (!sample) t.z = 1.f + (v[i].x - 14.5f)/64;
        if (sample == 1) t.z = (v[i].y - 1.5f)*.5f;
        if (sample == 2) t.x += v[i].x*.5f;
        faces[i/3].v[i%3].t[0] = t;
    }
    for (unsigned i = 0; i < 2; ++i) assert(rs8_ps_coords(&s.base, v + 3*i, faces+i));
    RS8PSBatch batch = {.position=v, .face=faces, .visible=2, .capacity=2};
    assert(rs8_ps_enqueue(&target, &s.base, &batch));
    memset(pixels, 0xee, 6*176);
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned got = target.view[0].xrgb[y * ND2_GPU_PITCH + x] & 0xffffff;
        assert(got == (sample == 1 ? 0x00ff00u : 0xff0000u));
    }
    free(d.pixels);
    free(d.gpu);
}

static void pixel_program20(bool replay, bool wide, bool two_sided, bool srgb, bool aniso, bool counted,
                            bool mrt, unsigned extended)
{
    enum { width = 128, height = 64 };
    uint8_t *ram = calloc(1, XPDM_BYTES);
    ND2 a = {.pixels=(uint32_t *)ram, .gpu=calloc(1, ND2_GPU_BYTES)};
    ND2 b = {.pixels=(uint32_t *)ram, .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(ram && a.gpu && b.gpu);
    RS8Packet q = {.version=wide ? RS8_VERSION_XRGB : RS8_VERSION, .size=sizeof q, .cards=1,
                   .width=width, .height=height, .count=2, .style={.cull=1, .shade=2}};
    RS8Target ref, test;
    if (two_sided) q.op |= RS8_D24S8;
    assert(rs8_target(&ref, NULL, 1, &a, &q) && rs8_target(&test, NULL, 1, &b, &q));
    RS8Vertex v[6];
    quad(v, 0, 0, width, height, 1);
    unsigned before = submissions, passes = rendered;
    for (unsigned j = 0; j < 6; ++j) v[j].diffuse = 0xff112233;
    for (unsigned j = 0; j < 2; ++j) rs8_triangle(&ref, v + 3*j);
    assert(rs8_enqueue(&test, v));
    if (counted || mrt) {
        // The background precedes BEGIN. TEXKILL discards one quarter
        // of the next quad before it can touch depth or stencil.
        rs8_flush();
        assert(submissions == before+1 && rendered == passes+1);
        ++before;
        ++passes;
        ref.counting = test.counting = counted;
    }
    q.style.z = q.style.write_z = 1;
    if (srgb && wide) q.style.blend = RS8_POST_SRGB;
    q.style.compare_z = 8;
    if (two_sided) {
        // Reverse only one triangle. Both t6 (kill/depth) and t7
        // (dependent texture reads) must follow its new vertex order.
        rs8_reverse(v + 3, NULL);
        q.preserve_winding = 1;
        ref.depth = test.depth = (RS8Depth9){rs8_two_sided(8, 2, 2, 7), 8, 2, 2, 3, 0x93, 255, 255};
    }
    enum { pitch = width * 4 + 16, space = pitch * height + 16 };
    RS8Multiple9 mr = {.mask=7}, mt = {.mask=7};
    if (mrt) {
        // Two independent copies, padded rows and guards beyond each surface.
        ref.multiple = &mr;
        test.multiple = &mt;
        q.style.blend |= 1;
        q.style.source = 5;
        q.style.destination = 6;
        for (unsigned k = 0; k < 3; ++k) {
            unsigned blend = q.style.blend | (8u << k);
            if (wide && k != 1) blend |= RS8_DEST_ALPHA | (1 << 8) | (2 << 12) | (1 << 16);
            uint8_t *row = ram + XPDM_BYTES - (k+1)*2*space;
            memset(row, 0x52 + k, 2*space);
            mr.extra[k] = (RS8Attachment9){row, pitch-k*4, blend, 0};
            mt.extra[k] = (RS8Attachment9){row+space, pitch-k*4, blend, 0};
        }
    }
    RS8PS20State s = {.base.model20=1};
    const unsigned words[] = {
        0x0200001f, 0x80000000, 0xb00f0007, 0x0200001f, 0x80000000, 0xb00f0006,
        0x0200001f, 0x90000000, 0xa00f080f, 0x0200001f, 0x90000000, 0xa00f0806,
        0x0200001f, 0x98000000, 0xa00f0800,
        0x01000041, 0xb00f0006,                         // texkill t6
        0x03010042, 0x800f0000, 0xb0e40007, 0xa0e4080f, // texldp r0,t7,s15
        0x03000005, 0x800f0001, 0x80e40000, 0xa0e4001e, // mul r1,r0,c30
        0x03020042, 0x800f0001, 0x80e40001, 0xa0e40806, // texldb r1,r1,s6
        0x03000042, 0x800f0002, 0xb0e40006, 0xa0e40800, // texld r2,t6,s0
        0x04000012, 0x800f000b, 0xa0e4001f, 0x80e40001, 0x80e40002, // lrp r11,c31,r1,r2
        0x02000001, 0x900f0800, 0xb0aa0006,             // mov oDepth,t6.z
        0x02000001, 0x800f0800, 0x80e4000b
    };
    RS8PS20Code code = {.size = sizeof words / 4};
    memcpy(code.code, words, sizeof words);
    if (mrt) {
        for (unsigned k = 0; k < 3; ++k) {
            code.code[code.size++] = 0x02000001;
            code.code[code.size++] = 0x800f0801 + k;
            code.code[code.size++] = 0x80e40000 + k;
        }
    }
    RS8PS20Info info;
    if (extended >= 2) {
        // Keep a normal dependent read in r3. Overwrite the coordinates
        // in r1 with a predicated, swizzled TEXLDD except for blue.
        // Invert p0 for the complementary MOV. Both use the same r1.
        const unsigned sub[] = {
            0x03020042, 0x800f0003, 0x80e40001, 0xa0e40806,
            0x0200005b, 0x800f001b, 0x80e40001,
            0x0200005c, 0x800f001c, 0x80e40001,
            0x0301005e, 0xb00f1000, 0xa0e4001f, 0xa0aa001f,
            0x1600005d, 0x800f0001, 0xb0e41000, 0x80e40001, 0xa0c60806, 0x80e4001b, 0x80e4001c,
            0x13000001, 0x800f0001, 0xbde41000, 0x80e40003
        };
        unsigned at = 25;
        assert(code.code[at] == 0x03020042);
        memmove(code.code + at + sizeof sub/4, code.code + at + 4, (code.size - at - 4) * 4);
        memcpy(code.code + at, sub, sizeof sub);
        code.size += sizeof sub/4 - 4;
        if (extended == 4) {
            // Split neighbouring pixels, then let derivatives and
            // dependent reads observe both sides of the merge.
            const unsigned branch[] = {
                0x02010029, 0xb0000007, 0xa000001d, // if_gt t7.x,c29.x
                0x03000002, 0x80010001, 0x80e40001, 0xa055001d, 42,
                0x02000001, 0x80020001, 0xa0aa001d, 43,
                0x01000026, 0xf0e40000, 0x0201002d, 0xb0550007, 0xa0ff001d,
                0x03000002, 0x80010001, 0x80e40001, 0xa0aa001d, 39,
                0x0301005e, 0xb00f1000, 0xb0000007, 0xa000001d,
                0x0200001a, 0xa0e41000, 0xbd001000
            };
            const unsigned subroutine[] = {28, 0x0100001e, 0xa0e41000,
                                            0x02000001, 0x80010001, 0xa0ff001d, 28};
            unsigned n = code.size;
            memmove(code.code+at+sizeof branch/4, code.code+at, (n-at)*4);
            memcpy(code.code+at, branch, sizeof branch);
            n += sizeof branch/4;
            memcpy(code.code+n, subroutine, sizeof subroutine);
            n += sizeof subroutine/4;
            s.constants[29] = (RS8Color){1.03125f, .75f, .25f, 1.03125f};
            RS8PS2Controls controls = {.count={2}};
            assert(rs8_ps20_parse(&info, s.inst, code.code, n, 3, &controls));
        } else if (extended == 3) {
            // Let all four helpers compute derivatives in a subroutine.
            // One path takes an early break after callnz, the other
            // repeats the call three times before writing the outputs.
            const unsigned branch[] = {
                0x01000026, 0xf0e4000f, 0x0200001a, 0xa0e417ff, 0xe0e4080f,
                0x01000028, 0xede4080f, 0x01000019, 0xa0e417ff, 42,44,43,39
            };
            unsigned flow[160], n = 17, end = code.size - (mrt ? 15 : 6);
            assert(code.code[n] == 0x03010042 && code.code[end] == 0x02000001);
            memcpy(flow, code.code, n*4);
            memcpy(flow+n, branch, sizeof branch);
            n += sizeof branch/4;
            memcpy(flow+n, code.code+end, (code.size-end)*4);
            n += code.size-end;
            flow[n++] = 28; flow[n++] = 0x0100001e; flow[n++] = 0xa0e417ff;
            memcpy(flow+n, code.code+17, (end-17)*4);
            n += end-17;
            flow[n++] = 28;
            RS8PS2Controls controls = {.booleans = wide << 15, .count = {[15] = 3}};
            assert(rs8_ps20_parse(&info, s.inst, flow, n, 2, &controls));
        } else assert(rs8_ps20_stream(&info, s.inst, code.code, code.size, 2));
        assert(info.dependent == (0x40 | RS8_PS2A_QUAD));
    } else if (extended) {
        // Consume all 512 slots, including the cube, TEXLDB, TEXLDP,
        // TEXKILL, LRP and depth export costs. Keep r31 live across
        // both program-page boundaries and check the MRT outputs.
        unsigned data[RS8_PS2X_WORDS], n = sizeof words / 4 - 3;
        memcpy(data, code.code, 4*n);
        assert(rs8_ps20_stream(&info, NULL, code.code, code.size, 1));
        unsigned count = RS8_PS2X_SLOTS - info.slots;
        s.constants[29] = (RS8Color){1,1,1,1};
        for (unsigned k = 0; k < count; ++k) {
            unsigned op[] = {0x04000004, 0x800f001f, k ? 0x80e4001f : 0x80e4000b, 0xa0e4001d, 0xa0e40000};
            memcpy(data + n, op, sizeof op);
            n += 5;
        }
        unsigned tail = sizeof words / 4 - 3;
        code.code[tail+2] = 0x80e4001f;
        memcpy(data+n, code.code+tail, (code.size-tail)*4);
        n += code.size-tail;
        assert(n > 2*RS8_PS2X_PAGE && rs8_ps20_stream(&info, s.inst, data, n, 1) && info.slots == 512);
    } else assert(rs8_ps20_decode(&info, s.inst, &code));
    assert(info.coords == 0xc0 && info.samples == 0x8041 && info.cubes == 1 && info.writes_depth);
    if (extended < 2) assert(info.dependent == 0x40);
    s.outputs = info.outputs;
    assert(s.outputs == (mrt ? 15 : 1));
    s.base.program.count = info.count;
    s.base.program.coords = info.coords;
    s.base.program.samples = info.samples;
    s.base.program.writes_depth = info.writes_depth;
    s.base.cubes = info.cubes;
    s.helpers = info.dependent;
    s.constants[30] = (RS8Color){4, 3, 1, 1};
    s.constants[31] = (RS8Color){.75f, .5f, .25f, 1};
    unsigned head = XPDM_HEAP;
    for (unsigned i = 0; i < 16; ++i) if (info.samples & (1u << i)) {
        RS8PSMap *map = rs8_ps_mutable(&s.base, i);
        map->stage = (RS8Stage){.u=1, .v=1, .min=1, .mag=1, .mip=2};
        if (two_sided && i == 15) {
            map->stage.u = 4;
            map->stage.v = 2;
            rs8_set_border(&map->stage, 0x807f21b3);
        } else if (two_sided && i == 6) {
            map->stage.u = 5;
            map->stage.v = 2;
        }
        if (srgb) map->stage.u |= RS8_SRGB_READ;
        if (aniso && i) map->stage.min = i == 6 ? 6 : 10;
        // Combine the dependent TEXLDB's W with a sampler bias on s6,
        // including the lower bound and an independent sRGB flag.
        if (i == 6 && srgb) rs8_set_levels(&map->stage, wide ? 0xbf400000u : 0x3fa00000u, two_sided);
        unsigned bytes = srgb ? 4 : 2;
        for (unsigned j = 0; j < (i ? 1u : 6u); ++j) {
            RS8Image *im = &map->face[j];
            *im = (RS8Image){.width=i == 15 ? 5 : 8, .height=i == 15 ? 3 : 8,
                             .format=srgb ? RS8_8888 : RS8_565, .levels=i == 6 ? 4 : 1};
            for (unsigned level = 0; level < im->levels; ++level) {
                im->offset[level] = head;
                im->pitch[level] = bytes * (im->width >> level);
                for (unsigned t = 0; t < (im->height >> level) * (im->width >> level); ++t) {
                    uint32_t color = 0x40121234u + 0x3b151065u*t + j*743 + 17*i + 1265*level;
                    memcpy(ram + head, &color, bytes);
                    head += bytes;
                }
                head = (head + 3) & ~3u;
            }
        }
    }
    RS8PSFace extra[2] = {0};
    for (unsigned i = 0; i < 6; ++i) {
        RS8PSUV *t = &extra[i/3].v[i%3];
        float x = v[i].x / width, y = v[i].y / height;
        t->t[6] = (RS8Color){x, y, .25f, x-.25f};
        // Homogeneous rescaling must not shift the 2D TEXLDP sample.
        float q = srgb ? 0x1p-110f : 2.f;
        t->t[7] = (RS8Color){((aniso ? 128*x : 2*x)-.125f)*q, y*q, 1, q};
    }
    for (unsigned j = 0; j < 2; ++j) {
        assert(rs8_ps_coords(&s.base, v + 3*j, extra+j));
        rs8_raster(&ref, v + 3*j, &s.base, extra+j);
    }
    RS8PSBatch batch = {.position=v, .face=extra, .visible=2, .capacity=2};
    assert(rs8_ps_enqueue(&test, &s.base, &batch) && submissions == before);
    memset(ram + XPDM_HEAP, 0xff, head - XPDM_HEAP);
    memset(&s, 0, sizeof s);
    memset(v, 0, sizeof v);
    memset(extra, 0, sizeof extra);
    fail = replay;
    rs8_drain(counted || mrt ? &test : NULL);
    fail = false;
    assert(submissions == before+1 && rendered == passes + !(counted || mrt) && !rs8_pending());
    assert(!memcmp(a.gpu, b.gpu, ND2_GPU_BYTES));
    unsigned n = 0;
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        unsigned at = test.view[0].stride * y + x;
        if (two_sided) {
            unsigned ds = test.view[0].d24s8[at];
            unsigned stencil = x + 2*y < width ? 0x93 : 1;
            assert(ds == (x < width/4 ? 0 : 0x40000000 | stencil));
            n += !!ds;
        } else n += test.view[0].depth[at] == 16384;
    }
    assert(n == width * height * 3 / 4);
    assert(ref.samples == (counted ? n : 0) && test.samples == ref.samples);
    if (mrt) for (unsigned k = 0; k < 3; ++k) {
        assert(!memcmp(mr.extra[k].pixels, mt.extra[k].pixels, space));
        assert(mr.extra[k].pixels[0] == 0x52 + k);
        assert(memcmp(mr.extra[k].pixels, mr.extra[k].pixels + width, width));
    }
    free(a.gpu);
    free(b.gpu);
    free(ram);
}
