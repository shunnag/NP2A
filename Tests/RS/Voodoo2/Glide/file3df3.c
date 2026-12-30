/* H5 3df headers and the packed, big-endian 32-bit file layout.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define RS_GLIDE3 1
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "file3df.h"

static unsigned header(uint8_t *p, const char *name, int small, int large, int aspect)
{
    return snprintf((char *)p, HEADER_3DF,
        "3df v1.1\n%s\nlod range: %u %u\naspect ratio: %u %u\n",
        name, 1u << small, 1u << large, aspect > 0 ? 1u << aspect : 1,
        aspect < 0 ? 1u << -aspect : 1);
}

static void layouts(void)
{
    static const struct { const char *name; unsigned id, step, table; } formats[] = {
        {"rgb332",0,1,0}, {"YIQ",1,1,80}, {"a8",2,1,0}, {"i8",3,1,0},
        {"AI44",4,1,0}, {"p8",5,1,1024}, {"argb8332",8,2,0}, {"ayiq8422",9,2,80},
        {"rgb565",10,2,0}, {"argb1555",11,2,0}, {"argb4444",12,2,0},
        {"ai88",13,2,0}, {"ap88",14,2,1024}, {"Argb8888",18,4,0}
    };
    // The query sees at most HEADER_3DF bytes even when the file is very large.
    uint8_t buf[HEADER_3DF];
    unsigned runs = 0;
    for (unsigned i = 0; i < sizeof formats / sizeof formats[0]; ++i)
    for (int large = 0; large <= 11; ++large)
    for (int small = 0; small <= large; ++small)
    for (int aspect = -3; aspect <= 3; ++aspect) {
        unsigned n = header(buf, formats[i].name, small, large, aspect);
        unsigned pixels = 0, w = 0, h = 0;
        for (int l = small; l <= large; ++l) {
            int x = aspect < 0 ? l + aspect : l, y = aspect > 0 ? l - aspect : l;
            w = x > 0 ? 1u << x : 1;
            h = y > 0 ? 1u << y : 1;
            pixels += w * h;
        }
        unsigned bytes = pixels * formats[i].step, size = n + formats[i].table + bytes;
        Image3df image;
        assert(!inspect_3df(&image, buf, size - 1, 1));
        assert(inspect_3df(&image, buf, size, 1));
        assert(image.offset == n && image.bytes == bytes);
        assert(image.header.width == w && image.header.height == h);
        assert(image.header.large == large && image.header.small == small);
        assert(image.header.aspect == aspect && (unsigned)image.header.format == formats[i].id);
        assert(inspect_3df(&image, buf, size, 0) == (large <= 8 && formats[i].step != 4));
        ++runs;
    }
    Image3df image;
    header(buf, "ARGB8888", 0, 12, 0);
    assert(!inspect_3df(&image, buf, MAX_3DF, 1));
    header(buf, "ARGB8888", 0, 11, 0);
    assert(!inspect_3df(&image, buf, MAX_3DF + 1, 1));
    assert(runs == 7644);
    printf("H5 3df: %u complete and truncated layouts OK\n", runs);
}

static void pixels(void)
{
    enum { BYTES = 22369620 };
    static uint8_t input[HEADER_3DF + BYTES], output[BYTES + 2];
    unsigned n = header(input, "ARGB8888", 0, 11, 0);
    for (unsigned i = 0; i < BYTES; ++i) input[n+i] = (uint8_t)(19*i + (i >> 10) + (i >> 17));
    Image3df image;
    assert(inspect_3df(&image, input, n + BYTES, 1));
    assert(image.bytes == BYTES);
    Info3df f = {.header=image.header, .data=output+1, .bytes=BYTES-1};
    memset(output, 0x5a, sizeof output);
    assert(!decode_3df(&f, input, n + BYTES, 1));
    ++f.bytes;
    assert(!decode_3df(&f, input, n + BYTES - 1, 1));
    f.header.format = RGB565;
    assert(!decode_3df(&f, input, n + BYTES, 1));
    for (unsigned i = 0; i < sizeof output; ++i) assert(output[i] == 0x5a);
    f.header.format = ARGB8888;
    assert(decode_3df(&f, input, n + BYTES, 1));
    assert(output[0] == 0x5a && output[BYTES+1] == 0x5a);
    for (unsigned i = 0; i < BYTES; i += 4)
        for (unsigned j = 0; j < 4; ++j)
            assert(output[1+i+j] == input[n+i+3-j]);
    printf("H5 3df: %u packed bytes, all 12 ARGB8888 levels OK\n", BYTES);
}

int main(void)
{
    layouts();
    pixels();
    return 0;
}
