// Non-indexed XYZB1..3 vertex blending on the integrated GPU.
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
    q->fvf |= 0x1000; // LASTBETA_UBYTE4 not supported
    assert(object8(d, &model) == ND2_INVALID);
    puts("RS-GPU: 3072 XYZB positions and inverse-transpose normals, palette snapshots and draw OK");
}
