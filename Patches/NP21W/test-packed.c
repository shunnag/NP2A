/* Compile against the two extracted sets of Cirrus linear write functions.
 * No ROM, disk image or developer tools for the guest are required.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t uint32_t_, target_phys_addr_t;
enum { CIRRUS_ID_CLGD5446 = 1 };
typedef struct {
    unsigned cirrus_addr_mask, linear_mmio_mask, vram_offset, latch, plane_updated, device_id;
    uint8_t gr[32], sr[32], *vram_ptr, *cirrus_srcptr, *cirrus_srcptr_end;
} CirrusVGAState;
static uint32_t mask16[16];
static int cirrusvga_updated;

typedef struct {
    uint32_t vram[512], events[8][3], count, plane, update;
    uint8_t fifo[8], fg, position;
} Result;
static Result *sink;

static void event(unsigned code, unsigned a, unsigned v)
{
    unsigned n = sink->count++;
    assert(n < 8);
    sink->events[n][0] = code;
    sink->events[n][1] = a;
    sink->events[n][2] = v;
}
#ifdef TIMING
static void cpu_physical_memory_set_dirty(unsigned a) { (void)a; }
#else
static void cpu_physical_memory_set_dirty(unsigned a) { event(1, a, 0); }
#endif

static void cirrus_mmio_blt_write(CirrusVGAState *s, unsigned a, unsigned v)
{
    event(2, a, v);
    s->sr[0x17] ^= 0x40; /* A register write can affect the next lane. */
}
static void cirrus_bitblt_cputovideo_next(CirrusVGAState *s)
{
    event(3, (unsigned)(s->cirrus_srcptr - sink->fifo), 0);
}
static void cirrus_mem_writeb_mode4and5_8bpp(CirrusVGAState *s, unsigned m, unsigned a, unsigned v)
{
    (void)s;
    event(4 + m, a, v);
}
static void cirrus_mem_writeb_mode4and5_16bpp(CirrusVGAState *s, unsigned m, unsigned a, unsigned v)
{
    (void)s;
    event(8 + m, a, v);
}

#include "before.inc"
#include "after.inc"

typedef void (*Write)(void *, target_phys_addr_t, uint32_t_);
#ifndef TIMING
static void run(Write write, Result *out, unsigned flags, unsigned a, unsigned value)
{
    CirrusVGAState s = {0};
    sink = out;
    memset(out, 0, sizeof(*out));
    memset(out->vram, 0x55, sizeof(out->vram));
    cirrusvga_updated = 0;
    s.vram_ptr = (uint8_t *)out->vram;
    s.vram_offset = 128;
    s.cirrus_addr_mask = (flags & 0x8000) ? 0x1fd : 0x1ff;
    s.linear_mmio_mask = (flags & 0x4000) ? 0x1f2 : 0x100;
    s.device_id = !!(flags & 0x2000);
    s.sr[4] = (flags >> 5) & 8;
    s.sr[0x17] = (flags & 0x200) ? 0x44 : 0x40;
    s.sr[2] = 15;
    s.gr[0x0b] = flags & 31;
    s.gr[5] = (flags >> 5) & 7;
    s.gr[8] = 0xff;
    s.latch = 0xbadcab1e;
    s.cirrus_srcptr = out->fifo;
    s.cirrus_srcptr_end = s.cirrus_srcptr + ((flags >> 10) & 7);
    write(&s, a, value);
    out->fg = s.sr[0x17];
    out->position = (uint8_t)(s.cirrus_srcptr - out->fifo);
    out->update = cirrusvga_updated;
    out->plane = s.plane_updated;
}
int main(void)
{
    static const unsigned addr[] = {0, 1, 2, 3, 0x20, 0xfc, 0xfe, 0xff, 0x100, 0x10c,
        0x1ee, 0x1f0, 0x1f4, 0x1fc, 0x1fd, 0x1fe, 0x1ff, 0xf0000010, 0xfffffffc, 0xffffffff};
    for (unsigned j = 0; j < 16; j++)
        for (unsigned i = 0; i < 4; i++)
            if (j & (1u << i)) mask16[j] |= 255u << (i * 8);
    unsigned tested = 0;
    for (unsigned flags = 0; flags < 65536; flags++) {
        for (unsigned i = 0; i < sizeof(addr) / sizeof(addr[0]); i++) {
            Result old, now;
            unsigned value = addr[i] == 0x10c ? 0 : 0x098abcd0u ^ (flags * 0x10001u);
            run(original_writel, &old, flags, addr[i], value);
            run(cirrus_linear_writel, &now, flags, addr[i], value);
            assert(!memcmp(&old, &now, sizeof(old)));
            run(original_writew, &old, flags, addr[i], value);
            run(cirrus_linear_writew, &now, flags, addr[i], value);
            assert(!memcmp(&old, &now, sizeof(old)));
            tested += 2;
        }
    }
    printf("Cirrus: %u word and dword stores match byte writes including callback order\n", tested);
    return 0;
}
#else
/* The upstream dirty callback is empty. Measure 256 transfers of a
   320 x 192 rectangle at a 1600-byte pitch with MMIO enabled. */
#include <time.h>
static uint8_t old[0x400000], current[0x400000];

__attribute__((noinline))
static double elapsed(Write fn, uint8_t *pixels, unsigned width, unsigned extra)
{
    CirrusVGAState s = {0};
    struct timespec t1, t2;
    memset(pixels, 0x12, sizeof(old));
    s.vram_ptr = pixels;
    s.cirrus_addr_mask = 0x3fffff;
    s.linear_mmio_mask = 0x3fff00;
    s.gr[0xb] = 0x24;
    s.sr[4] = 8;
    s.sr[0x17] = 0x44;
    cirrusvga_updated = 0;
    clock_gettime(CLOCK_MONOTONIC, &t1);
    for (unsigned frame = 0; frame < 256; frame++) {
        for (unsigned y = 0; y < 192; y++) {
            for (unsigned x = 0; x < 640; x += width) {
                unsigned a = 0xf0000000u + (16 + y) * 1600 + 32 + x + extra;
                fn(&s, a, ((x ^ y) * 0x2a2a2au) ^ (0x01010101u * frame));
            }
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t2);
    assert(cirrusvga_updated);
    return (t2.tv_sec - t1.tv_sec) * 1e3 + (t2.tv_nsec - t1.tv_nsec) * 1e-6;
}

int main(void)
{
    for (unsigned w = 2; w <= 4; w += 2) {
        Write before = w == 4 ? original_writel : original_writew;
        Write after = w == 4 ? cirrus_linear_writel : cirrus_linear_writew;
        for (unsigned off = 0; off < 2; off++) {
            for (unsigned i = 0; i < 10; i++) {
                double a, b;
                if (i & 1) {
                    a = elapsed(before, old, w, off);
                    b = elapsed(after, current, w, off);
                } else {
                    b = elapsed(after, current, w, off);
                    a = elapsed(before, old, w, off);
                }
                assert(!memcmp(old, current, sizeof(old)));
                printf("%u %u %.6f %.6f\n", w, off, a, b);
            }
        }
    }
    return 0;
}
#endif
