// Fixed-function vertex blending on the integrated GPU.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void skin_draw(ND2 *d)
{
    Machine *m = d->context;
    const unsigned one = 0x3f800000;
    RS8Model model = {
        .packet = {.version=RS8_VERSION_XRGB, .size=sizeof(RS8Packet), .cards=1,
                   .op=RS8_MODEL, .width=16, .height=16, .vertices=0x4101,
                   .count=1, .primitive=RS8_SINGLE, .style={.cull=1, .shade=2}},
        .tl = {.width=16, .height=16, .far_z=one}
    };
    RS8Packet *q = &model.packet;
    RS8Transform *t = &model.tl;
    float more[3][16] = {{0}};
    for (unsigned i = 0; i < 4; ++i) {
        t->world[5*i] = t->view[5*i] = t->projection[5*i] = one;
        for (unsigned j = 0; j < 3; ++j) more[j][5*i] = 1;
    }
    for (unsigned j = 0; j < 3; ++j) {
        more[j][0] = (float)(2u << j);
        more[j][12] = (j+1) * .125f;
    }
    for (unsigned fields = 1; fields <= 3; ++fields) {
        q->fvf = 4 + 2*fields + 0x150; // normal, diffuse, one coordinate pair
        q->stride = 36 + 4*fields;
        q->weights = fields;
        q->extra_world = 0x4fff;
        t->lighting = 1;
        q->image.levels = 1;
        RS8Skin skin;
        RS8Context ctx = {0};
        memcpy((BYTE *)m->pages + ND2_PAGE - 1, more, sizeof more);
        m->deny = 1;
        assert(!rs8_skin_open(d, &ctx, &skin, q));
        m->deny = 0;
        assert(rs8_skin_open(d, &ctx, &skin, q));
        memset((BYTE *)m->pages + ND2_PAGE - 1, 0xff, sizeof more);
        assert(rs8_camera(&ctx, t, q, NULL, NULL));
        assert(ctx.tex_offset[0] == 28 + 4*fields);
        float v[12] = {.125f,0,.5f};
        v[3+fields] = 1;
        for (unsigned sample = 0; sample < 1024; ++sample) {
            unsigned remaining = 1024;
            float x = 0, nx = 0;
            for (unsigned j = 0; j <= fields; ++j) {
                unsigned w = j == fields ? remaining : (sample*(j+1)) % (remaining+1);
                if (j < fields) v[3+j] = w / 1024.f;
                remaining -= w;
                float scale = (float)(1u << j), weight = w / 1024.f;
                x += weight * (.125f*scale + .125f*j);
                nx += weight / scale;
            }
            RS8Clip out;
            assert(rs8_transform(&ctx, (const BYTE *)v, &out));
            assert(out.p.x == x && out.p.z == .5f && out.p.w == 1);
            RS8Vec normal = rs8_weighted(&ctx, (const BYTE *)v, (RS8Vec){1,0,0,0}, true);
            assert(normal.x == nx && normal.y == 0 && normal.z == 0);
        }
        v[3] = NAN;
        RS8Clip invalid;
        assert(!rs8_transform(&ctx, (const BYTE *)v, &invalid));
        q->weights++;
        assert(!rs8_skin_open(d, &ctx, &skin, q));
        q->weights = 0;
        q->extra_world = 0;
        assert(rs8_skin_open(d, &ctx, &skin, q) && rs8_camera(&ctx, t, q, NULL, NULL));
        assert(rs8_transform(&ctx, (const BYTE *)v, &invalid) && invalid.p.x == v[0]);
    }

    // A draw using only the implicit last weight translates a triangle.
    // The same input with blending disabled must stay in the left half.
    q->image.levels = 0;
    t->lighting = 0;
    q->fvf = 0x46;
    q->stride = 20;
    q->bytes = 60;
    q->extra_world = 0x4003;
    more[0][0] = more[0][12] = 1;
    memcpy(m->pages[0]+3,more[0],64);
    struct {float x,y,z,w; unsigned color;} v[] = {
        {-.875f,.875f,.5f,0,0xff00ff00},
        {-.125f,.875f,.5f,0,0xff00ff00},
        {-.875f,.125f,.5f,0,0xff00ff00}
    };
    memcpy(m->pages[0]+0x101, v, sizeof v);
    unsigned *plane = (unsigned *)d->gpu + ND2_GPU_WORDS;
    for (unsigned on = 0; on < 2; ++on) {
        q->weights = on;
        for (unsigned y = 0; y < 16; ++y) memset(plane + 1024*y, 0, 16*4);
        assert(object8(d, &model) == ND2_OK);
        assert((plane[2*1024+2+8*on] & 0xffffff) == 0xff00);
        assert(!plane[2*1024+10-8*on]);
    }
    q->extra_world = 0xfffffff0;
    assert(object8(d, &model) == ND2_INVALID);
    q->extra_world = 0x4003;
    q->fvf |= 0x1000; // one packed slot cannot also contain a weight
    assert(object8(d, &model) == ND2_INVALID);
    puts("RS-GPU: 3072 XYZB positions and inverse-transpose normals, palette snapshots and draw OK");
}

