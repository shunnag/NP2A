/* Exercise the guest-address packet path without an OS. Deliberately
 * use unaligned, discontiguous pages and verify both planes.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "model8.inc"

static unsigned issue8(ND2 *d, const RS8Packet *q, unsigned op)
{
    Machine *m = d->context;
    RS8Packet head = *q;
    head.op = op;
    memcpy(m->pages[0] + 1, &head, sizeof(head));
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4001);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

static void stream_test(V2Card *pair, unsigned cards)
{
    Machine m = {.cards = cards, .pair = pair};
    ND2 d;
    assert(nd2_create(&d, fetch_page, &m));
    d.state.active = 1;
    d.state.mode = 2;
    d.extension = dispatch;
    RS8Packet q = {
        .size = sizeof(q), .version = RS8_VERSION, .cards = cards,
        .width = 8, .height = 8, .clear = 3, .right = 8, .bottom = 8, .clear_z = 0x3f800000,
        .vertices = 0x4ff1, .bytes = 128, .stride = 32, .fvf = 0x1c4,
        .primitive = RS8_FAN, .count = 2,
        .style = {.cull = 3, .shade = 2, .z = 1, .compare_z = 2, .write_z = 1,
                  .stage = {.u = 1, .v = 3, .mag = 1, .min = 2, .mip = 2,
                            .color = 4, .color1 = 2, .alpha = 2, .alpha1 = 2}},
    };
    assert(issue8(&d, &q, RS8_PROBE) == ND2_OK);
    q.cards = 3 - cards;
    assert(issue8(&d, &q, RS8_PROBE) == ND2_INVALID);
    q.cards = cards;
    pair[cards - 1].pending = 1;
    assert(issue8(&d, &q, RS8_CLEAR) == ND2_INVALID);
    pair[cards - 1].pending = 0;
    if (cards == 2) {
        pair[1].front ^= 1;
        assert(issue8(&d, &q, RS8_CLEAR) == ND2_INVALID);
        pair[1].front ^= 1;
    }
    q.right++;
    assert(issue8(&d, &q, RS8_CLEAR) == ND2_INVALID);
    q.right--;
    assert(issue8(&d, &q, RS8_CLEAR) == ND2_OK);
    RS8Vertex v[4] = {
        {0, 0, .5f, 1, 0xffff00ff, 0, 0, 0}, {8, 0, .5f, 1, 0xffff00ff, 0, 1, 0},
        {8, 8, .5f, 1, 0xffff00ff, 0, 1, 1}, {0, 8, .5f, 1, 0xffff00ff, 0, 0, 1}
    };
    BYTE *data = (BYTE *)m.pages + q.vertices - 0x4000;
    memcpy(data, v, sizeof(v));
    m.deny = 1;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_INVALID);
    m.deny = 0;
    q.indices = 0x5101;
    q.index_stride = 2;
    uint16_t index[] = {0, 1, 2, 4};
    memcpy(m.pages[1] + 0x101, index, sizeof(index));
    assert(issue8(&d, &q, RS8_DRAW) == ND2_INVALID);
    index[3] = 3;
    memcpy(m.pages[1] + 0x101, index, sizeof(index));
    for (unsigned n = 0; n < cards; ++n) assert(!pair[n].triangles);
    assert(issue8(&d, &q, RS8_DRAW) == ND2_OK);
    for (unsigned n = 0; n < cards; ++n) {
        V2Card *c = pair + n;
        V2Surface s;
        assert(v2_surface(c, &s) && c->triangles == 2);
        for (unsigned y = n; y < 8; y += cards) for (unsigned x = 0; x < 8; ++x) {
            assert(c->frame[v2_index(&s, c->front ^ 1, x, y)] == 0xf81f);
            assert(c->frame[v2_index(&s, 2, x, y)] == 32768);
        }
    }
    q.image = (RS8Image){2, 2, RS8_8888, 2, {FB_SIZE, FB_SIZE + 16}, {8, 4}};
    uint32_t *tex = d.pixels + FB_SIZE / 4;
    for (unsigned i = 0; i < 4; ++i) tex[i] = 0xffff0000;
    tex[4] = 0x7f0000ff;
    assert(rs8_image_valid(&q.image, FB_SIZE, VRAM));
    assert(rs8_pack(rs8_filter((const uint8_t *)d.pixels, &q, (RS8UV){0, 0}, .8f)) == tex[4]);
    assert(rs8_pack(rs8_filter((const uint8_t *)d.pixels, &q, (RS8UV){1, -1}, .2f)) == tex[0]);
    q.image.offset[1] = XPDM_BYTES;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.image.offset[1] = FB_SIZE + 16;
    q.indices = q.index_stride = 0;
    q.primitive = RS8_STRIP;
    RS8Vertex tmp = v[2];
    v[2] = v[3];
    v[3] = tmp;
    for (unsigned i = 0; i < 4; ++i) {
        v[i].u *= 8;
        v[i].v *= 8;
        v[i].z = .25f;
    }
    memcpy(data, v, sizeof(v));
    q.style.test = 1;
    q.style.compare = 5;
    q.style.reference = 127;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_OK);
    V2Surface view;
    assert(v2_surface(pair, &view));
    unsigned at = v2_index(&view, pair->front ^ 1, 0, 0);
    assert(pair->frame[at] == 0xf81f);
    q.style.reference--;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_OK);
    assert(pair->frame[at] == 0x001f);
    q.style.fog = 1;
    q.style.fog_color = 0x0000ff00;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_OK);
    assert(pair->frame[at] == 0x001f); // Equal depth is rejected for LESS.
    q.style.compare_z = 4;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_OK);
    assert(pair->frame[at] == 0x07e0);
    q.style.fog = 0;
    q.style.blend = 1;
    q.style.source = 5;
    q.style.destination = 6;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_OK);
    assert(pair->frame[at] == v2_rgb(0x00807f));
    // Bad texture values on the last primitive must not partially draw.
    // Back-facing triangles, however, never sample their texture.
    v[3].u = NAN;
    for (unsigned i = 0; i < 4; ++i) v[i].z = .125f;
    memcpy(data, v, sizeof(v));
    assert(issue8(&d, &q, RS8_DRAW) == ND2_INVALID);
    assert(pair->frame[v2_index(&view, 2, 0, 0)] == 16384);
    q.style.cull = 2;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_OK);
    v[3].x = INFINITY;
    memcpy(data, v, sizeof(v));
    assert(issue8(&d, &q, RS8_DRAW) == ND2_INVALID);
    assert(issue8(&d, &q, RS8_END) == ND2_OK);
    assert(!d.written && !d.dirty);
    for (unsigned i = 0; i < 6; ++i) {
        static const uint32_t red[] = {0xf800, 0x7c00, 0xfc00, 0xff00, 0x00ff0000, 0xffff0000};
        assert(rs8_pack(rs8_texel((const uint8_t *)&red[i], i + 1)) == 0xffff0000);
    }
    model_test(&d, pair, cards);
    nd2_destroy(&d);
}
