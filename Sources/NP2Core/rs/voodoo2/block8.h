// The C sampler and the Metal program compile the same decoder. Keep the
// math in integer bytes, including rounding at each palette entry. Each
// argument is a little-endian word from one validated 4x4 block.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_BLOCK_CODE
#define RS8_BLOCK_CODE(...) __VA_ARGS__
#endif
RS8_BLOCK_CODE(
static inline unsigned rs8_endpoint(unsigned c)
{
    unsigned r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return ((r * 8 + r / 4) << 16) | ((g * 4 + g / 16) << 8) | (b * 8 + b / 4);
}

static inline unsigned rs8_palette(unsigned colors, unsigned entry, unsigned three)
{
    unsigned u = rs8_endpoint(colors), v = rs8_endpoint(colors >> 16);
    if (entry < 2) return entry ? v : u;
    if (three) return (u & v) + (((u ^ v) & 0xfefefeu) >> 1);
    unsigned first = entry == 2 ? 2 : 1;
    unsigned rgb = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        unsigned a = (u >> shift) & 255u, b = (v >> shift) & 255u;
        rgb |= ((a * first + b * (3 - first) + 1) / 3) << shift;
    }
    return rgb;
}

static inline unsigned rs8_decode_block(unsigned kind, unsigned lo, unsigned hi,
                                        unsigned colors, unsigned selectors, unsigned pixel)
{
    unsigned entry = (selectors >> (2 * pixel)) & 3;
    unsigned three = kind == 1 && (colors & 65535u) <= (colors >> 16);
    if (three && entry == 3) return 0;
    unsigned rgb = rs8_palette(colors, entry, three);
    unsigned a = 255u;
    if (kind == 2 || kind == 3) {
        a = (((pixel < 8 ? lo : hi) >> (4 * (pixel & 7))) & 15u) * 17;
    } else if (kind >= 4) {
        // The sixth 3-bit alpha selector straddles the two input words.
        unsigned bits = pixel < 10 ? (lo >> 16) | (hi << 16) : hi;
        unsigned i = (bits >> (3 * pixel - (pixel < 10 ? 0 : 16))) & 7;
        unsigned x = lo & 255u, y = (lo >> 8) & 255u;
        if (i < 2) a = i ? y : x;
        else if (x <= y && i >= 6) a = i == 7 ? 255 : 0;
        else {
            unsigned den = x > y ? 7 : 5, k = i - 1;
            a = ((den - k) * x + k * y + den / 2) / den;
        }
    }
    return (a << 24) | rgb;
}
)
#undef RS8_BLOCK_CODE