// Index 0 is in the model packet. Indices 1..255 cross five guest pages.
static void indexed_skin(ND2 *d)
{
    Machine *m = d->context;
    assert(!m->vertex_pages);
    BYTE pages[5*ND2_PAGE] = {0};
    m->vertex_pages = pages;
    BYTE *table = pages + ND2_PAGE - 5;
    RS8Model model = {
        .packet = {.version=RS8_VERSION_XRGB, .size=sizeof(RS8Packet), .cards=1,
                   .op=RS8_MODEL, .width=16, .height=16, .vertices=0x4101,
                   .count=1, .primitive=RS8_SINGLE, .style={.cull=1, .shade=2}},
        .tl = {.width=16, .height=16, .far_z=0x3f800000, .lighting=1}
    };
    RS8Packet *q = &model.packet;
    RS8Transform *t = &model.tl;
    const float identity[16] = {[0]=1,[5]=1,[10]=1,[15]=1};
    memcpy(t->world, identity, 64);
    memcpy(t->view, identity, 64);
    t->view[12] = 0x3e000000; // .125, absent from the world-space clip test
    memcpy(t->projection, identity, 64);
    RS8Planes9 planes = {.mask=1, .equation={{0x3f800000,0,0,0xbf000000}}};
    float world[255][16];
    for (unsigned i = 1; i <= 255; ++i) {
        memcpy(world[i-1], identity, 64);
        world[i-1][0] = 1u << (i & 3);
        world[i-1][12] = i / 512.f;
    }
    for (unsigned color = 0; color < 2; ++color) for (unsigned n = 0; n < 4; ++n) {
        q->fvf = (color ? 0x8000 : 0x1000) | (0x116 + n*2);
        q->stride = 36 + 4*n; // XYZ, weights, indices, normal and UV
        q->weights = RS8_INDEXED_WEIGHTS | n;
        q->extra_world = 0xaffb;
        q->image.levels = 1;
        memcpy(table, world, sizeof world);
        RS8Skin skin;
        RS8Context ctx = {.planes=&planes};
        assert(rs8_skin_open(d, &ctx, &skin, q));
        memset(table, 0xff, sizeof world);
        assert(rs8_camera(&ctx, t, q, NULL, NULL));
        assert(ctx.tex_offset[0] == 28 + 4*n);
        float vertex[12] = {.03125f,0,.5f};
        vertex[4+n] = 1; // normal
        for (unsigned i = 0; i < 256; ++i) {
            BYTE index[4] = {0};
            float x = 0, nx = 0, remaining = 1;
            for (unsigned j = 0; j <= n; ++j) {
                unsigned id = (i + 83*j) & 255;
                index[j] = id;
                float scale = 1u << (id & 3);
                float w = j == n ? remaining : (j+1) / 8.f;
                if (j < n) vertex[3+j] = w;
                remaining -= w;
                x += w * (scale*.03125f + id/512.f);
                nx += w / scale;
            }
            memcpy(vertex + 3+n, index, 4);
            RS8Clip out;
            const BYTE *v = (const BYTE *)vertex;
            assert(rs8_transform(&ctx, v, &out) && rs8_user_vertex(&ctx, v, &out, false));
            assert(out.p.x == x+.125f && out.p.z == .5f && out.p.w == 1);
            assert(out.against.x == x && !!(out.outside & RS8_USER_BITS) == (x < .5f));
            RS8Vec normal = rs8_weighted(&ctx, v, (RS8Vec){1,0,0,0}, true);
            assert(normal.x == nx && !normal.y && !normal.z && !normal.w);
        }
        free(skin.palette);
    }

    // A singular world matrix 0 must not reject vertices using 255.
    memset(t->world, 0, sizeof t->world);
    memcpy(table, world, sizeof world);
    RS8Context ctx = {0};
    RS8Skin skin;
    assert(rs8_skin_open(d, &ctx, &skin, q) && rs8_camera(&ctx, t, q, NULL, NULL));
    float test[12] = {0,0,.5f,.125f,.25f,.125f,0,1};
    memset(test+6,255,4);
    RS8Clip out;
    assert(rs8_transform(&ctx, (BYTE *)test, &out));
    ((BYTE *)(test+6))[1] = 0;
    assert(!rs8_transform(&ctx, (BYTE *)test, &out));
    free(skin.palette);

    // Test real geometry and pixel writes through the MMIO port.
    memcpy(t->world, identity, 64);
    memcpy(t->view, identity, 64);
    memcpy(world[254], identity, 64);
    world[254][12] = 1;
    memcpy(table, world, sizeof world);
    t->lighting = q->image.levels = 0;
    q->weights = RS8_INDEXED_WEIGHTS;
    q->fvf = 0x1046;
    q->stride = 20;
    q->bytes = 60;
    struct {float x,y,z; unsigned indices,color;} v[] = {
        {-.875f,.875f,.5f,255,0xff00ff00},
        {-.125f,.875f,.5f,255,0xff00ff00},
        {-.875f,.125f,.5f,255,0xff00ff00}
    };
    memcpy(m->pages[0]+0x101, v, sizeof v);
    unsigned *plane = (unsigned *)d->gpu + ND2_GPU_WORDS;
    for (unsigned mode = 0; mode < 3; ++mode) {
        q->weights = mode ? RS8_INDEXED_WEIGHTS : 0;
        q->fvf = mode == 2 ? 0x8046 : 0x1046;
        for (unsigned y = 0; y < 16; ++y) memset(plane + 1024*y, 0, 16*4);
        assert(object8(d, &model) == ND2_OK);
        unsigned x = mode ? 10 : 2;
        assert((plane[2*1024+x] & 0xffffff) == 0xff00 && !plane[2*1024+12-x]);
    }
    for (unsigned y = 0; y < 16; ++y) memset(plane + 1024*y, 0, 16*4);
    q->extra_world = 0xb041; // last byte on an unmapped page
    assert(object8(d, &model) == ND2_INVALID);
    q->extra_world = 0xffffc041; // address wraps by one
    assert(object8(d, &model) == ND2_INVALID);
    q->extra_world = 0xaffb;
    q->weights++;
    assert(object8(d, &model) == ND2_INVALID); // no room for an explicit weight
    q->weights--;
    q->fvf = 0x1048;
    assert(!rs8_skin_open(d, &ctx, &skin, q));
    assert(object8(d, &model) == ND2_INVALID); // extra beta before the indices
    q->fvf = 0x104e;
    q->weights = RS8_INDEXED_WEIGHTS | 4;
    assert(object8(d, &model) == ND2_INVALID); // XYZB5 cannot request four explicit weights
    q->weights = RS8_INDEXED_WEIGHTS;
    q->fvf = 0x46;
    assert(object8(d, &model) == ND2_INVALID);
    q->fvf = 0x9046;
    assert(object8(d, &model) == ND2_INVALID);
    for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 16; ++x)
        assert(!plane[1024*y+x]);
    m->vertex_pages = NULL;
    puts("RS-GPU: 2048 indexed positions, inverse-transpose normals, clipping, five-page palette and draw OK");
}
