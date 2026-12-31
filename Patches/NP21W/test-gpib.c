/* Test the upstream reset function with countable file I/O.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef char OEMCHAR;
typedef unsigned UINT;
typedef unsigned char UINT8;
typedef int FILEH;
typedef struct {
    unsigned char memsw[8], gpibirq, gpibmode, gpibaddr, gpibexio;
} NP2CFG;
static NP2CFG np2cfg;
static struct {
    int enable, irq, mode, gpibaddr, exiobase;
} gpib;
static unsigned char mem[0x100000];
static unsigned CPU_RAM_D000;
static unsigned probes, opens, reads, closes;
static int length;
#define FILEH_INVALID (-1)
#define MAX_PATH 260
#define NELEMENTS(a) (sizeof(a) / sizeof(a[0]))
#define OEMTEXT(x) x
#define _tcscpy strcpy
#define TRACEOUT(x) ((void)0)
#define CopyMemory memcpy
#if FIXED
static int unavailable;
#define _MALLOC(n, tag) (unavailable ? NULL : malloc(n))
#define _MFREE free
#endif

static void getbiospath(char *dst, const char *name, unsigned cap)
{
    assert(!strcmp(name, "gpib.rom") && cap > strlen(name));
    strcpy(dst, name);
}

static FILEH file_open_rb(const char *path)
{
    assert(!strcmp(path, "gpib.rom"));
    ++probes;
    if (length < 0) return FILEH_INVALID;
    ++opens;
    return 7;
}

static UINT file_read(FILEH file, void *dst, unsigned bytes)
{
    assert(file == 7 && opens > closes && bytes == 8192);
    assert((dst == mem + 0xd4000) == !FIXED);
    ++reads;
    unsigned n = (unsigned)length < bytes ? (unsigned)length : bytes;
    memset(dst, 0x57, n);
    return n;
}

static void file_close(FILEH file)
{
    assert(file == 7 && opens > closes);
    ++closes;
}

#include "reset.inc"

int main(void)
{
    unsigned leaked = 0, partial = 0;
    np2cfg = (NP2CFG){{0}, 5, 6, 7, 8};
    const int lengths[] = {-1, 0, 1, 8191, 8192, 8193};
    for (unsigned i = 0; i < NELEMENTS(lengths); ++i) {
        length = lengths[i];
        for (int enabled = 1; enabled >= 0; --enabled) {
            np2cfg.memsw[3] = enabled ? 0x20 : 0xdf;
            probes = opens = reads = closes = 0;
            for (int j = 0; j < 32; ++j) {
                CPU_RAM_D000 = 0xffff;
                memset(mem + 0xd3fff, 0xad, 8194);
                gpibio_reset(&np2cfg);
                assert(gpib.enable == (enabled && length >= 8192));
                assert(mem[0xd3fff] == 0xad && mem[0xd6000] == 0xad);
                assert(CPU_RAM_D000 == (gpib.enable ? 0xffcf : 0xffff));
                if (!gpib.enable && mem[0xd4000] != 0xad) ++partial;
                for (unsigned k = 0; k < 8192; ++k) {
                    int written = gpib.enable || (!FIXED && enabled && length > (int)k);
                    assert(mem[0xd4000+k] == (written ? 0x57 : 0xad));
                }
                if (gpib.enable) {
                    assert(gpib.irq == 5 && gpib.mode == 6 && gpib.gpibaddr == 7 && gpib.exiobase == 8);
                    assert(mem[0xd4000] == 0x57 && mem[0xd5fff] == 0x57);
                }
            }
            assert(probes == (enabled || !FIXED ? 32u : 0u));
            assert(opens == (length >= 0 ? probes : 0u));
            assert(reads == (enabled ? opens : 0u));
            assert(closes == (FIXED || gpib.enable ? opens : 0u));
            leaked += opens - closes;
        }
    }
    printf("%s: 384 resets, %u unmatched opens, %u partial images\n",
           FIXED ? "patched" : "original", leaked, partial);
    assert(partial == (FIXED ? 0u : 64u));
#if FIXED
    np2cfg.memsw[3] = 0x20;
    probes = opens = reads = closes = 0;
    CPU_RAM_D000 = 0xffff;
    length = 8192;
    unavailable = 1;
    memset(mem + 0xd4000, 0xad, 8192);
    gpibio_reset(&np2cfg);
    assert(!gpib.enable && probes == 1 && opens == 1 && closes == 1 && !reads);
    assert(CPU_RAM_D000 == 0xffff);
    for (unsigned k = 0; k < 8192; ++k) assert(mem[0xd4000+k] == 0xad);
#endif
    assert(leaked == (FIXED ? 0u : 256u));
    return 0;
}
