// Expand each component independently with nearest rounding. Exercise
// every 8/16-bit code and a changing subset of both 32-bit formats.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned channel_component(unsigned v, unsigned shift, unsigned mask)
{
    return (((v >> shift) & mask) * 255 + mask / 2) / mask;
}

static unsigned channel_reference(unsigned f, unsigned v)
{
    unsigned a = 255, r = 0, g = 0, b = 0;
    switch (f) {
    case RS8_A8: a = v; break;
    case RS8_A4L4: a = (v >> 4) * 17; r = g = b = (v & 15) * 17; break;
    case RS8_A8L8: a = v >> 8; r = g = b = v & 255; break;
    case RS8_L8: r = g = b = v; break;
    case RS8_L16: r = g = b = channel_component(v, 0, 65535); break;
    case RS8_X4444:
        r = channel_component(v, 8, 15);
        g = channel_component(v, 4, 15);
        b = channel_component(v, 0, 15);
        break;
    case RS8_R332: case RS8_A8332:
        if (f == RS8_A8332) a = v >> 8;
        r = channel_component(v, 5, 7);
        g = channel_component(v, 2, 7);
        b = channel_component(v, 0, 3);
        break;
    case RS8_ABGR8: case RS8_XBGR8:
        if (f == RS8_ABGR8) a = v >> 24;
        r = v & 255;
        g = (v >> 8) & 255;
        b = (v >> 16) & 255;
        break;
    default: assert(0);
    }
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static void check_channel_textures(void)
{
    unsigned checked = 0;
    static const unsigned width[] = {1,1,1,1, 2,2,2,2, 4,4};
    for (unsigned f = RS8_L8; f < RS8_CHANNEL_END; ++f) {
        unsigned n = width[f-RS8_L8], count = n == 1 ? 256 : 65536;
        assert(rs8_pixel_bytes(f) == n && !rs8_block_bytes(f));
        assert(rs8_matches_image(2, f) && !rs8_matches_image(RS8_BUMP, f));
        RS8Image im = {.width=3,.height=1,.format=f,.levels=1,.pitch={3*n},.offset={n}};
        assert(rs8_image_valid(&im, n, 4*n) && !rs8_image_valid(&im, n, 4*n-1));
        im.pitch[0]--;
        assert(!rs8_image_valid(&im, n, 4*n));
        uint8_t *value = malloc(n);
        assert(value);
        for (unsigned i = 0; i < count; ++i) {
            unsigned v = n == 4 ? i * 0x9e3779b1u : i;
            memcpy(value, &v, n);
            RS8Color c = rs8_texel(value, f);
            assert(rs8_pack(c) == channel_reference(f, v));
            if (f == RS8_L16) assert(fabs((double)c.x - v / 65535.) < 0x1p-24);
        }
        free(value);
        checked += count;
    }
    assert(!rs8_pixel_bytes(RS8_CHANNEL_END) && !rs8_matches_image(2, UINT32_MAX));
    printf("RS-GPU: %u alpha, luminance, packed RGB and ABGR decodes OK\n", checked);
}
