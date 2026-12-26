/* Measure XPDM texture binding on the RS CPU with no Windows binaries.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdint.h>
#include <stddef.h>
typedef uint32_t DWORD, ULONG;
typedef uintptr_t ULONG_PTR;
typedef uint8_t UCHAR, BYTE;
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } GUID;
typedef int BOOL;
enum { TRUE = 1, FALSE = 0, XRES = 1024, YRES = 768, STRIDE = 4096, FB_SIZE = STRIDE * YRES };
#define RS_XPDM_DX8 1
#define RS_XPDM_TL 1
// Angle brackets select the tree under test even when using --baseline.
#include <channel.h>
static unsigned draws, signature;
static void xpdm_report(unsigned code, unsigned data) { signature ^= data + code; }
#include <dp2.h>

// Stand in for the FIFO. Require the compiler to materialize every packet,
// including fields we don't read to verify the workload.
static __attribute__((noinline)) BOOL send8(Frame *f, unsigned op)
{
    __asm__ volatile("" : : "r"(f) : "memory");
    const RS8Image *a = &f->packet.image, *b = &f->second.layer.image, *c = &f->third.layer.image;
    if (a->levels != 8 || (op != RS8_DRAW && b->levels != 8) ||
        (op == RS8_TRIPLE && c->levels != 8)) return FALSE;
    signature = signature * 31 + op + a->offset[0] + a->offset[7] + f->packet.count;
    if (op != RS8_DRAW) signature += b->offset[0] + b->pitch[7];
    if (op == RS8_TRIPLE) signature += c->offset[0] + c->offset[7];
    ++draws;
    return TRUE;
}

static void bind_image(Frame *f, DWORD h, DWORD base)
{
#if INDEXED_IMAGES
    RS8Image *im = &f->images[h]; // TL 0.5.7
#else
    RS8Image *im = replace8(f, h);
#endif
    im->width = im->height = 128;
    im->format = RS8_8888;
    im->levels = 8;
    for (unsigned i = 0; i < 8; ++i) {
        im->pitch[i] = 512 >> i;
        im->offset[i] = base;
        base += (128 >> i) * im->pitch[i];
    }
}

__attribute__((section(".entry"), noreturn, force_align_arg_pointer)) void start(void)
{
    volatile unsigned *header = (void *)0x20000, *mail = (void *)0x26000;
    Frame *f = (Frame *)0x140000;
    _Static_assert(sizeof(*f) <= 0x200000, "driver context exceeds test RAM");
    BYTE *d = (void *)f;
    for (unsigned i = 0; i < sizeof(*f); ++i) d[i] = 0;
    f->fill = 3;
    f->packet.style.stage.color = f->second.layer.stage.color = f->third.layer.stage.color = 4;
    for (unsigned i = 1; i <= 16; ++i) bind_image(f, i, FB_SIZE + i * 131072);
    draws = 0;
    signature = 1;
    Vertices v = {(void *)0x40000, 3 * 44, 44, .type = 0x344};
    unsigned layers = header[2], shift = header[3];
    mail[0] = 0x52530001;
    unsigned ticks = __builtin_readcyclecounter();
    for (unsigned i = 0; i < 100000; ++i) {
        // Occasionally relocate the currently bound texture. Index 1
        // remains selected across the move in the repeated-use tests.
        if ((i & 4095) == 1) bind_image(f, 1, FB_SIZE + (i & 4096));
        unsigned k = i >> shift;
        f->tex = (k & 15) + 1;
        f->tex1 = layers >= 2 ? (13 * k & 15) + 1 : 0;
        f->tex2 = layers >= 3 ? (7 * k & 15) + 1 : 0;
        if (!submit8(f, &v, 1, RS8_SINGLE, 0, 0, 0)) break;
    }
    mail[4] = (unsigned)__builtin_readcyclecounter() - ticks;
    mail[1] = signature;
    mail[5] = draws;
    mail[6] = layers;
    mail[7] = shift;
    volatile unsigned short *vram = (void *)0xa0284;
    BOOL ok = draws == 100000 && signature == header[1];
    vram[0] = ok ? 'O' : 'X';
    vram[1] = ok ? 'K' : 'X';
    mail[0] = 0x52530002;
    mail[2] = 0x9821;
    for (;;) __asm__ volatile("hlt");
}
