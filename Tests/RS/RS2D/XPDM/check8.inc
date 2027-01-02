/* Exercise the guest-address packet path without an OS. Deliberately
 * use unaligned, discontiguous pages and verify both planes.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "test-wrap8.inc"
#include "model8.inc"
#include "test-program8.inc"
#include "test-program20.inc"
#include "test-pixel8.inc"
#include "test-pixel20.inc"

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
#include "test-output8.inc"

// Keep the base message and both textures in range, then remove only
// the second state's page. A rejected draw must not touch either card.
static unsigned dual_command(ND2 *d, const RS8Dual *packet)
{
    Machine *m = d->context;
    unsigned offset = ND2_PAGE - sizeof(RS8Model) - 1;
    memcpy((BYTE *)m->pages + offset, packet, sizeof(*packet));
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4000 + offset);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

// Deliberately split the third stage across two guest pages. The older
// two-stage prefix must never execute on its own when the tail is absent.
static unsigned three_command(ND2 *d, const RS8Triple *p)
{
    Machine *m = d->context;
    unsigned offset = ND2_PAGE - sizeof(RS8Environment) - 1;
    memcpy((BYTE *)m->pages + offset, p, sizeof(*p));
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4000 + offset);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

// Colour-only stages on both sides of a texture. Only the middle
// stage may read UVs, and dimensionless images have no backing store.
static void color_test(ND2 *d, V2Card *pair, unsigned cards, const RS8Dual *initial)
{
    Machine *m = d->context;
    RS8Triple packet = {.env.dual = *initial};
    RS8Packet *q = &packet.env.dual.model.packet;
    RS8Layer *middle = &packet.env.dual.second.layer, *last = &packet.third.layer;
    assert(issue8(d, q, RS8_STREAM_PROBE) == ND2_OK);
    assert(issue8(d, q, RS8_COLOR_PROBE) == ND2_OK);
    q->op = RS8_TRIPLE;
    q->fvf = 0x104;
    q->stride = 24;
    q->bytes = 4 * q->stride;
    middle->image = q->image;
    middle->stage.coord = 0;
    q->image = (RS8Image){.format = RS8_COLOR_ONLY};
    q->style.stage.color1 = 3;
    q->style.stage.alpha1 = 1;
    q->style.stage.coord = 7; // ignored
    q->style.factor = 0xffff00ff;
    last->stage = q->style.stage;
    last->stage.color1 = 17;
    last->image = q->image;
    *(uint32_t *)((uint8_t *)d->pixels + XPDM_HEAP) = 0xffff0000;
    float v[4][6] = {{0,0,.5f,1,.25f,0}, {8,0,.5f,1,.25f,0},
                     {8,8,.5f,1,.25f,0}, {0,8,.5f,1,.25f,0}};
    memcpy(m->pages[0] + 1, v, sizeof v);
    uint64_t before = pair->triangles;
    last->image.levels = 1;
    assert(three_command(d, &packet) == ND2_UNSUPPORTED);
    last->image.levels = 0;
    last->stage.color1 = 2;
    assert(three_command(d, &packet) == ND2_UNSUPPORTED);
    last->stage.color1 = 17;
    last->stage.alpha1 = 2;
    assert(three_command(d, &packet) == ND2_UNSUPPORTED);
    last->stage.alpha1 = 1;
    q->image.format = 0;
    assert(three_command(d, &packet) == ND2_UNSUPPORTED && pair->triangles == before);
    q->image.format = RS8_COLOR_ONLY;
    for (unsigned pass = 0; pass < 2; ++pass) {
        if (pass) {
            // TFACTOR with no coordinates at all.
            float flat[4][4];
            for (unsigned i = 0; i < 4; ++i) memcpy(flat[i], v[i], sizeof flat[i]);
            memcpy(m->pages[0] + 1, flat, sizeof flat);
            q->op = RS8_DRAW;
            q->fvf = 4;
            q->stride = sizeof flat[0];
            q->bytes = sizeof flat;
        }
        assert(three_command(d, &packet) == ND2_OK);
        for (unsigned i = 0; i < cards; ++i) {
            V2Surface view;
            assert(v2_surface(pair + i, &view));
            for (unsigned y = i; y < 8; y += cards)
                for (unsigned x = 0; x < 8; ++x)
                    assert(pair[i].frame[v2_index(&view, pair[i].front ^ 1, x, y)] ==
                           (pass ? 0xf81f : 0x07ff));
        }
    }
}

static void three_test(ND2 *d, V2Card *pair, unsigned cards, const RS8Dual *initial)
{
    Machine *m = d->context;
    RS8Triple packet = {.env.dual = *initial};
    RS8Packet *q = &packet.env.dual.model.packet;
    RS8Layer *middle = &packet.env.dual.second.layer, *last = &packet.third.layer;
    assert(issue8(d, q, RS8_TRIPLE_PROBE) == ND2_OK);
    assert(issue8(d, q, RS8_WIDE_PROBE) == ND2_OK);
    q->op = RS8_TRIPLE;
    q->fvf = 0x3c4;
    q->stride = 48;
    q->bytes = 4 * q->stride;
    *last = *middle;
    last->image.offset[0] += 4;
    last->stage.coord = 2;
    last->stage.color = 7; // add the environment to CURRENT
    middle->stage.color = RS8_BUMP;
    middle->image.width = 1;
    middle->image.format = RS8_V8U8;
    packet.middle_bump[0] = 0x3f000000;
    uint32_t *pixels = (uint32_t *)((uint8_t *)d->pixels + XPDM_HEAP);
    pixels[0] = 0xff402010;
    pixels[1] = 0x007f;
    pixels[2] = 0x001ff800; // red and blue
    // Guest XYZRHW and three float2 sets, independent of the internal
    // rasterizer's separate fog attribute.
    struct { float x, y, z, rw; uint32_t diffuse, secondary; float u, v, u1, v1, u2, v2; } v[4] = {
        {.x = 0, .y = 0}, {.x = 8, .y = 0}, {.x = 8, .y = 8}, {.x = 0, .y = 8}
    };
    assert(sizeof v == q->bytes);
    for (unsigned i = 0; i < 4; ++i) {
        v[i].z = .5f;
        v[i].rw = 1;
        v[i].u = v[i].u1 = .75f;
        v[i].u2 = .25f;
    }
    memcpy(m->pages[0] + 1, v, sizeof v);
    uint64_t before = pair->triangles;
    m->deny = 1;
    assert(three_command(d, &packet) == ND2_INVALID);
    m->deny = 0;
    last->stage.coord = 8;
    assert(three_command(d, &packet) == ND2_INVALID);
    last->stage.coord = 2;
    last->stage.color = RS8_BUMP;
    assert(three_command(d, &packet) == ND2_UNSUPPORTED);
    last->stage.color = 7;
    packet.middle_bump[0] = 0x7fc00000;
    assert(three_command(d, &packet) == ND2_INVALID);
    packet.middle_bump[0] = 0x3f000000;
    v[3].u2 = NAN;
    memcpy(m->pages[0] + 1, v, sizeof v);
    assert(three_command(d, &packet) == ND2_INVALID && pair->triangles == before);
    v[3].u2 = .25f;
    memcpy(m->pages[0] + 1, v, sizeof v);
    static const uint16_t expected[] = {0x411f, 0xf902, 0x411f, 0x411f};
    for (unsigned pass = 0; pass < 4; ++pass) {
        if (pass == 1) packet.middle_bump[0] = 0;
        if (pass == 3) last->stage.coord = 3; // absent before the third matrix
        if (pass == 2) {
            q->op = RS8_TRIPLE_MODEL;
            q->fvf = 0x302;
            q->stride = 36;
            q->bytes = 4 * q->stride;
            RS8Transform *t = &packet.env.dual.model.tl;
            t->width = t->height = 8;
            t->far_z = 0x3f800000;
            for (unsigned j = 0; j < 16; j += 5)
                t->world[j] = t->view[j] = t->projection[j] = packet.third.texture[j] = 0x3f800000;
            packet.third.transform = 2;
            packet.third.texture[8] = 0x3f400000;
            float model[4][9] = {{-2,2,.5f}, {2,2,.5f}, {2,-2,.5f}, {-2,-2,.5f}};
            memcpy(m->pages[0] + 1, model, sizeof model);
        }
        assert(three_command(d, &packet) == ND2_OK);
        for (unsigned i = 0; i < cards; ++i) {
            V2Surface view;
            assert(v2_surface(pair + i, &view));
            for (unsigned y = i; y < 8; y += cards)
                for (unsigned x = 0; x < 8; ++x)
                    assert(pair[i].frame[v2_index(&view, pair[i].front ^ 1, x, y)] == expected[pass]);
        }
    }
}

static void dual_test(ND2 *d, V2Card *pair, unsigned cards)
{
    Machine *m = d->context;
    RS8Dual packet = {0};
    RS8Packet *q = &packet.model.packet;
    RS8Layer *s = &packet.second.layer;
    *q = (RS8Packet){
        .size = sizeof(*q), .version = RS8_VERSION, .cards = cards, .op = RS8_DUAL,
        .width = 8, .height = 8, .vertices = 0x4001, .bytes = 4 * 40, .stride = 40, .fvf = 0x2c4,
        .primitive = RS8_FAN, .count = 2,
        .image = {1,1, RS8_8888, 1, .offset = {XPDM_HEAP}, .pitch = {4}},
        .style = {.cull = 1, .shade = 2, .stage = {.u = 1, .v = 1, .mag = 1, .min = 1,
                  .color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2}},
    };
    s->image = (RS8Image){2,1, RS8_565, 1, .offset = {XPDM_HEAP + 4}, .pitch = {4}};
    s->stage = q->style.stage;
    s->stage.coord = 1;
    s->stage.color = 4;
    s->stage.color2 = 1;
    uint32_t *pixels = (uint32_t *)((uint8_t *)d->pixels + XPDM_HEAP);
    pixels[0] = 0xffffff00; // yellow
    pixels[1] = 0xf81f07e0; // green then magenta
    // This FVF has only two sets, irrespective of host vertex width.
    typedef struct {
        float x, y, z, rw;
        uint32_t diffuse, secondary;
        float u, v, u1, v1;
    } TwoUV;
    _Static_assert(sizeof(TwoUV) == 40, "XYZRHW / diffuse / specular / TEX2");
    TwoUV v[4] = {
        {0,0,.5f,1,0xff00ffff,0,0,0,.75f,0}, {8,0,.5f,1,0xff00ffff,0,0,0,.75f,0},
        {8,8,.5f,1,0xff00ffff,0,0,0,.75f,0}, {0,8,.5f,1,0xff00ffff,0,0,0,.75f,0}
    };
    assert(issue8(d, q, RS8_DUAL_PROBE) == ND2_OK);
    assert(issue8(d, q, RS8_EFFECTS_PROBE) == ND2_OK);
    assert(issue8(d, q, RS8_DXT_PROBE) == ND2_OK);
    memcpy(m->pages[0] + 1, v, sizeof v);
    uint64_t before[2] = {pair[0].triangles, pair[cards - 1].triangles};
    m->deny = 1;
    assert(dual_command(d, &packet) == ND2_INVALID);
    m->deny = 0;
    s->stage.coord = 8;
    assert(dual_command(d, &packet) == ND2_INVALID);
    s->stage.coord = 1;
    s->image.offset[0] = XPDM_BYTES - 2;
    assert(dual_command(d, &packet) == ND2_UNSUPPORTED);
    s->image.offset[0] = XPDM_HEAP + 4;
    v[3].v1 = NAN;
    memcpy(m->pages[0] + 1, v, sizeof v);
    assert(dual_command(d, &packet) == ND2_INVALID);
    v[3].v1 = 0x1p28f;
    memcpy(m->pages[0] + 1, v, sizeof v);
    assert(dual_command(d, &packet) == ND2_INVALID);
    v[3].v1 = 0;
    memcpy(m->pages[0] + 1, v, sizeof v);
    for (unsigned i = 0; i < cards; ++i) assert(pair[i].triangles == before[i]);
    // Distinguish CURRENT vs DIFFUSE, UV sets 0 vs 1, and apply a
    // per-stage matrix to just the second set of model-space vertices.
    RS8Dual original = packet;
    static const unsigned expected[] = {0xf800, 0x001f, 0x07e0, 0xf800, 0x001f, 0xf81f, 0x07e0};
    for (unsigned pass = 0; pass < sizeof expected / sizeof *expected; ++pass) {
        packet = original;
        s->stage.color2 = pass == 1 ? 0 : 1;
        s->stage.coord = pass == 2 ? 0 : 1;
        if (pass == 3) {
            q->op = RS8_DUAL_MODEL;
            // The missing secondary color cannot brighten this unlit model.
            q->style.specular = 1;
            q->fvf = 0x202;
            q->stride = 28;
            q->bytes = 112;
            RS8Transform *t = &packet.model.tl;
            t->width = t->height = 8;
            t->far_z = 0x3f800000;
            for (unsigned j = 0; j < 16; j += 5)
                t->world[j] = t->view[j] = t->projection[j] = packet.second.texture[j] = 0x3f800000;
            packet.second.transform = 2;
            // UV enters the fixed transform as (u,v,1,0). Translate with _31.
            packet.second.texture[8] = 0x3f400000;
            float model[4][7] = {{-2,2,.5f}, {2,2,.5f}, {2,-2,.5f}, {-2,-2,.5f}};
            memcpy(m->pages[0] + 1, model, sizeof model);
        } else if (pass == 4) {
            // Blue SPECULAR in stage 1, without additive highlights.
            s->stage.color2 = 4;
            TwoUV painted[4];
            memcpy(painted, v, sizeof painted);
            for (unsigned j = 0; j < 4; ++j) painted[j].secondary = 0xff0000ff;
            memcpy(m->pages[0] + 1, painted, sizeof painted);
        } else if (pass == 5) {
            // Absent XYZRHW secondary input multiplies by white, but
            // must not add white after combining the two textures.
            s->stage.color2 = 4;
            q->style.specular = 1;
            q->fvf = 0x244;
            q->stride = 36;
            q->bytes = 4 * q->stride;
            for (unsigned j = 0; j < 4; ++j) {
                BYTE *p = m->pages[0] + 1 + j * q->stride;
                memcpy(p, &v[j], 20);
                memcpy(p + 20, &v[j].u, 16);
            }
        } else if (pass == 6) {
            s->stage.coord = 2; // neither input set supplies the requested pair
            memcpy(m->pages[0] + 1, v, sizeof v);
        }
        for (unsigned i = 0; i < cards; ++i) {
            V2Surface view;
            assert(v2_surface(pair + i, &view));
            for (unsigned y = i; y < 8; y += cards)
                for (unsigned x = 0; x < 8; ++x)
                    pair[i].frame[v2_index(&view, pair[i].front ^ 1, x, y)] = 0;
        }
        assert(dual_command(d, &packet) == ND2_OK);
        for (unsigned i = 0; i < cards; ++i) {
            V2Surface view;
            assert(v2_surface(pair + i, &view));
            for (unsigned y = i; y < 8; y += cards)
                for (unsigned x = 0; x < 8; ++x)
                    if (pair[i].frame[v2_index(&view, pair[i].front ^ 1, x, y)] != expected[pass]) {
                        fprintf(stderr, "pass %u card %u pixel %u,%u: %04x expected %04x\n", pass,i,x,y,
                                pair[i].frame[v2_index(&view, pair[i].front ^ 1, x, y)], expected[pass]);
                        abort();
                    }
        }
    }
    // Repeating, clamping and bilinear filtering on the wrap seam.
    // Use values large enough to lose 0.5 texel at the old scale.
    static const float wide[] = {-300000.25f, -300000.25f, 300000.25f, -0x1p27f};
    static const unsigned sample[] = {0xf800, 0x07e0, 0xf800, 0x8400};
    for (unsigned k = 0; k < 4; ++k) {
        packet = original;
        s->stage.u = k == 1 || k == 2 ? 3 : 1;
        if (k == 3) s->stage.mag = s->stage.min = 2;
        TwoUV mapped[4];
        memcpy(mapped, v, sizeof mapped);
        for (unsigned i = 0; i < 4; ++i) {
            mapped[i].u1 = wide[k];
            mapped[i].v = 0x1p27f;
        }
        memcpy(m->pages[0] + 1, mapped, sizeof mapped);
        assert(dual_command(d, &packet) == ND2_OK);
        for (unsigned i = 0; i < cards; ++i) {
            V2Surface view;
            assert(v2_surface(pair + i, &view));
            for (unsigned y = i; y < 8; y += cards)
                for (unsigned x = 0; x < 8; ++x)
                    assert(pair[i].frame[v2_index(&view, pair[i].front ^ 1, x, y)] == sample[k]);
        }
    }
    // Turn (du=0,dv=-1) into -0.5 in U using M10. Transposing
    // the matrix would select magenta rather than green.
    RS8Environment env = {.dual = original, .bump = {0,0,0x3f000000,0,0x3f400000,0xbe800000}};
    q = &env.dual.model.packet;
    q->op = RS8_ENV;
    q->style.stage.color = RS8_BUMP;
    q->image.format = RS8_V8U8;
    env.dual.second.layer.stage.color = 2;
    memcpy(m->pages[0] + 1, v, sizeof v);
    uint32_t offset = ND2_PAGE - sizeof(RS8Dual);
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4000 + offset);
    for (unsigned pass = 0; pass < 6; ++pass) {
        pixels[0] = pass < 4 ? 0x8000 : pass == 4 ? 0xfe00 : 0x00ff8000;
        if (pass == 1) env.bump[0] = 0x7f800000;
        if (pass == 2) {
            env.bump[0] = 0;
            q->style.stage.color = RS8_BUMP_LUMINANCE;
        }
        if (pass == 3) q->style.stage.color = RS8_BUMP;
        if (pass >= 4) {
            q->style.stage.color = RS8_BUMP_LUMINANCE;
            q->image.format = pass == 4 ? RS8_L6V5U5 : RS8_X8L8V8U8;
        }
        memcpy((BYTE *)m->pages + offset, &env, sizeof env);
        m->deny = pass == 0;
        nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
        unsigned result = nd2_read(d, ND2_CONTROL + 0x3c, 4);
        m->deny = 0;
        if (pass < 3) {
            assert(result == (pass == 2 ? ND2_UNSUPPORTED : ND2_INVALID));
            continue;
        }
        assert(result == ND2_OK);
        for (unsigned i = 0; i < cards; ++i) {
            V2Surface view;
            assert(v2_surface(pair + i, &view));
            for (unsigned y = i; y < 8; y += cards)
                for (unsigned x = 0; x < 8; ++x)
                    assert(pair[i].frame[v2_index(&view, pair[i].front ^ 1, x, y)] ==
                           (pass == 3 ? 0x07e0 : 0x0400));
        }
    }
    color_test(d, pair, cards, &original);
    three_test(d, pair, cards, &original);
}

static void block_test(void)
{
    // Color selectors 0,1,2,3 in each row. DXT1 transparent blocks
    // and DXT2-5 use different palettes for the same RGB endpoints.
    const unsigned pairs = 0xe4e4e4e4, rb = 0x001ff800, br = 0xf800001f;
    assert(rs8_decode_block(1, 0, 0, rb, pairs, 0) == 0xffff0000);
    assert(rs8_decode_block(1, 0, 0, rb, pairs, 1) == 0xff0000ff);
    assert(rs8_decode_block(1, 0, 0, rb, pairs, 2) == 0xffaa0055);
    assert(rs8_decode_block(1, 0, 0, rb, pairs, 3) == 0xff5500aa);
    assert(rs8_decode_block(1, 0, 0, br, pairs, 2) == 0xff7f007f);
    assert(rs8_decode_block(1, 0, 0, br, pairs, 3) == 0);
    assert(rs8_decode_block(1, 0, 0, 0xffffffff, pairs, 15) == 0);
    for (unsigned i = 0; i < 16; ++i) {
        for (unsigned k = 2; k <= 3; ++k)
            assert(rs8_decode_block(k, 0x76543210, 0xfedcba98, br, ~0u, i) == (i * 17u << 24 | 0xaa0055u));
        for (unsigned k = 4; k <= 5; ++k) for (unsigned j = 0; j < 8; ++j) {
            // Exact alpha expectations include both possible endpoints
            // and all 3-bit indices, including one split across words.
            static const BYTE down[] = {255, 0, 219, 182, 146, 109, 73, 36};
            static const BYTE up[] = {13, 233, 57, 101, 145, 189, 0, 255};
            uint64_t indices = (uint64_t)j << (16 + 3 * i);
            unsigned lo = (unsigned)indices, hi = (unsigned)(indices >> 32);
            assert(rs8_decode_block(k, lo | 255u, hi, rb, ~0u, i) >> 24 == down[j]);
            assert(rs8_decode_block(k, lo | 0xe90du, hi, rb, ~0u, i) >> 24 == up[j]);
        }
    }
    for (unsigned format = RS8_DXT1; format <= RS8_DXT5; ++format) {
        unsigned step = format == RS8_DXT1 ? 8 : 16;
        RS8Image im = {.width = 8, .height = 4, .format = format, .levels = 4};
        for (unsigned i = 0; i < 4; ++i) {
            im.offset[i] = i ? (1 + i) * step : 0;
            im.pitch[i] = i ? step : 2 * step;
        }
        assert(rs8_image_valid(&im, 0, 5 * step));
        assert(!rs8_image_valid(&im, 0, 5 * step - 1));
        assert(!rs8_matches_image(RS8_BUMP, format));
        im.pitch[0] = step;
        assert(!rs8_image_valid(&im, 0, 5 * step));
        im.pitch[0] = 2 * step;
        im.offset[0] = 2;
        assert(!rs8_image_valid(&im, 0, 5 * step));
    }
    // A single DXT1 block must never need a second 8-byte read.
    const unsigned tail[2] = {rb, pairs};
    RS8Stage stage = {.u = 1, .v = 3, .mag = 1, .min = 1};
    RS8Image im = {1, 1, RS8_DXT1, 1, .offset = {0}, .pitch = {8}};
    assert(rs8_pack(rs8_sample((const BYTE *)tail, &im, &stage, (RS8UV){1,-1}, 0, true)) == 0xffff0000);
}

static inline RS8Color rs8_combine(const RS8Stage *t, RS8Color factor, RS8Color diffuse,
                                   RS8Color current, RS8Color texel, RS8Color second)
{
    RS8Color temp = 0.f;
    return rs8_cascade(*t, factor, diffuse, current, texel, second, &temp, 0);
}

// Integer oracle for a texture stage. Inputs and weights are normalized
// bytes, so the denominator is odd and has no half-integer ambiguity.
static unsigned texture_blend_byte(unsigned op, unsigned a, unsigned b, unsigned w, unsigned alpha)
{
    unsigned n;
    switch (op) {
    case 15: n = 255*a + (255-w)*b; break;
    case 18: n = 255*a + alpha*b; break;
    case 19: n = a*b + alpha*255; break;
    case 20: n = 255*a + (255-alpha)*b; break;
    case 21: n = (255-a)*b + alpha*255; break;
    default: n = a*w + (255-w)*b; break;
    }
    return n >= 255*255 ? 255 : (n+127)/255;
}

static void texture_blend_test(void)
{
    RS8Stage stage = {.color1 = 0x14, .color2 = 0x23, .alpha1 = 0x10, .alpha2 = 4,
                      .u = 1, .v = 1, .mag = 1, .min = 1};
    for (unsigned op = 12; op <= 21; ++op) {
        stage.color = op;
        stage.alpha = 2;
        assert(rs8_layer_state(&stage));
        assert(rs8_untextured(&stage) == (op != 13 && op != 15));
        stage.color = 2;
        stage.alpha = op;
        assert(rs8_layer_state(&stage) == (op <= 17));
        assert(rs8_untextured(&stage) == (op <= 17 && op != 13 && op != 15));
        if (op == 17) continue;
        stage.color = op;
        for (unsigned i = 0; i < 256; ++i) {
            unsigned t = i ^ 0x55, f = i ^ 0xaa, c = 255-i;
            unsigned weights[] = {i,t,f,t,c};
            for (unsigned j = 0; j < 256; ++j) {
                unsigned ao = (j+i)%5;
                stage.alpha = 12+ao;
                unsigned k = j ^ i;
                RS8Color out = rs8_combine(&stage, rs8_rgba(f<<24), rs8_rgba(i<<24),
                                           rs8_rgba(c<<24), rs8_rgba(t<<24),
                                           rs8_rgba((k<<24) | (j<<16) | ((j^255)<<8) | i));
                unsigned w = op < 17 ? weights[op-12] : 0;
                unsigned r = texture_blend_byte(op, 255-j, f, w, 255-k);
                unsigned g = texture_blend_byte(op, j, f, w, 255-k);
                unsigned b = texture_blend_byte(op, 255-i, f, w, 255-k);
                unsigned a = texture_blend_byte(stage.alpha, 255-i, k, weights[ao], 0);
                assert(rs8_pack(out) == ((a<<24) | (r<<16) | (g<<8) | b));
            }
        }
    }
    puts("RS-GPU: 589824 texture alpha blends and modulate/add cases match integer RGBA");
}

static unsigned ternary_byte(unsigned op, unsigned w, unsigned a, unsigned b)
{
    unsigned n = op == 25 ? 255*w + a*b : w*a + (255-w)*b;
    return n >= 255*255 ? 255 : (n+127)/255;
}

static void texture_inputs_test(void)
{
    RS8Stage save = {.color=2, .color1=0, .alpha=2, .alpha1=16};
    rs8_set_operands(&save, 1, 1, 5, 0);
    RS8Stage t = {.color1=1, .color2=6, .alpha1=6, .alpha2=3,
                  .u=1, .v=1, .mag=1, .min=1};
    RS8Stage read = {.color=2,.color1=5,.alpha=2,.alpha1=5};
    RS8Color factor = rs8_rgba(0x754412db), current = rs8_rgba(0x3979d241);
    assert(rs8_operands_valid(&save) && rs8_untextured(&save));
    for (unsigned op = 25; op <= 26; ++op) {
        t.color = op;
        t.alpha = 51-op;
        for (unsigned i = 0; i < 256; ++i) for (unsigned j = 0; j < 256; ++j) {
            unsigned k = j ^ i;
            unsigned rgb = (i<<16) | (j<<8) | (255-i);
            RS8Color diffuse = rs8_rgba((k<<24) | rgb);
            RS8Color temp = 0.f;
            assert(!rs8_pack(rs8_cascade(read, factor, diffuse, current, 0, 0, &temp, 0)));
            RS8Color out = rs8_cascade(save, factor, diffuse, current, 0, 0, &temp, 0);
            assert(rs8_pack(out) == 0x3979d241 && rs8_pack(temp) == (((255-k)<<24) | rgb));
            rs8_set_operands(&t, 5, 0x15, 1, (j<<24) | (j<<16) | ((255-i)<<8) | k);
            assert(rs8_layer_state(&t) && rs8_untextured(&t));
            out = rs8_cascade(t, factor, diffuse, out, 0, 0, &temp, 0);
            unsigned a = ternary_byte(t.alpha, k, j, 0x75);
            unsigned r = ternary_byte(op, i, 0x79, j);
            unsigned g = ternary_byte(op, j, 0xd2, 255-i);
            unsigned b = ternary_byte(op, 255-i, 0x41, k);
            assert(rs8_pack(out) == ((a<<24) | (r<<16) | (g<<8) | b));
            out = rs8_cascade(read, factor, diffuse, out, 0, 0, &temp, 0);
            assert(rs8_pack(out) == (((255-k)<<24) | rgb));
        }
    }
    t.color1 |= 0x8000;
    assert(!rs8_layer_state(&t));
    t.color1 = 7 << 8;
    assert(!rs8_layer_state(&t));
    t.color1 = 1;
    t.alpha1 |= 0x4000;
    assert(!rs8_layer_state(&t));
    t.alpha1 = 1;
    t.alpha2 = 3;
    t.color2 = 0x10001;
    assert(!rs8_layer_state(&t));
    t.color2 = 1;
    assert(rs8_layer_state(&t));
    t.color2 |= 0x100;
    assert(!rs8_layer_state(&t));
    puts("RS-GPU: 131072 MULTIPLYADD and LERP cases with TEMP and stage constants match integer RGBA");
}

static void premodulate_test(void)
{
    RS8Stage next = {.color=3, .color1=3, .color2=1, .alpha=2, .alpha1=17};
    RS8Color temp = 0;
    for (unsigned mask = 1; mask < 4; ++mask) {
        RS8Stage t = {.color=(mask & 1) ? 17 : 2, .color1=0, .color2=2,
                      .alpha=(mask & 2) ? 17 : 2, .alpha1=0, .alpha2=2};
        assert(rs8_untextured(&t) && rs8_premod(t) == mask);
        for (unsigned i = 0; i < 256; ++i) for (unsigned j = 0; j < 256; ++j) {
            unsigned p = (i*j + 127) / 255;
            unsigned a = (mask & 2) ? p : i, rgb = (mask & 1) ? p : i;
            RS8Color src = rs8_rgba(0x01010101u*i), tex = rs8_rgba(0x01010101u*j);
            RS8Color current = rs8_cascade(t, 0, src, 0, 0, 0, &temp, 0);
            assert(rs8_pack(current) == 0x01010101u*i);
            RS8Color out = rs8_cascade(next, 0, src, current, tex, 0, &temp, mask);
            assert(rs8_pack(out) == (((255-a)<<24) | 0x010101u*rgb));
        }
    }
    // The implicit BLENDCURRENTALPHA weight and the CURRENT register
    // itself survive a masked CURRENT read into TEMP. ARG0 sees it too.
    RS8Color in = rs8_rgba(0x8367b85a), zero = 0, white = zero + 1.f;
    RS8Stage s = {.color=16, .color1=3, .color2=0, .alpha=26, .alpha1=3, .alpha2=0};
    rs8_set_operands(&s, 0, 1, 5, 0);
    RS8Color out = rs8_cascade(s, white, zero, in, zero, zero, &temp, 3);
    assert(rs8_pack(temp) == 0x00838383 && rs8_pack(out) == 0x8367b85a);
    assert(!rs8_premod(s));
    puts("RS-GPU: 196608 PREMODULATE RGB, alpha and RGBA cases match integer products");
}

static void combiner_test(void)
{
    // Unit vectors, negative products and an unsaturated positive
    // product. Check alpha separately from the three signed channels.
    RS8Stage t = {.color = RS8_DOT3, .color1 = 2, .color2 = 1,
                  .alpha = 2, .alpha1 = 2};
    RS8Color a = {1, .5f, .5f, 1}, b = {.625f, 0, 0, .75f};
    assert(rs8_pack(rs8_combine(&t, a, a, a, b, a)) == 0xbf404040);
    b.x = .25f;
    assert(rs8_pack(rs8_combine(&t, a, a, a, b, a)) == 0xbf000000);
    t.alpha = RS8_DOT3;
    t.alpha2 = 0;
    t.alpha1 = 2;
    b = (RS8Color){1, .5f, .5f, 0};
    assert(rs8_pack(rs8_combine(&t, a, a, a, b, a)) == 0xffffffff);
    t.color1 |= 16;
    assert(rs8_pack(rs8_combine(&t, a, a, a, b, a)) == 0xff000000);
    // Specular is a separate input for both paths, also when the
    // additive specular render state is disabled.
    t.color1 = 2;
    t.color2 = 4;
    t.alpha = 2;
    t.alpha1 = 4;
    RS8Color second = {.625f, 0, 0, .25f};
    assert(rs8_pack(rs8_combine(&t, a, a, a, b, second)) == 0x40404040);
    t.color = 2;
    t.color1 = 0x34;
    assert(rs8_pack(rs8_combine(&t, a, a, a, b, second)) == 0x40bfbfbf);
    for (unsigned i = 0; i < 256; ++i)
        assert(rs8_argument(i) == (i < 64 && i % 16 <= 6));
    assert(!rs8_argument(0x80000004));
    a = (RS8Color).625f;
    b = (RS8Color).25f;
    assert(rs8_pack(rs8_texop(9, 0, 2, a, a, b, a, a, a, a, a.w)) == 0xbfbfbfbf);
    assert(rs8_pack(rs8_texop(10, 0, 2, a, a, b, a, a, a, a, a.w)) == 0x60606060);
    assert(rs8_pack(rs8_texop(11, 0, 2, a, a, b, a, a, a, a, a.w)) == 0xb7b7b7b7);
}

typedef struct {
    BYTE vertices[ND2_PAGE], index[RS8_MAX_INDICES + ND2_PAGE];
    uint32_t last;
} LongStream;

static BYTE *long_page(void *data, uint32_t addr, bool write)
{
    LongStream *m = data;
    assert(!write && !(addr & (ND2_PAGE - 1)));
    if (addr == 0x4000) return m->vertices;
    if (addr < 0x10000 || addr > m->last) return NULL;
    return m->index + (addr - 0x10000);
}

// Every FVF width sequence, including all eight sets and an unaligned
// vertex split between pages. The stages use non-consecutive UV sets.
static void screen_sets8(void)
{
    LongStream *m = calloc(1, sizeof *m);
    assert(m);
    m->last = 0x11000;
    ND2 d = {.context = m, .page = long_page};
    RS8Reader r = {.d = &d};
    unsigned offset[9], expected[9];
    RS8Packet q = {.vertices=0x10fed, .image.levels=1, .style.fog=RS8_FOG_FACTOR};
    RS8Layer next = {.image.levels=1}, third = {.image.levels=1};
    q.style.stage.coord = 7;
    next.stage.coord = 3;
    third.stage.coord = 0;
    RS8Vertex v = {0};
    for (unsigned code = 0; code < 65536; ++code) {
        static const unsigned size[] = {2,3,4,1};
        float raw[41] = {1,2,.75f,1, 32,0,0,.375f};
        uint32_t colors[] = {0xff103050,0x80402010};
        memcpy(raw + 5, colors, sizeof colors);
        unsigned words = 8;
        for (unsigned j = 0; j < 8; ++j) {
            expected[j] = words*4;
            for (unsigned k = 0; k < size[(code >> (2*j)) & 3]; ++k)
                raw[words++] = (float)(10*j + k + 1);
        }
        expected[8] = words*4;
        q.bytes = q.stride = words*4;
        q.fvf = (code << 16) | RS8_FVF_FOG | 0x8e4;
        memcpy(m->index + 0xfed, raw, q.stride);
        assert(rs8_screen_offsets(&q, offset) && !memcmp(offset, expected, sizeof offset));
        bool discard = false;
        assert(rs8_decode_vertex(&v, &q, &next, &third, &r, 0, offset, &discard) && !discard);
        assert(v.diffuse == colors[0] && v.secondary == colors[1] && v.fog == .375f);
        assert(v.u == 71 && v.v == ((code >> 14) == 3 ? 0 : 72));
        assert(v.u1 == 31 && v.v1 == ((code & 192) == 192 ? 0 : 32));
        assert(v.u2 == 1 && v.v2 == ((code & 3) == 3 ? 0 : 2));
        q.stride -= 4;
        assert(!rs8_screen_offsets(&q, offset));
    }
    // Independently select a declared or missing set for each layer.
    q.fvf = 0x104;
    q.style.fog = 0;
    q.stride = q.bytes = 24;
    float single[6] = {1,2,.75f,1,.25f,.625f};
    memcpy(m->index + 0xfed, single, sizeof single);
    assert(rs8_screen_offsets(&q, offset));
    for (unsigned i = 0; i < 512; ++i) {
        unsigned set[RS8_PS20_COORDS] = {i & 7, (i >> 3) & 7, (i >> 6) & 7};
        q.style.stage.coord = set[0];
        next.stage.coord = set[1];
        third.stage.coord = set[2];
        rs8_set_wrap(&next.stage, 3);
        bool discard = false;
        assert(rs8_screen_layers(&q, &next, &third));
        assert(rs8_decode_vertex(&v, &q, &next, &third, &r, 0, offset, &discard) && !discard);
        assert(v.u == (set[0] ? 0 : .25f) && v.v == (set[0] ? 0 : .625f));
        assert(v.u1 == (set[1] ? 0 : .25f) && v.v1 == (set[1] ? 0 : .625f));
        assert(v.u2 == (set[2] ? 0 : .25f) && v.v2 == (set[2] ? 0 : .625f));
        RS8Context c = {0};
        assert(rs8_screen_layout(&c, &q, 7, set, false) == !i);
        assert(rs8_screen_layout(&c, &q, 7, set, true));
        for (unsigned j = 0; j < 3; ++j) assert(c.tex_size[j] == (set[j] ? 0 : 8));
        next.stage.coord = 8;
        assert(!rs8_screen_layers(&q, &next, &third));
    }
    q.fvf = 0x40104; // coordinate width set beyond the final set
    q.stride = 24;
    assert(!rs8_screen_offsets(&q, offset));
    q.fvf = 0x904;
    assert(!rs8_screen_offsets(&q, offset));
    free(m);
}

// NT5 RGB rasterizes the whole XYZRHW triangle even if one texture
// component is NaN. Do not let it bleed into another stage or a second
// triangle sharing the same indices. Keep the original guest bytes.
static void screen_nan8(void)
{
    LongStream *m = calloc(1, sizeof *m);
    assert(m);
    uint16_t plane = 0;
    ND2 d = {.context = m, .page = long_page, .gpu = &plane};
    const uint16_t ix[] = {0,1,2, 0,2,3};
    m->last = 0x10000;
    memcpy(m->index + 1, ix, sizeof ix);
    float raw[4][10] = {{0,0,0,1}, {8,0,0,1}, {8,8,0,1}, {0,8,0,1}};
    RS8Layer next = {.image.levels=1, .stage.coord=1}, third = {.image.levels=1, .stage.coord=2};
    RS8Packet q = {.width=8, .height=8, .fvf=0x304, .stride=sizeof raw[0],
                   .vertices=0x4003, .bytes=sizeof raw, .count=2,
                   .indices=0x10001, .index_stride=6, .primitive=RS8_SINGLE,
                   .image.levels=1, .style={.cull=1, .shade=2}};
    for (unsigned i = 0; i < 4; ++i)
        for (unsigned j = 0; j < 6; ++j) raw[i][4+j] = (1 + i*6 + j) / 32.f;
    for (unsigned mask = 1; mask < 64; ++mask) {
        for (unsigned j = 0; j < 6; ++j)
            raw[1][4+j] = mask & (1u << j) ? NAN : (7+j) / 32.f;
        memcpy(m->vertices + 3, raw, sizeof raw);
        RS8Packet copy = q;
        RS8Vertex *out = rs8_vertices(&d, &copy, &next, &third, NULL);
        assert(out && copy.count == 2);
        for (unsigned i = 0; i < 6; ++i) {
            const float uv[] = {out[i].u, out[i].v, out[i].u1, out[i].v1, out[i].u2, out[i].v2};
            for (unsigned j = 0; j < 6; ++j)
                assert(uv[j] == (i < 3 && (mask & (1u << j)) ? 0.f : raw[ix[i]][4+j]));
        }
        free(out);
        assert(!memcmp(m->vertices + 3, raw, sizeof raw));
    }
    // A NaN may not hide a bad finite coordinate, infinity, invalid
    // reciprocal W, invalid index or an unreadable subsequent page.
    for (unsigned axis = 3; axis < 10; ++axis) {
        const float bad[] = {INFINITY, -INFINITY, axis == 3 ? 0 : 0x1p28f};
        float saved = raw[2][axis];
        for (unsigned i = 0; i < 3; ++i) {
            raw[2][axis] = bad[i];
            memcpy(m->vertices + 3, raw, sizeof raw);
            assert(!rs8_vertices(&d, &q, &next, &third, NULL));
        }
        raw[2][axis] = saved;
    }
    memcpy(m->vertices + 3, raw, sizeof raw);
    m->index[1 + sizeof ix - 2] = 4;
    assert(!rs8_vertices(&d, &q, &next, &third, NULL));
    q.bytes += q.stride;
    q.vertices = 0x5000 - sizeof raw;
    memcpy(m->vertices + ND2_PAGE - sizeof raw, raw, sizeof raw);
    assert(!rs8_vertices(&d, &q, &next, &third, NULL));
    free(m);
    puts("RS-GPU: 63 screen UV masks, adjacent triangles and strict ranges OK");
}

// Two XYZ coordinate sets, a shared edge, and a NaN on the unshared
// corner only. Exercise actual FVF input, winding and face snapshots.
static void screen_ps_axes(void)
{
    LongStream *m = calloc(1, sizeof *m);
    assert(m);
    uint16_t plane = 0;
    ND2 d = {.context=m, .page=long_page, .gpu=&plane};
    const uint16_t ix[] = {0,1,2, 0,2,3};
    m->last = 0x10000;
    memcpy(m->index + 1, ix, sizeof ix);
    float raw[4][10] = {{0,0,0,1}, {8,0,0,.5f}, {8,8,0,.25f}, {0,8,0,1}};
    RS8PSDraw call = {0};
    RS8Packet q = {.width=8, .height=8, .op=RS8_PS_CASCADE, .fvf=0x50204, .stride=sizeof raw[0],
                   .vertices=0x4003, .bytes=sizeof raw, .count=2,
                   .indices=0x10001, .index_stride=6, .primitive=RS8_SINGLE,
                   .style={.cull=1, .shade=2}};
    RS8PSState ps = {.program={.addressing=2, .samples=3, .coords=3}, .cubes=3};
    ps.map[1].stage.coord = 1;
    for (unsigned i = 0; i < 4; ++i)
        for (unsigned j = 0; j < 6; ++j) raw[i][4+j] = (1 + i*6 + j) / 32.f;
    for (unsigned mask = 0; mask < 64; ++mask) {
        for (unsigned j = 0; j < 6; ++j)
            raw[1][4+j] = mask & (1u << j) ? NAN : (7+j) / 32.f;
        memcpy(m->vertices + 3, raw, sizeof raw);
        RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
        bool ok = rs8_ps_geometry(&d, &q, &call, &ps, &batch, NULL);
        if (!ok) fprintf(stderr, "screen PS axes rejected mask=%u\n", mask);
        assert(ok && batch.visible == 2);
        for (unsigned i = 0; i < 6; ++i) {
            const RS8PSUV *attr = &batch.face[i/3].v[i%3];
            for (unsigned j = 0; j < 6; ++j)
                assert(attr->t[j/3][j%3] == (i < 3 && (mask & (1u << j)) ? 0.f : raw[ix[i]][4+j]));
            assert(attr->t[0].w == 1.f && attr->t[1].w == 1.f);
        }
        free(batch.face);
        free(batch.position);
        assert(!memcmp(m->vertices + 3, raw, sizeof raw));
    }
    // A bad value on a shared corner cannot hide behind a NaN.
    for (unsigned axis = 3; axis < 10; ++axis) {
        const float bad[] = {INFINITY, -INFINITY, axis == 3 ? 0 : 0x1p28f};
        float saved = raw[2][axis];
        for (unsigned i = 0; i < 3; ++i) {
            raw[2][axis] = bad[i];
            memcpy(m->vertices + 3, raw, sizeof raw);
            RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
            assert(!rs8_ps_geometry(&d, &q, &call, &ps, &batch, NULL));
            free(batch.face);
            free(batch.position);
        }
        raw[2][axis] = saved;
    }
    // The ordinary UV path stays strict for projection, packed SM3
    // inputs, unrelated hardware and a non-finite fourth component.
    memcpy(m->vertices + 3, raw, sizeof raw);
    for (unsigned test = 0; test < 3; ++test) {
        d.gpu = test ? &plane : NULL;
        ps.projection = test == 1 ? 3 : 0;
        ps.program.count = test == 2;
        q.op = test == 2 ? RS8_PS_DRAW : RS8_PS_CASCADE;
        RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
        assert(!rs8_ps_geometry(&d, &q, &call, &ps, &batch, NULL));
        free(batch.face);
        free(batch.position);
    }
    ps.program.count = 0;
    RS8Vertex tri[3] = {{.rw=1}, {.x=1, .rw=1}, {.y=1, .rw=1}};
    RS8PSFace f = {0};
    f.v[1].t[0].x = NAN;
    assert(!rs8_ps_coords(&ps, tri, &f));
    ps.model20 = 2;
    assert(!rs8_screen_ps_axes(&ps, &f) && isnan(f.v[1].t[0].x));
    ps.model20 = 0;
    f.v[1].t[0].w = NAN;
    assert(rs8_screen_ps_axes(&ps, &f));
    assert(!rs8_ps_coords(&ps, tri, &f) && isnan(f.v[1].t[0].w));
    free(m);
    puts("RS-GPU: 64 fixed screen XYZ masks, shared edges and strict ranges OK");
}

// Read the largest legal draw across page boundaries. The raw DWORDs
// start unaligned and extend beyond the largest old WORD list.
static void dword_indices(void)
{
    LongStream *m = calloc(1, sizeof *m);
    assert(m);
    uint16_t plane = 0;
    ND2 d = {.context = m, .page = long_page, .gpu = &plane};
    const float v[3][4] = {{0,0,0,1}, {8,0,0,1}, {8,8,0,1}};
    memcpy(m->vertices, v, sizeof v);
    RS8Layer next = {0};
    unsigned size;
    RS8Packet q = {.width = 8, .height = 8, .fvf = 4, .stride = 16,
                   .vertices = 0x4000, .bytes = sizeof v, .count = RS8_MAX_PRIMITIVES,
                   .indices = 0x10003, .index_stride = 12, .primitive = RS8_SINGLE,
                   .style = {.cull = 1, .shade = 2}};
    assert(rs8_input(&d, &q, 16, &size) && size == 12*65535);
    m->last = (q.indices + size - 1) & ~(ND2_PAGE - 1u);
    BYTE *end = m->index + 3 + size - 12;
    uint32_t last[] = {0,1,2};
    memcpy(end, last, sizeof last);
    RS8Packet copy = q;
    RS8Vertex *out = rs8_vertices(&d, &copy, &next, NULL, NULL);
    assert(out && copy.count == 1 && out[1].x == 8 && out[2].y == 8);
    free(out);
    m->last -= ND2_PAGE;
    assert(!rs8_vertices(&d, &q, &next, NULL, NULL));
    m->last += ND2_PAGE;
    last[2] = 65538;
    memcpy(end, last, sizeof last);
    assert(!rs8_vertices(&d, &q, &next, NULL, NULL));

    // The unsigned subtraction is valid only for the declared minimum.
    unsigned lo = RS8_INDEX32_VERTICES - 3;
    uint32_t ib[] = {lo,lo+1,lo+2,lo};
    q.count = 1;
    q.start = 0u - lo;
    memcpy(m->index + 3, ib, sizeof ib);
    out = rs8_vertices(&d, &q, &next, NULL, NULL);
    assert(out && q.count == 1 && out[1].x == 8 && out[2].y == 8);
    free(out);
    q.bytes += 16;
    assert(!rs8_input(&d, &q, 16, &size));
    q.bytes -= 16;
    q.start = 1;
    assert(!rs8_input(&d, &q, 16, &size));
    q.start = 0u - lo;
    ib[2] = lo - 1;
    memcpy(m->index + 3, ib, sizeof ib);
    assert(!rs8_vertices(&d, &q, &next, NULL, NULL));
    ib[2] = UINT32_MAX;
    memcpy(m->index + 3, ib, sizeof ib);
    assert(!rs8_vertices(&d, &q, &next, NULL, NULL));
    q.count = 2;
    q.index_stride = 4;
    ib[2] = lo + 2;
    const BYTE *raw = m->index + 3;
    memcpy(m->index + 3, ib, sizeof ib);
    for (unsigned flat = 0; flat < 2; ++flat) {
        q.style.shade = flat ? 1 : 2;
        q.primitive = RS8_STRIP;
        assert(rs8_input(&d, &q, 16, &size) && size == 16);
        assert(rs8_vertex_index(&q, raw, 1, 0) == (flat ? 1u : 2u));
        q.primitive = RS8_FAN;
        assert(rs8_input(&d, &q, 16, &size) && size == 16);
        assert(rs8_vertex_index(&q, raw, 1, 0) == (flat ? 2u : 0u));
    }
    q.primitive = RS8_LINE_STRIP;
    assert(rs8_line_range(&q));
    q.primitive = RS8_LINES_LAST;
    assert(!rs8_line_range(&q));
    q.index_stride = 8;
    assert(rs8_line_range(&q));
    q.start = 1;
    assert(!rs8_line_range(&q));
    free(m);
}

static void long_indices(void)
{
    // All but the last triangle are degenerate. Check that the entire
    // unaligned index list was read and a late failure rejects the draw.
    LongStream *m = calloc(1, sizeof *m);
    assert(m);
    ND2 d = {.context = m, .page = long_page};
    const float v[3][4] = {{0,0,0,1}, {8,0,0,1}, {8,8,0,1}};
    memcpy(m->vertices, v, sizeof v);
    RS8Layer next = {0};
    for (unsigned step = 6; step <= 8; step += 2) {
        const unsigned n = step == 6 ? 17308 : RS8_MAX_PRIMITIVES;
        RS8Packet q = {.width = 8, .height = 8, .fvf = 4, .stride = 16,
                       .vertices = 0x4000, .bytes = sizeof v, .count = n,
                       .indices = 0x10003, .index_stride = step, .primitive = RS8_SINGLE,
                       .style = {.cull = 1, .shade = 2}};
        unsigned length;
        memset(m->index, 0, sizeof m->index);
        BYTE *p = m->index + 3 + (n - 1) * step;
        p[2] = 1;
        p[4] = 2;
        m->last = (q.indices + n * step - 1) & ~(ND2_PAGE - 1u);
        assert(rs8_input(&d, &q, 16, &length) && length == n * step);
        RS8Packet copy = q;
        RS8Vertex *out = rs8_vertices(&d, &copy, &next, NULL, NULL);
        assert(out && copy.count == 1 && out[1].x == 8 && out[2].y == 8);
        free(out);
        m->last -= ND2_PAGE;
        assert(!rs8_vertices(&d, &q, &next, NULL, NULL));
        m->last += ND2_PAGE;
        p[4] = 3;
        assert(!rs8_vertices(&d, &q, &next, NULL, NULL));
        q.indices = 0x7fffffff;
        assert(!rs8_vertices(&d, &q, &next, NULL, NULL));
        q.count = RS8_MAX_PRIMITIVES + 1;
        assert(!rs8_input(&d, &q, 16, &length));
        q.count = 1;
        q.bytes = RS8_MAX_VERTICES * 16;
        assert(rs8_input(&d, &q, 16, &length));
        q.bytes += 16;
        assert(!rs8_input(&d, &q, 16, &length));
    }
    free(m);
}

// Addresses 9 through 12 of a long mip chain share the old fixed pitch
// area. Exercise every format, including the last complete DXT block.
static void wide_dimensions(void)
{
    assert(!rs8_dimension(0) && !rs8_dimension(513) && rs8_dimension(4096) && !rs8_dimension(8192));
    assert(!rs8_extent(0) && rs8_extent(513) && rs8_extent(4095) && !rs8_extent(4097));
    for (int n = 1; n <= 4096; ++n) {
        for (int i = -3; i < 4; ++i) for (int j = -1; j <= 1; ++j) {
            int p = i*n + j;
            assert(rs8_wrap(p, n, 1) == (p + 4*n) % n);
            assert(rs8_wrap(p, n, 3) == (p < 0 ? 0 : p < n ? p : n - 1));
            int mirrored = (p + 4*n) % (2*n), reflected = p < 0 ? -p - 1 : p;
            assert(rs8_wrap(p, n, 2) == (mirrored < n ? mirrored : n*2 - 1 - mirrored));
            assert(rs8_wrap(p, n, 4) == (p < 0 || p >= n ? -1 : p));
            assert(rs8_wrap(p, n, 5) == (reflected < n ? reflected : n - 1));
        }
    }
    for (unsigned format = RS8_565; format <= RS8_V16U16; ++format) {
        if (format == RS8_COLOR_ONLY) continue;
        unsigned block = rs8_block_bytes(format);
        const unsigned step = block ? block : rs8_pixel_bytes(format);
        for (unsigned shape = 0; shape < 10; ++shape) {
            unsigned size = !shape ? 512 : shape <= 3 ? 1024 : shape <= 6 ? 2048 : 4096;
            unsigned w = shape % 3 == 2 ? 1 : size;
            unsigned h = shape % 3 == 1 ? 1 : size;
            RS8Image m = {.width = w, .height = h, .format = format};
            unsigned at = XPDM_HEAP;
            const unsigned n = !shape ? 10 : shape <= 3 ? 11 : shape <= 6 ? 12 : 13;
            if (shape == 9 && !block && step == 4) {
                // The complete 32-bit square exceeds the 61 MiB heap.
                // Its width and row pitch remain valid on a shorter image.
                assert(rs8_append_level(&m, at, 16384) && !rs8_image_valid(&m, at, XPDM_BYTES));
                m.height = h = 2048;
                m.levels = 0;
            }
            for (unsigned i = 0; i < n; ++i) {
                unsigned pitch = (block ? (w + 3) / 4 : w) * step;
                if (pitch < 4000) pitch += step * (i % 3);
                if (size == 4096) {
                    assert(!rs8_append_level(&m, at, 0) && !rs8_append_level(&m, at, 16385));
                    pitch = (pitch + 3) & ~3u;
                    assert(!rs8_append_level(&m, at, pitch - 1));
                }
                assert(!rs8_append_level(&m, at, 65536 + pitch));
                assert(m.levels == i && rs8_append_level(&m, at, pitch));
                assert(rs8_offset_at(&m, i) == at && rs8_pitch_at(&m, i) == pitch);
                at += pitch * rs8_rows(format, h);
                assert(rs8_image_valid(&m, XPDM_HEAP, at));
                assert(!rs8_image_valid(&m, XPDM_HEAP, at - 1));
                if (w > 1) w >>= 1;
                if (h > 1) h >>= 1;
            }
            assert(m.levels == n && at <= XPDM_BYTES);
            RS8Image bad = m;
            if (n == 13) bad.full.low[12] = 255;
            else bad.large.pitch[n - 1] = 0;
            assert(!rs8_image_valid(&bad, XPDM_HEAP, at));
            bad = m;
            rs8_assign_offset(&bad, n - 1, XPDM_BYTES);
            assert(!rs8_image_valid(&bad, XPDM_HEAP, XPDM_BYTES));
            if (n >= 12) assert(!rs8_append_level(&m, 0, 4));
            ++m.levels;
            assert(!rs8_image_valid(&m, XPDM_HEAP, XPDM_BYTES));
        }
    }
}

// Compare the contiguous clear and a partial row with the same expected
// rectangle. All untouched planes and pixels must retain their old bits.
static void check_clear_planes(ND2 *d, RS8Packet q)
{
    for (unsigned wide = 0; wide < 2; ++wide) {
        q.version = wide ? RS8_VERSION_XRGB : RS8_VERSION;
        for (unsigned mask = 1; mask <= 3; ++mask) {
            q.clear = mask;
            for (unsigned i = 0; i < 4; ++i) {
                q.right = q.width - (i == 3);
                q.top = i == 2 ? 0 : q.height - 3;
                q.bottom = q.height - (i == 1);
                q.background = (i & 1) ? 0xffff00ff : 0xff000000;
                q.clear_z = i == 0 ? 0 : i == 2 ? 0x3f800000 : 0x3f000000;
                unsigned z = i == 0 ? 0 : i == 2 ? 65535 : 32768;
                memset(d->gpu, 0xa5, ND2_GPU_BYTES);
                assert(issue8(d, &q, RS8_CLEAR) == ND2_OK);
                const uint32_t *xrgb = (const uint32_t *)d->gpu + ND2_GPU_WORDS;
                for (unsigned j = 0; j < ND2_GPU_WORDS; ++j) {
                    unsigned x = j % ND2_GPU_PITCH, y = j / ND2_GPU_PITCH;
                    bool hit = x < q.right && y >= q.top && y < q.bottom;
                    bool rgb = hit && (mask & 1);
                    assert(d->gpu[j] == (rgb && !wide ? (i & 1 ? 0xf81f : 0) : 0xa5a5));
                    assert(xrgb[j] == (rgb && wide ? (q.background & 0xffffff) : 0xa5a5a5a5));
                    assert(d->gpu[ND2_GPU_WORDS + j] == (hit && (mask & 2) ? z : 0xa5a5));
                }
            }
        }
    }
    memset(d->gpu, 0, ND2_GPU_BYTES);
}

#include "test-exchange8.inc"
#include "test-samples8.inc"
#include "test-tall8.inc"

static unsigned stamp_reads8, stamp_fences8;
static uint64_t fake_stamp8(void)
{
    ++stamp_reads8;
    return UINT64_C(0x12345678fedcba98) + UINT64_C(0x23456789abcdef01);
}

static void time_fence8(void) { ++stamp_fences8; }

static void check_gpu_time8(ND2 *d)
{
    unsigned port = ND2_CONTROL + ND2_STAMP_LO;
    assert(d->gpu && !d->gpu_finish && !d->gpu_clock && !d->gpu_epoch);
    assert(!nd2_read(d, port, 4));
    d->gpu_clock = fake_stamp8;
    d->gpu_epoch = UINT64_C(0x12345678fedcba98);
    assert(!nd2_read(d, port, 4));
    d->gpu_finish = time_fence8;
    d->sync_status = true;
    assert(!nd2_read(d, port, 4));
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_QUERY_TIME));
    d->sync_status = false;
    assert(nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_QUERY_TIME));
    for (unsigned i = 0; i < 16; ++i) {
        assert(!nd2_read(d, port+i, 1));
        if (i < 15) assert(!nd2_read(d, port+i, 2));
        if ((i & 3) && i < 13) assert(!nd2_read(d, port+i, 4));
    }
    nd2_write(d, port, 4, 0);
    assert(nd2_read(d, ND2_CONTROL + ND2_EPOCH_LO, 4) == 0xfedcba98u);
    assert(nd2_read(d, ND2_CONTROL + ND2_EPOCH_HI, 4) == 0x12345678u);
    assert(!stamp_reads8 && !stamp_fences8);
    assert(nd2_read(d, port, 4) == 0xabcdef01u);
    assert(nd2_read(d, port+4, 4) == 0x23456789u);
    assert(stamp_reads8 == 2 && !stamp_fences8);
    assert(nd2_read(d, ND2_CONTROL + ND2_GPU_WAIT, 4) == ND2_GPU_IDLE && stamp_fences8 == 1);
    d->gpu_finish = NULL;
    d->gpu_clock = NULL;
    d->gpu_epoch = 0;
}
#include "test-depth9.inc"
#include "test-glide-depth.inc"
#include "test-pixel-fog.inc"
#include "test-address8.inc"
#include "test-channels8.inc"
#include "test-srgb8.inc"
#include "test-aniso8.inc"
#include "test-points8.inc"
#include "test-lines8.inc"
#include "test-polygon8.inc"
#include "test-skin8.inc"
#include "test-planes9.inc"

#include "flip8.h"

static void integrated_gpu(void)
{
    const unsigned active = 0xffff0000u | ND2_RASTER_VALID | 479;
    const unsigned blank = 0xffff0000u | ND2_RASTER_VALID | ND2_VBLANK | 480;
    assert(!rs_beam_supported(0) && !rs_beam_supported(~0u));
    assert(!rs_beam_supported(active) && !rs_beam_supported((1343u << 16) | 479));
    assert(rs_beam_supported((1343u << 16) | ND2_RASTER_VALID | ND2_VBLANK | 805));
    assert(!rs_raster_edge(0, blank, true) && !rs_raster_edge(blank, 0, false));
    assert(!rs_raster_edge(active, active, true) && !rs_raster_edge(active, active, false));
    assert(!rs_raster_edge(blank, blank + 1, true) && !rs_raster_edge(blank, blank, false));
    assert(rs_raster_edge(active, blank, true));
    assert(rs_raster_edge(blank, (uint16_t)active, false));
    assert(rs_raster_edge(active, (uint16_t)active, false));
    assert(rs_raster_edge(blank, (uint16_t)blank, true));
    for (unsigned n = 1; n <= 255; ++n) {
        assert(!rs_blank_due(0, active, n) && !rs_blank_due(0, 0, n));
        assert(rs_blank_due(0, blank, n));
        assert(rs_can_queue(0, active, n, false) && !rs_can_queue(0, 0, n, false));
        assert(!rs_can_queue(0, blank, n, false) && !rs_can_queue(0, active, n, true));
        for (unsigned delta = 0; delta <= 256; ++delta) {
            assert(rs_blank_due(blank, blank + (delta << 16), n) == (delta >= n));
            assert(rs_can_queue(blank, active + (delta << 16), n, false) == (delta >= n));
        }
    }
    const unsigned status = ND2_GPU_IMAGE | XPDM_HEAP;
    for (unsigned wait = 0; wait < 2; ++wait) {
        assert(rs_can_switch(0, XPDM_HEAP, !wait));
        assert(rs_can_switch(status, XPDM_HEAP, !wait));
        assert(!rs_can_switch(ND2_GPU_FLIP, XPDM_HEAP, !wait));
        assert(rs_can_switch(status, 0, !wait) == (wait != 0));
        assert(rs_can_switch(ND2_GPU_DRAW, XPDM_HEAP, !wait) == (wait != 0));
    }
    assert(rs_flip_ready(0, true) && rs_flip_ready(0, false));
    assert(rs_flip_ready(status, true) && rs_flip_ready(status, false));
    assert(!rs_flip_ready(ND2_GPU_DRAW, true) && rs_flip_ready(ND2_GPU_DRAW, false));
    assert(!rs_flip_ready(ND2_GPU_FLIP, true) && !rs_flip_ready(ND2_GPU_FLIP, false));
    Machine m = {.cards = 1};
    ND2 d;
    assert(nd2_create(&d, fetch_page, &m));
    d.extension = dispatch;
    d.state.active = 1;
    d.state.mode = 2;
    assert(!nd2_read(&d, ND2_CONTROL + ND2_HAS_GPU, 4));
    assert(!nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4));
    assert(!nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES2, 4));
    assert(!nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES3, 4));
    assert(!nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES4, 4));
    assert(!nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4));
    assert(!nd2_features5(0, ND2_CUBE_ANISOTROPY));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_COORD_WRAP | ND2_COORD_WRAP_SM3, ND2_GLIDE_COMBINE));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_COORD_WRAP, ND2_COORD_WRAP_SM3));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_CUBE_ANISOTROPY | ND2_VOLUME_ANISOTROPY, ND2_COORD_WRAP));
    assert(!nd2_features5(UINT32_MAX, ND2_CUBE_ANISOTROPY));
    assert(!nd2_features5(ND2_FEATURE_TAG4 | ND2_GLIDE_AUX_ALPHA, ND2_CUBE_ANISOTROPY));
    assert(!nd2_features5(ND2_FEATURE_TAG5, ND2_CUBE_ANISOTROPY));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_CUBE_ANISOTROPY, ND2_VOLUME_ANISOTROPY));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_VOLUME_ANISOTROPY, ND2_CUBE_ANISOTROPY));
    assert(!nd2_features4(UINT32_MAX, ND2_GLIDE_AUX_ALPHA));
    assert(!nd2_features4(ND2_FEATURE_TAG3 | ND2_PS2A, ND2_GLIDE_AUX_ALPHA));
    assert(!nd2_features4(ND2_FEATURE_TAG4, ND2_GLIDE_AUX_ALPHA));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | ND2_GLIDE_AUX_ALPHA, ND2_MATRIX_PALETTE));
    assert(!nd2_features4(UINT32_MAX, ND2_MATRIX_PALETTE));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | ND2_GLIDE_AUX_ALPHA | ND2_MATRIX_PALETTE, ND2_VERTEX_TWEEN));
    assert(!nd2_features4(UINT32_MAX, ND2_VERTEX_TWEEN));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 7, ND2_TEXTURE_BLEND));
    assert(!nd2_features4(UINT32_MAX, ND2_TEXTURE_BLEND));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 15, ND2_TEXTURE_INPUTS));
    assert(!nd2_features4(UINT32_MAX, ND2_TEXTURE_INPUTS));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 31, ND2_PREMODULATE));
    assert(!nd2_features4(UINT32_MAX, ND2_PREMODULATE));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 63, ND2_WIDE_UNORM));
    assert(!nd2_features4(UINT32_MAX, ND2_WIDE_UNORM));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 127, ND2_WIDE_SNORM));
    assert(!nd2_features4(UINT32_MAX, ND2_WIDE_SNORM));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 255, ND2_GLIDE_RANGE));
    assert(!nd2_features4(UINT32_MAX, ND2_GLIDE_RANGE));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 511, ND2_CXV8U8));
    assert(!nd2_features4(UINT32_MAX, ND2_CXV8U8));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 2047, ND2_TEXTURE_PALETTE));
    assert(!nd2_features4(UINT32_MAX, ND2_TEXTURE_PALETTE));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | 4095, ND2_GLIDE_STATS));
    assert(!nd2_features4(UINT32_MAX, ND2_GLIDE_STATS));
    nd2_write(&d, ND2_CONTROL + ND2_STATS_CONTROL, 4, ND2_STATS_START);
    assert(!d.counting_pixels);
    assert(!nd2_features3(ND2_FEATURE_TAG3, ND2_PS2A));
    assert(!nd2_features3(ND2_FEATURE_TAG3 | ND2_PS2A, ND2_PS2_STATIC));
    assert(!nd2_features3(ND2_FEATURE_TAG3 | ND2_PS2A | ND2_PS2_STATIC, ND2_PS2_DYNAMIC));
    assert(!nd2_read(&d, ND2_CONTROL + ND2_GPU_WAIT, 4));
    assert(!nd2_features2(UINT32_MAX, ND2_QUERY_EVENT));
    assert(!nd2_features2(ND2_FEATURE_TAG2 | ND2_VERTEX_FORMATS, ND2_QUERY_EVENT));
    assert(!nd2_features2(0xffffffffu, ND2_VERTEX_FORMATS));
    assert(!nd2_features2(ND2_FEATURE_TAG | 0xffff, ND2_VERTEX_FORMATS));
    assert(!nd2_features2(ND2_FEATURE_TAG2, ND2_VERTEX_FORMATS));
    assert(!nd2_features(0, ND2_D24S8) && !nd2_features(UINT32_MAX, ND2_D24S8));
    assert(!nd2_features(ND2_FEATURE_TAG, ND2_D24S8));
    assert(!nd2_features(ND2_FEATURE_TAG | ND2_D24S8, ND2_ARGB_TARGET));
    assert(!nd2_features(ND2_FEATURE_TAG | ND2_ARGB_TARGET, ND2_ARGB_TARGET | ND2_SEPARATE_ALPHA));
    assert(!nd2_features(ND2_FEATURE_TAG | ND2_D24S8, ND2_D24S8 | ND2_TWO_SIDED));
    RS8Packet q = {
        .size=sizeof(q), .version=RS8_VERSION, .cards=1,
        .width=1024, .height=768, .clear=3, .right=1024, .bottom=768,
        .clear_z=0x3f800000, .background=0xffff00ff
    };
    assert(issue8(&d, &q, RS8_CLEAR) == ND2_INVALID);
    d.gpu = calloc(1, ND2_GPU_BYTES);
    assert(d.gpu && nd2_read(&d, ND2_CONTROL + ND2_HAS_GPU, 4) == 0x31554752u);
    nd2_write(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4, 0);
    nd2_write(&d, ND2_CONTROL + ND2_GPU_FEATURES2, 4, 0);
    nd2_write(&d, ND2_CONTROL + ND2_GPU_FEATURES4, 4, 0);
    nd2_write(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4, 0);
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_GLIDE_COMBINE));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | 2047u, ND2_GLIDE_PREFOG));
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_GLIDE_PREFOG));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | 1023u, ND2_GLIDE_Z24));
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_GLIDE_Z24));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | 255u, ND2_SRGB_CHANNELS));
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_SRGB_CHANNELS));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | 127u, ND2_PACKED_RGB));
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_PACKED_RGB));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | 63u, ND2_TEXTURE_422));
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_TEXTURE_422));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | 31u, ND2_FIXED8));
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_FIXED8));
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_COORD_WRAP | ND2_COORD_WRAP_SM3));
    assert(nd2_features5(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_CUBE_ANISOTROPY | ND2_VOLUME_ANISOTROPY));
    nd2_write(&d, ND2_CONTROL + ND2_STATS_CONTROL, 4, ND2_STATS_START);
    assert(!d.counting_pixels);
    assert(nd2_features4(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES4, 4),
                         ND2_GLIDE_AUX_ALPHA | ND2_MATRIX_PALETTE | ND2_VERTEX_TWEEN |
                         ND2_TEXTURE_BLEND | ND2_TEXTURE_INPUTS | ND2_PREMODULATE | ND2_WIDE_UNORM | ND2_WIDE_SNORM |
                         ND2_GLIDE_RANGE | ND2_CXV8U8 | ND2_TEXTURE_PALETTE));
    nd2_write(&d, ND2_CONTROL + ND2_GPU_FEATURES3, 4, 0);
    assert(nd2_features3(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES3, 4), ND2_PS2A | ND2_PS2_STATIC | ND2_PS2_DYNAMIC));
    assert(nd2_features2(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES2, 4), ND2_VERTEX_FORMATS | ND2_MRT));
    assert(!nd2_features2(ND2_FEATURE_TAG2 | ND2_QUERY_EVENT | ND2_QUERY_OCCLUSION, ND2_MRT));
    assert(!nd2_features2(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES2, 4), ND2_QUERY_EVENT));
    assert(!nd2_read(&d, ND2_CONTROL + ND2_GPU_WAIT, 4));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_D24S8 | ND2_ARGB_TARGET));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_SEPARATE_ALPHA));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_D24S8 | ND2_TWO_SIDED));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_ADDRESS_MODES));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_GLIDE_DEPTH));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_CHANNEL_TEXTURES));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_SRGB));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_SAMPLER_LOD));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_GLIDE_MIPS));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_ANISOTROPY));
    assert(nd2_features(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_USER_CLIP));
    assert(!nd2_features(ND2_FEATURE_TAG | ND2_ANISOTROPY, ND2_USER_CLIP));
    check_channel_textures();
    check_float_textures();
    CopyRequest r = {XPDM_VERSION, sizeof r, XPDM_COPY, 1, XPDM_HEAP, 4096, 1024, 768};
    assert(issue(&d, XPDM_COPY, &r) == ND2_UNSUPPORTED);
    check_clear_planes(&d, q);
    assert(issue8(&d, &q, RS8_PS_PROBE) == ND2_OK);
    assert(issue8(&d, &q, RS8_CLEAR) == ND2_OK);
    assert(issue8(&d, &q, RS8_END) == ND2_OK);
    for (unsigned i = 0; i < ND2_GPU_WORDS; i++) {
        assert(d.gpu[i] == 0xf81f);
        assert(d.gpu[ND2_GPU_WORDS + i] == 65535);
    }
    r.cards = 2;
    assert(issue(&d, XPDM_COPY, &r) == ND2_UNSUPPORTED);
    r.cards = 1;
    assert(issue(&d, XPDM_COPY, &r) == ND2_OK);
    for (unsigned i = 0; i < ND2_GPU_WORDS; ++i) assert(d.pixels[XPDM_HEAP/4 + i] == 0xff00ff);
    q.version = RS8_VERSION_XRGB;
    q.clear = 1;
    q.background = 0xff123456;
    assert(issue8(&d, &q, RS8_CLEAR) == ND2_OK);
    assert(issue8(&d, &q, RS8_END) == ND2_OK);
    r.code = XPDM_XRGB;
    r.pitch = 2048;
    assert(issue(&d, r.code, &r) == ND2_INVALID);
    r.pitch = 4096;
    assert(issue(&d, r.code, &r) == ND2_OK);
    for (unsigned i = 0; i < ND2_GPU_WORDS; ++i) {
        assert(d.pixels[XPDM_HEAP/4+i] == 0x123456);
        assert(d.gpu[i] == 0xf81f);
    }
    r.code = XPDM_Z;
    r.base = XPDM_BYTES - 2*ND2_GPU_WORDS;
    r.pitch = 2048;
    assert(issue(&d, XPDM_Z, &r) == ND2_OK);
    for (unsigned i = 0; i < ND2_GPU_WORDS/2; ++i) assert(d.pixels[r.base/4 + i] == UINT32_MAX);
    r.base += 4;
    assert(issue(&d, XPDM_Z, &r) == ND2_INVALID);
    q.width = 1025;
    assert(issue8(&d, &q, RS8_CLEAR) == ND2_INVALID);
    q.width = 1024;
    assert(issue8(&d, &q, RS8_TARGET_PROBE) == ND2_OK);
    front_exchange(&d);
    front32_exchange(&d);
    masked_clear32(&d);
    target_exchange(&d);
    assert(issue8(&d, &q, RS8_POINT_PROBE) == ND2_OK);
    assert(issue8(&d, &q, RS8_SCISSOR_PROBE) == ND2_OK);
    assert(issue8(&d, &q, RS8_PS13_PROBE) == ND2_OK);
    assert(issue8(&d, &q, RS8_PS14_PROBE) == ND2_OK);
    assert(issue8(&d, &q, RS8_VS20_PROBE) == ND2_OK);
    assert(issue8(&d, &q, RS8_NPOT_PROBE) == ND2_OK);
    assert(issue8(&d, &q, RS8_PS20_PROBE) == ND2_OK);
    vs20_draw(&d);
    pixel_draw14(&d);
    pixel_draw20(&d);
    output_test(&d);
    check_srgb8(&d);
    check_aniso8();
    projected_expansion(&d);
    point_draw(&d);
    line_draw(&d);
    polygon_draw(&d);
    assert(issue8(&d, &q, RS8_SKIN_PROBE) == ND2_OK);
    skin_draw(&d);
    indexed_skin(&d);
    check_planes9(&d);
    check_glide_depth(&d);
    check_pixel_fog(&d);
    check_d24s8(&d);
    check_mrt9(&d);
    check_float_targets(&d);
    check_samples8(&d);
    check_gpu_time8(&d);
    check_tall_targets(&d);
    q.cards = m.cards = 2;
    assert(issue8(&d, &q, RS8_CLEAR) == ND2_INVALID);
    nd2_destroy(&d);
    puts("RS-GPU: no PCI, 1024x768 colour, depth and readback OK");
}

// NT5 software T&L can leave a projected triangle undefined and can
// omit all UVs for a one-texel texture. Exercise the whole command with
// valid triangles on both sides and no mapping after the last vertex.
static void projected_draw(ND2 *d, V2Card *pair, unsigned cards)
{
    Machine *m = d->context;
    float xyzw[][4] = {{0,0,0,1}, {8,0,0,1}, {8,8,0,1}, {0,8,0,1}, {2,6,0,1}};
    uint16_t ix[] = {0,1,2, 4,1,2, 0,2,3};
    RS8Packet q = {
        .size = sizeof(q), .version = RS8_VERSION, .cards = cards,
        .width = 8, .height = 8, .clear = 1, .right = 8, .bottom = 8,
        .vertices = 0x5000 - sizeof xyzw, .bytes = sizeof xyzw, .stride = 16, .fvf = 4,
        .primitive = RS8_SINGLE, .count = 3, .indices = 0x4e00, .index_stride = 6,
        .image = {1,1, RS8_8888, 1, .offset = {XPDM_HEAP}, .pitch = {4}},
        .style = {.cull = 1, .shade = 2,
                  .stage = {.u = 1, .v = 1, .mag = 2, .min = 2, .mip = 1,
                            .color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2}},
    };
    m->deny = 1;
    d->pixels[XPDM_HEAP / 4] = 0xff00ff00;
    for (unsigned axis = 0; axis < 3; ++axis) {
        float saved = xyzw[4][axis];
        xyzw[4][axis] = NAN;
        ix[3] = 0; ix[4] = 1; ix[5] = 2;
        ix[3 + axis] = 4;
        memcpy(m->pages[0] + 0xe00, ix, sizeof ix);
        memcpy(m->pages[0] + ND2_PAGE - sizeof xyzw, xyzw, sizeof xyzw);
        xyzw[4][axis] = saved;
        assert(issue8(d, &q, RS8_CLEAR) == ND2_OK);
        unsigned before = pair->triangles;
        assert(issue8(d, &q, RS8_DRAW) == ND2_OK && pair->triangles == before + 2);
        for (unsigned n = 0; n < cards; ++n) {
            V2Surface s;
            assert(v2_surface(pair + n, &s));
            for (unsigned y = n; y < 8; y += cards) for (unsigned x = 0; x < 8; ++x)
                assert(pair[n].frame[v2_index(&s, pair[n].front ^ 1, x, y)] == 0x07e0);
        }
    }
    q.count = 1;
    ix[0] = 4;
    memcpy(m->pages[0] + 0xe00, ix, sizeof ix);
    unsigned before = pair->triangles;
    assert(issue8(d, &q, RS8_DRAW) == ND2_OK && pair->triangles == before);
    ix[2] = 5;
    memcpy(m->pages[0] + 0xe00, ix, sizeof ix);
    assert(issue8(d, &q, RS8_DRAW) == ND2_INVALID); // index beyond the stream
    q.bytes += 16;
    assert(issue8(d, &q, RS8_DRAW) == ND2_INVALID); // unmapped after NaN
    // End each stream at the last readable byte. A missing set must
    // match FLOAT2(0,0), including bilinear taps outside the texture.
    const uint16_t square[] = {0,1,2, 0,2,3};
    memcpy(m->pages[0] + 0xe00, square, sizeof square);
    q.count = 2;
    q.image.width = q.image.height = 2;
    q.image.pitch[0] = 8;
    for (unsigned i = 1; i < 4; ++i) d->pixels[XPDM_HEAP/4 + i] = 0xff0000ff;
    for (unsigned mode = 3; mode <= 4; ++mode) {
        unsigned expected = 0;
        for (unsigned variant = 0; variant < 3; ++variant) {
            q.style.stage.u = q.style.stage.v = mode;
            rs8_set_border(&q.style.stage, 0xffff0000);
            q.stride = variant == 1 ? 16 : 24;
            q.fvf = variant == 1 ? 4 : 0x104;
            q.bytes = 4*q.stride;
            q.vertices = 0x5000 - q.bytes;
            for (unsigned i = 0; i < 4; ++i) {
                float v[6] = {xyzw[i][0],xyzw[i][1],0,1,0,0};
                if (variant == 2) v[4] = v[5] = .75f;
                memcpy(m->pages[0] + ND2_PAGE - q.bytes + i*q.stride, v, q.stride);
            }
            assert(issue8(d, &q, RS8_CLEAR) == ND2_OK);
            q.style.stage.coord = 8;
            assert(issue8(d, &q, RS8_DRAW) == ND2_INVALID);
            q.style.stage.coord = 1u << 16;
            assert(issue8(d, &q, RS8_DRAW) == ND2_INVALID);
            q.style.stage.coord = variant == 2 ? 7 : 0;
            assert(issue8(d, &q, RS8_DRAW) == ND2_OK);
            for (unsigned n = 0; n < cards; ++n) {
                V2Surface s;
                assert(v2_surface(pair + n, &s));
                for (unsigned y = n; y < 8; y += cards) for (unsigned x = 0; x < 8; ++x) {
                    unsigned color = pair[n].frame[v2_index(&s, pair[n].front ^ 1, x, y)];
                    if (!variant && !x && !y) expected = color;
                    assert(color == expected);
                }
            }
        }
        assert(mode == 3 ? expected == 0x07e0 : ((expected & 0xf800) && (expected & 0x07e0)));
    }
    assert(issue8(d, &q, RS8_END) == ND2_OK);
    m->deny = 0;
}

static void stream_test(V2Card *pair, unsigned cards)
{
    wide_dimensions();
    check_address_modes();
    check_wrap();
    screen_sets8();
    screen_nan8();
    screen_ps_axes();

    long_indices();
    dword_indices();
    block_test();
    combiner_test();
    texture_blend_test();
    texture_inputs_test();
    premodulate_test();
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
    typedef struct { float x, y, z, rw; uint32_t diffuse, secondary; float u, v; } OneUV;
    OneUV v[4] = {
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
    q.image = (RS8Image){2, 2, RS8_8888, 2, .offset = {FB_SIZE, FB_SIZE + 16}, .pitch = {8, 4}};
    uint32_t *tex = d.pixels + FB_SIZE / 4;
    for (unsigned i = 0; i < 4; ++i) tex[i] = 0xffff0000;
    tex[4] = 0x7f0000ff;
    assert(rs8_image_valid(&q.image, FB_SIZE, VRAM));
    assert(rs8_pack(rs8_filter((const uint8_t *)d.pixels, &q.image, &q.style.stage, (RS8UV){0, 0}, .8f)) == tex[4]);
    assert(rs8_pack(rs8_filter((const uint8_t *)d.pixels, &q.image, &q.style.stage, (RS8UV){1, -1}, .2f)) == tex[0]);
    q.image.offset[1] = XPDM_BYTES;
    assert(issue8(&d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.image.offset[1] = FB_SIZE + 16;
    q.indices = q.index_stride = 0;
    q.primitive = RS8_STRIP;
    OneUV tmp = v[2];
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
    projected_draw(&d, pair, cards);
    pixel_draw(&d, pair, cards);
    vs_draw(&d, pair, cards);
    model_test(&d, pair, cards);
    dual_test(&d, pair, cards);
    nd2_destroy(&d);
}
