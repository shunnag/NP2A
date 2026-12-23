// Check clipped, lit geometry through the same unaligned MMIO packet
// as the NT5 driver, with no Microsoft headers.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned object8(ND2 *d, RS8Model *model)
{
    Machine *m = d->context;
    memcpy((BYTE *)m->pages + ND2_PAGE - sizeof(RS8Packet) - 1, model, sizeof(*model));
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x5000 - sizeof(RS8Packet) - 1);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

static void model_test(ND2 *d, V2Card *pair, unsigned cards)
{
    const unsigned one = 0x3f800000;
    RS8Model model = {
        .packet = {
            .size = sizeof(RS8Packet), .version = RS8_VERSION, .cards = cards, .op = RS8_MODEL_PROBE,
            .width = 8, .height = 8, .vertices = 0x4001, .bytes = 96, .stride = 24, .fvf = 0x12,
            .primitive = RS8_STRIP, .count = 2,
            .style = {.cull = 3, .shade = 2, .z = 1, .write_z = 1, .compare_z = 8}
        },
        .tl = {.x = 1, .y = 1, .width = 6, .height = 6, .far_z = one, .lighting = 1,
               .count = 1, .normalize = 1}
    };
    Machine *m = d->context;
    RS8Transform *t = &model.tl;
    RS8Packet *q = &model.packet;
    for (unsigned i = 0; i < 16; i += 5)
        t->world[i] = t->view[i] = t->projection[i] = t->texture[i] = one;
    t->surface.diffuse[0] = t->surface.diffuse[3] = one;
    RS8Light *l = t->lights;
    l->kind = 3;
    l->direction[2] = one;
    l->diffuse[0] = one;
    float vertices[4][6] = {{-2,2,.5f,0,0,-2}, {2,2,.5f,0,0,-2},
                            {-2,-2,.5f,0,0,-2}, {2,-2,.5f,0,0,-2}};
    memcpy(m->pages[0] + 1, vertices, sizeof(vertices));
    assert(object8(d, &model) == ND2_OK);
    q->op = RS8_MODEL;
    m->deny = 1;
    assert(object8(d, &model) == ND2_INVALID);
    m->deny = 0;
    uint64_t written = pair[0].fragments + pair[cards - 1].fragments * (cards == 2);
    assert(object8(d, &model) == ND2_OK);
    assert(pair[0].fragments + pair[cards - 1].fragments * (cards == 2) - written == 36);
    for (unsigned i = 0; i < cards; ++i) {
        V2Surface s;
        assert(v2_surface(pair + i, &s));
        for (unsigned y = i; y < 8; y += cards) for (unsigned x = 1; x < 7; ++x) {
            if (!y || y == 7) continue;
            assert(pair[i].frame[v2_index(&s, pair[i].front ^ 1, x, y)] == 0xf800);
            assert(pair[i].frame[v2_index(&s, 2, x, y)] == 32768);
        }
    }
    uint64_t before = pair->fragments;
    t->count = RS8_LIGHTS + 1;
    assert(object8(d, &model) == ND2_INVALID);
    t->count = 1;
    t->view[0] = 0x7fc00000;
    assert(object8(d, &model) == ND2_INVALID);
    t->view[0] = one;
    t->projection[14] = 0xbf800000; // Entirely behind z = 0
    assert(object8(d, &model) == ND2_OK);
    assert(pair->fragments == before);
    t->projection[14] = 0;
    t->world[0] = 0x40000000;
    t->lighting = 1;
    RS8Context c = {0};
    RS8Clip o;
    assert(rs8_camera(&c, t, q, NULL));
    vertices[0][3] = 4;
    assert(rs8_transform(&c, (BYTE *)vertices, &o));
    assert(fabsf(o.diffuse.x - sqrtf(.5f)) < .00001f); // inverse transpose
    t->world[0] = one;
    t->fog_start = 0;
    t->fog_end = one;
    t->fog_mode = 3;
    q->style.fog = 1;
    q->image.levels = 1;
    q->style.stage.coord = 1 << 16;
    t->transform = 2;
    t->texture[12] = 0x3f000000;
    vertices[0][3] = 0;
    l->kind = 2; // Spotlight along +z, eye at origin
    l->range = one;
    l->attenuation[0] = one;
    l->attenuation[1] = 0x40000000;
    l->theta = 0x3f000000;
    l->phi = one;
    l->falloff = one;
    vertices[0][0] = vertices[0][1] = 0;
    assert(rs8_camera(&c, t, q, NULL) && rs8_transform(&c, (BYTE *)vertices, &o));
    assert(o.diffuse.x == .5f && o.uv.x == .5f && o.secondary.w == .5f);
    vertices[0][0] = 1;
    assert(rs8_transform(&c, (BYTE *)vertices, &o) && o.diffuse.x == 0);
    l->kind = 1;
    l->range = 0x40000000;
    assert(rs8_camera(&c, t, q, NULL) && rs8_transform(&c, (BYTE *)vertices, &o));
    assert(o.diffuse.x > .13f && o.diffuse.x < .15f);
}
