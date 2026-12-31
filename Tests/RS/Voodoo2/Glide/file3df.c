/* Public Gu3dfInfo layout, byte order, host mip lengths and failure paths.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "file3df.h"

static uint8_t input[MAX_3DF], output[MAX_3DF + 2];

static void layouts(void)
{
    static const struct { const char *name; unsigned id, step, table; } formats[] = {
        {"rgb332",0,1,0}, {"yiq",1,1,80}, {"a8",2,1,0}, {"I8",3,1,0},
        {"ai44",4,1,0}, {"P8",5,1,1024}, {"argb8332",8,2,0}, {"aYiq8422",9,2,80},
        {"rgb565",10,2,0}, {"argb1555",11,2,0}, {"argb4444",12,2,0},
        {"ai88",13,2,0}, {"ap88",14,2,1024}
    };
    unsigned runs = 0;
    for (unsigned f = 0; f < sizeof formats / sizeof formats[0]; ++f)
    for (int small = 0; small <= 8; ++small)
    for (int large = small; large <= 8; ++large)
    for (int aspect = -3; aspect <= 3; ++aspect) {
        unsigned x = aspect > 0 ? 1u << aspect : 1;
        unsigned y = aspect < 0 ? 1u << -aspect : 1;
        unsigned n = snprintf((char *)input, HEADER_3DF,
            "3df v1.4\r\n%s\r\nlod range: %u %u\r\naspect ratio: %u %u\r\n",
            formats[f].name, 1u << small, 1u << large, x, y);
        unsigned w = (1u << large) / y, h = (1u << large) / x;
        if (!w) w = 1;
        if (!h) h = 1;
        unsigned pixels = 0;
        for (int i = 0; i <= large - small; ++i)
            pixels += ((w >> i) ? w >> i : 1) * ((h >> i) ? h >> i : 1);
        unsigned bytes = pixels * formats[f].step;
        unsigned first = n + formats[f].table, size = first + bytes;
        assert(size <= sizeof input);
        for (unsigned i = n; i < size; ++i) input[i] = (i * 19 + 9) & 255;
        for (int v3 = 0; v3 < 2; ++v3, ++runs) {
            Image3df image;
            assert(!inspect_3df(&image, input, size-1, v3));
            assert(inspect_3df(&image, input, size, v3));
            Header3df a = image.header;
            assert(a.width == w && a.height == h && (unsigned)a.format == formats[f].id);
            assert(a.small == (v3 ? small : 8-small) && a.large == (v3 ? large : 8-large));
            assert(a.aspect == (v3 ? aspect : 3-aspect));
            assert(image.offset == n && image.bytes == bytes);
            Info3df info = {.header=a, .data=output+1, .bytes=bytes};
            output[0] = output[bytes+1] = 0xcd;
            assert(decode_3df(&info, input, size, v3));
            assert(output[0] == 0xcd && output[bytes+1] == 0xcd);
            for (unsigned i = 0; i < bytes; ++i) {
                unsigned j = formats[f].step == 1 ? i : i & 1 ? i-1 : i+1;
                assert(output[i+1] == input[first+j]);
            }
            if (formats[f].table == 1024) {
                for (int i = 0; i < 256; ++i) {
                    unsigned word = 0;
                    for (int j = 0; j < 4; ++j) word = word * 256 + input[n+i*4+j];
                    assert(info.table.palette[i] == word);
                }
            } else if (formats[f].table == 80) {
                const NccTable *t = &info.table.ncc;
                for (unsigned i = 0; i < 16; ++i) {
                    assert(t->y[i] == input[n+i*2+1]);
                    assert(((t->packed[i/4] >> (i%4*8)) & 255) == t->y[i]);
                }
                for (unsigned i = 0; i < 24; ++i) {
                    const uint8_t *p = input + n + 32 + 2*i;
                    int val = (p[0]%2)*256 + p[1];
                    assert((i < 12 ? t->i : t->q)[i%12/3][i%3] == val);
                    assert((int)((t->packed[4+i/3] >> (18-9*(i%3))) & 511) == val);
                }
            }
        }
    }
    printf("3df: %u Glide 2/3 mappings, compact tails, palette and NCC words OK\n", runs);
}

static void invalid(void)
{
    static const char *const bad[] = {
        "3df v1.0\nrgb565\nlod range: 2 1\naspect ratio: 1 1\n",
        "3df v1.1\na8\nlod range: 1 512\naspect ratio: 1 1\n",
        "3df v1.1\ni8\nlod range: 1 3\naspect ratio: 1 1\n",
        "3df v1.1\ni8\nlod range: 1 8\naspect ratio: 1 16\n",
        "3df v1.1\ni8\nlod range: 1 8\naspect ratio: 0 1\n",
        "3df v1.1\ni8\nlod range: 1 8\naspect ratio: 2 2\n",
        "3df v1.1\na8\nlod range: 0 1\naspect ratio: 1 1\n",
        "3df v1.1\nrgb565x\nlod range: 1 1\naspect ratio: 1 1\n",
        "3df v1.1\ni8\nlod range: 1 1\naspect ratio: 1 1",
        "3df v1.1\ni8\nlod range: 1 4294967297\naspect ratio: 1 1\n",
        "3df v1.1\ni8\nlod range: 1 1\naspect ratio: 1 1\textra\n",
        "3df v2.0\np8\nlod range: 1 1\naspect ratio: 1 1\n",
    };
    Image3df image;
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        memset(input, 0, sizeof input);
        memcpy(input, bad[i], strlen(bad[i]));
        assert(!inspect_3df(&image, input, sizeof input, 0));
    }
    memset(input, ' ', HEADER_3DF);
    assert(!inspect_3df(&image, input, sizeof input, 1));
    unsigned n = snprintf((char *)input, HEADER_3DF, "3df v1.0\np8\nlod range: 1 1\naspect ratio: 1 1\n");
    input[n+1024] = '\n';
    unsigned size = n + 1025;
    assert(inspect_3df(&image, input, size, 1));
    assert(!inspect_3df(&image, input, MAX_3DF+1, 1));
    Info3df info = {.header=image.header, .bytes=1, .data=output};
    memset(&info.table, 0xab, sizeof info.table);
    Info3df before = info;
    output[0] = 0xec;
    for (unsigned i = 0; i < size; ++i) assert(!decode_3df(&info, input, i, 1));
    assert(!decode_3df(&info, input, size, 0));
    info.bytes = 0;
    assert(!decode_3df(&info, input, size, 1));
    info.bytes = 1;
    info.header.large = 1;
    assert(!decode_3df(&info, input, size, 1));
    assert(!memcmp(&info.table, &before.table, sizeof info.table) && output[0] == 0xec);
    info = before;
    assert(decode_3df(&info, input, size, 1) && output[0] == '\n');
}

int main(void)
{
    layouts();
    invalid();
    return 0;
}
