/* 3df v1 texture files. Header and pixel conversion without stdio.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"
#include "ncc.h"

typedef struct {
    uint32_t width, height;
    int32_t small, large, aspect, format;
} Header3df;

typedef struct {
    Header3df header;
    union { NccTable ncc; uint32_t palette[256]; } table;
    void *data;
    uint32_t bytes;
} Info3df;

#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(Info3df) == 1056 && offsetof(Info3df, data) == 1048, "Win32 Gu3dfInfo");
#endif

// Bound the allocation by the largest packed square chain plus a
// full palette. The top level and the pixel size differ on H5.
#ifdef RS_GLIDE3
enum { MAX_EDGE_3DF = 2048, MAX_BPP_3DF = 4, LAST_3DF = ARGB8888 };
#else
enum { MAX_EDGE_3DF = 256, MAX_BPP_3DF = 2, LAST_3DF = AP88 };
#endif
enum {
    HEADER_3DF = 256,
    MAX_3DF = HEADER_3DF + 1024 + (4 * MAX_EDGE_3DF * MAX_EDGE_3DF - 1) / 3 * MAX_BPP_3DF
};

typedef struct {
    Header3df header;
    unsigned offset, bytes;
} Image3df;

typedef struct { const uint8_t *p, *end; } Text3df;

static inline void spaces_3df(Text3df *s)
{
    while (s->p < s->end && (*s->p == ' ' || *s->p == '\t' || *s->p == '\r')) ++s->p;
}

static inline int word_3df(Text3df *s, const char *word)
{
    spaces_3df(s);
    const uint8_t *p = s->p;
    while (*word) {
        if (p == s->end) return 0;
        unsigned c = *p++;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != (unsigned char)*word++) return 0;
    }
    s->p = p;
    return 1;
}

static inline int log_3df(Text3df *s)
{
    spaces_3df(s);
    unsigned n = 0;
    while (s->p < s->end && *s->p >= '0' && *s->p <= '9') {
        n = 10 * n + *s->p++ - '0';
        if (n > MAX_EDGE_3DF) return -1;
    }
    if (!n || (n & (n - 1))) return -1;
    int power = 0;
    while ((n >>= 1) != 0) ++power;
    return power;
}

// Read exactly four lines. Whitespace and NUL after the fourth newline
// are image data. The file can be larger than the header buffer.
static inline int inspect_3df(Image3df *image, const uint8_t *data, unsigned size, int glide3)
{
    if (!data || !size || size > MAX_3DF) return 0;
    Text3df s = {data, data + (size < HEADER_3DF ? size : HEADER_3DF)};
    if (!word_3df(&s, "3df") || !word_3df(&s, "v1.") ||
        s.p == s.end || *s.p < '0' || *s.p > '9') return 0;
    ++s.p;
    if (!word_3df(&s, "\n")) return 0;
    static const char *const formats[] = {
        [RGB332] = "rgb332", [YIQ422] = "yiq", [A8] = "a8", [I8] = "i8",
        [AI44] = "ai44", [PAL8] = "p8", [ARGB8332] = "argb8332",
        [AYIQ8422] = "ayiq8422", [RGB565] = "rgb565", [ARGB1555] = "argb1555",
        [ARGB4444] = "argb4444", [AI88] = "ai88", [AP88] = "ap88",
#ifdef RS_GLIDE3
        [ARGB8888] = "argb8888",
#endif
    };
    unsigned format = 0;
    while (format <= LAST_3DF && (!formats[format] || !word_3df(&s, formats[format]))) ++format;
    if (format > LAST_3DF || !word_3df(&s, "\n") || !word_3df(&s, "lod") || !word_3df(&s, "range:"))
        return 0;
    int small = log_3df(&s), large = log_3df(&s);
    if (small < 0 || large < small || !word_3df(&s, "\n") ||
        !word_3df(&s, "aspect") || !word_3df(&s, "ratio:")) return 0;
    int x = log_3df(&s), y = log_3df(&s);
    if (x < 0 || x > 3 || y < 0 || y > 3 || (x && y) || !word_3df(&s, "\n")) return 0;

    // Use the packed host offsets, not the rounded footprint in the TMU.
    Texture2 spec = {8 - small, 8 - large, 3 - (x - y), (int)format, 0};
    Layout l;
#ifdef RS_GLIDE3
    Texture2 h5 = {small, large, x - y, (int)format, 0};
    if (!glide3 && (large > 8 || format == ARGB8888)) return 0;
    if (!(glide3 ? mip_layout3(&l, &h5, 3) : mip_layout(&l, &spec, 3))) return 0;
#else
    if (!mip_layout(&l, &spec, 3)) return 0;
#endif
    const Mip *last = &l.level[l.count-1];
    unsigned bytes = last->input + last->row * last->height;
    unsigned offset = (unsigned)(s.p - data);
    unsigned table = format == PAL8 || format == AP88 ? 1024 :
                     format == YIQ422 || format == AYIQ8422 ? 80 : 0;
    if (offset + table + bytes > size) return 0;
    Header3df h = {l.level[0].width, l.level[0].height, glide3 ? small : spec.small,
                   glide3 ? large : spec.large, glide3 ? x - y : spec.aspect, (int)format};
    *image = (Image3df){h, offset, bytes};
    return 1;
}

static inline unsigned read16_3df(const uint8_t *p)
{
    return (p[0] << 8) | p[1];
}

static inline void ncc_3df(NccTable *out, const uint8_t *p)
{
    for (unsigned i = 0; i < 16; ++i) out->y[i] = p[2*i+1];
    for (unsigned i = 0; i < 4; ++i) {
        const uint8_t *y = &out->y[i*4];
        out->packed[i] = y[0] | (y[1] << 8) | (y[2] << 16) | ((uint32_t)y[3] << 24);
    }
    p += 32;
    for (unsigned i = 0; i < 8; ++i, p += 6) {
        int16_t *v = i < 4 ? out->i[i] : out->q[i-4];
        for (unsigned c = 0; c < 3; ++c) v[c] = read16_3df(p + 2*c) & 511;
        out->packed[i+4] = (v[0] << 18) | (v[1] << 9) | v[2];
    }
}

// Re-read and check the header at load time: the application allocated
// data from a previous query and the file may have changed since then.
static inline int decode_3df(Info3df *info, const uint8_t *data, unsigned size, int glide3)
{
    Image3df image;
    if (!info || !info->data || !inspect_3df(&image, data, size, glide3)) return 0;
    const Header3df *h = &info->header, *file = &image.header;
    if (h->width != file->width || h->height != file->height || h->format != file->format ||
        h->small != file->small || h->large != file->large || h->aspect != file->aspect ||
        info->bytes < image.bytes) return 0;

    const uint8_t *p = data + image.offset;
    if (h->format == PAL8 || h->format == AP88) {
        for (unsigned i = 0; i < 256; ++i, p += 4)
            info->table.palette[i] = (read16_3df(p) << 16) | read16_3df(p+2);
    } else if (h->format == YIQ422 || h->format == AYIQ8422) {
        ncc_3df(&info->table.ncc, p);
        p += 80;
    }
    // Big-endian files, little-endian guest. Allow unaligned pixels.
    uint8_t *dest = info->data;
    unsigned swap = color_bytes(h->format) - 1;
    for (unsigned i = 0; i < image.bytes; ++i) dest[i] = p[i ^ swap];
    return 1;
}
