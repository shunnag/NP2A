/* Compare CGROM data with pristine NP2kai. Generate both faces in memory,
 * without a system font, a user font, or any previously generated bitmap.
 * NP2A | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <compiler.h>
#include <assert.h>
#include <fontmng.h>
#include <font/font.h>
#include <font/fontdata.h>
#include <font/fontdata.res>
#include <font/fontmake.h>

UINT8 mem[FONTMEMORYSIZE] = {0};
unsigned files, fail_alloc;
static unsigned live;
static UINT8 before[FONTMEMORYSIZE], reference[FONTMEMORYSIZE];

void upstream_make(const char *, const char *);
void legacy_make(const char *, const char *);
UINT8 upstream_read(const char *, UINT8);
UINT8 legacy_read(const char *, UINT8);

/* The seed varies with both bytes of each Shift-JIS code. */
static struct { _FNTDAT header; unsigned char bits[256]; } glyph;
static unsigned face;

void *fontmng_create(int size, UINT type, const char *name)
{
    assert(!live && size == 16 && type == 0);
    if (name[0] == '-') return NULL;
    face = (unsigned char)name[0];
    live++;
    return &glyph;
}

void fontmng_destroy(void *f)
{
    assert(f == &glyph && live == 1);
    live--;
}

FNTDAT fontmng_get(void *f, const char *text)
{
    assert(f == &glyph && live == 1);
    const UINT8 *code = (const UINT8 *)text;
    unsigned seed = (face << 16) | (code[0] << 8) | code[1];
    int width = code[1] ? 16 : 8;
    glyph.header = (_FNTDAT){width,16,width};
    for (int i = 0; i < width * 16; ++i) {
        seed = seed * 1664525u + 1013904223u;
        glyph.bits[i] = (seed >> 31) ? 255 : 0;
    }
    return &glyph.header;
}

static void same_file(const char *name)
{
    FILE *a = fopen("source.bmp","rb"), *b = fopen(name,"rb");
    assert(a && b);
    unsigned n = 0;
    for (;;) {
        int x = getc(a), y = getc(b);
        assert(x == y);
        if (x == EOF) break;
        n++;
    }
    assert(feof(a) && feof(b) && n == 62 + 2048*256);
    assert(!fclose(a) && !fclose(b));
}

static void preserved(unsigned mask)
{
    /* This check is independent of the original file reader. The two
     * gaiji rows are not part of either standard or extended kanji. */
    for (unsigned i = 0; i < sizeof mem; ++i) {
        unsigned bank = 0;
        if (i >= 0x80000 && i < 0x81000)
            bank = i < 0x80800 ? FONT_ANK16a : FONT_ANK16b;
        else if (i >= 0x1000 && i < 0x80000) {
            unsigned row = (i >> 4) & 0x7f;
            if (row >= 1 && row < 0x30) bank = FONT_KNJ1;
            if (row >= 0x30 && row < 0x56) bank = FONT_KNJ2;
            if (row >= 0x58 && row < 0x60) bank = FONT_KNJ3;
        }
        if (!(bank & mask)) assert(mem[i] == before[i]);
    }
}

int main(void)
{
    unsigned cases = 0;
    UINT8 sample[16];
    for (int n = 0; n < 2; ++n) {
        const char *name = n ? "B" : "A";
        upstream_make("source.bmp",name);
        legacy_make("legacy.bmp",name);
        makepc98bmp("opt-in.bmp",name);
        assert(!live);
        same_file("legacy.bmp");
        same_file("opt-in.bmp");
        for (unsigned mask = 0; mask <= FONTLOAD_ALL; ++mask) {
            for (unsigned i = 0; i < sizeof before; ++i)
                before[i] = (UINT8)(i * 37 + (i >> 12) + mask);
            memcpy(mem,before,sizeof mem);
            UINT8 left = upstream_read("source.bmp",mask);
            assert(left == (mask & ~FONTLOAD_16));
            memcpy(reference,mem,sizeof mem);
            memcpy(mem,before,sizeof mem);
            assert(legacy_read("legacy.bmp",mask) == left && !memcmp(mem,reference,sizeof mem));
            memcpy(mem,before,sizeof mem);
            assert(fontpc98_read("opt-in.bmp",mask) == left && !memcmp(mem,reference,sizeof mem));
            memcpy(mem,before,sizeof mem);
            files = 0;
            assert(fontmake_memory(mask,name) == left);
            assert(!files && !live && !memcmp(mem,reference,sizeof mem));
            preserved(mask);
            cases++;
        }
        const UINT8 *a = mem + 0x80000 + 'A'*16;
        if (!n) memcpy(sample,a,sizeof sample);
        else assert(memcmp(sample,a,sizeof sample));
    }
    memcpy(mem,before,sizeof mem);
    assert(fontmake_memory(FONTLOAD_ALL,"-") == FONTLOAD_ALL);
    assert(!files && !live && !memcmp(mem,before,sizeof mem));
    fail_alloc = 1;
    assert(fontmake_memory(FONTLOAD_ALL,"A") == FONTLOAD_ALL);
    assert(!files && !live && !memcmp(mem,before,sizeof mem));
    printf("Font transfer: %u masks and faces, %zu bytes per CGROM, file and memory match, gaiji preserved\n",
           cases,sizeof mem);
    return 0;
}
