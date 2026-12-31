/* Load each fixed-size image into a guarded memory window.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char UINT8;
typedef unsigned UINT;
typedef int FILEH, BRESULT;
typedef char OEMCHAR;
#define FILEH_INVALID (-1)
#define SUCCESS 0
#define FAILURE 1
#define FALSE 0
#define IDETC_BIOS 1
#define MAX_PATH 260
#define NELEMENTS(v) (sizeof(v) / sizeof((v)[0]))
#define OEMTEXT(x) x
#define _tcscpy strcpy
#define TRACEOUT(x) ((void)0)
#define CopyMemory memcpy
#define file_cpyname(d, s, n) strcpy(d, s)
#define file_catname(d, s, n) strcat(d, s)
#define getbiospath(d, s, n) strcpy(d, s)

static struct { int usebios; } np2cfg = {1};
static struct { unsigned bios; char biosname[16]; } ideio;
static struct { unsigned address; char name[24]; } soundrom;
static const char str_biosrom[] = "bios.rom", file_sound[] = "sound", file_extrom[] = ".rom";
static unsigned CPU_RAM_D000;
static UINT8 mem[0x100000 + 1];
static int length, fail_alloc;
static const char *expected;
static unsigned bytes, base, probes, opened, reads, closes, allocs, frees;
#include "cbus/idebios.res"

#if FIXED
static void *scratch(size_t n)
{
    assert(n == bytes && !allocs);
    ++allocs;
    return fail_alloc ? NULL : malloc(n);
}
static void release(void *p)
{
    assert(p && !frees);
    ++frees;
    free(p);
}
#define _MALLOC(n, label) scratch(n)
#define _MFREE release
#endif

static FILEH file_open_rb(const char *name)
{
    assert(!strcmp(name, expected) && !probes);
    ++probes;
    if (length < 0) return FILEH_INVALID;
    ++opened;
    return 7;
}
static UINT file_read(FILEH file, void *dst, unsigned n)
{
    assert(file == 7 && opened && !closes && n == bytes);
    assert((dst == mem + base) == !FIXED);
    ++reads;
    if (n > (unsigned)length) n = (unsigned)length;
    memset(dst, 0x57, n);
    return n;
}
static void file_close(FILEH file)
{
    assert(file == 7 && opened && !closes);
    ++closes;
}

static int system_image(void)
{
    int biosrom;
    char path[MAX_PATH];
    FILEH fh;
#include "system.inc"
    return biosrom;
}
static int ide_image(void)
{
    FILEH fh = file_open_rb(expected);
    unsigned biosaddr = base;
    const char *tmpbiosname = expected;
    memset(&ideio, 0, sizeof ideio);
#include "ide.inc"
    if (ideio.bios) assert(!strcmp(ideio.biosname, expected));
    return ideio.bios == IDETC_BIOS;
}
#include "sound.inc"
static int sound_image(void)
{
    memset(&soundrom, 0, sizeof soundrom);
    if (loadsoundrom(base, "86") != SUCCESS) return 0;
    assert(soundrom.address == base && !strcmp(soundrom.name, expected));
    return 1;
}

static void check(const char *name, unsigned start, unsigned size, unsigned mask, int (*load)(void))
{
    const int lengths[] = {-1, 0, 1, (int)size/2, (int)size-1, (int)size, (int)size+1};
    unsigned corrupt = 0, count = 0;
    expected = name;
    base = start;
    bytes = size;
    for (fail_alloc = 0; fail_alloc <= FIXED; ++fail_alloc) {
        for (unsigned i = 0; i < NELEMENTS(lengths); ++i) {
            length = lengths[i];
            probes = opened = reads = closes = allocs = frees = 0;
            CPU_RAM_D000 = 0xffff;
            memset(mem + base - 1, 0xad, size + 2);
            int complete = !fail_alloc && length >= (int)size;
            int ok = load();
            assert(ok == complete);
            assert(probes == 1 && opened == (length >= 0) && closes == opened);
            assert(reads == (!fail_alloc && opened));
            assert(allocs == (FIXED && opened) && frees == (FIXED && reads));
            assert(mem[base - 1] == 0xad && mem[base + size] == 0xad);
            assert(CPU_RAM_D000 == (complete ? (0xffff & ~mask) : 0xffff));
            unsigned changed = 0;
            for (unsigned j = 0; j < size; ++j) {
                int stub = !complete && load == ide_image && j < sizeof idebios;
                UINT8 want = complete ? 0x57 : stub ? idebios[j] : 0xad;
                if (mem[base + j] != want) {
                    assert(!FIXED && !complete && !stub && length > (int)j && mem[base + j] == 0x57);
                    ++changed;
                }
            }
            corrupt += changed != 0;
            ++count;
        }
    }
    assert(corrupt == (FIXED ? 0u : load == ide_image ? 2u : 3u));
    printf("%s %s at %05x: %u cases, %u windows contain a partial image\n",
           FIXED ? "patched" : "original", name, start, count, corrupt);
}

int main(void)
{
    assert(sizeof idebios > 1 && sizeof idebios < 0x1000);
    check("bios.rom", 0xe8000, 0x18000, 0, system_image);
    check("ide.rom", 0xd8000, 0x2000, 0x300, ide_image);
    check("sound86.rom", 0xd0000, 0x4000, 0x0f, sound_image);
    check("sound86.rom", 0xd4000, 0x4000, 0xf0, sound_image);
    return 0;
}
