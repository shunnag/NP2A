/* Compile the actual NT5 entry point against two recording back ends.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define APIENTRY
typedef int BOOL, SURFOBJ, CLIPOBJ, XLATEOBJ, BRUSHOBJ, RECTL, POINTL;
typedef uint32_t ROP4;
enum { TRUE = 1, FALSE = 0 };
static SURFOBJ dst, src, mask;
static CLIPOBJ clip;
static XLATEOBJ xlate;
static BRUSHOBJ brush;
static RECTL rect;
static POINTL origin, stencil, pattern;
static unsigned op, calls, punts;
static BOOL accept, masked;

static BOOL depends(unsigned bit)
{
    for (unsigned i = 0; i < 8; ++i)
        if (((op >> i) & 1) != ((op >> (i ^ bit)) & 1)) return TRUE;
    return FALSE;
}

static BOOL forward(SURFOBJ *d, SURFOBJ *s, CLIPOBJ *c, XLATEOBJ *x,
                    RECTL *r, POINTL *p, BRUSHOBJ *b, POINTL *base, ROP4 code)
{
    ++calls;
    assert(calls == 1 && !punts && d == &dst && c == &clip && r == &rect && code == op);
    assert(s == (depends(2) ? &src : NULL));
    assert(x == (depends(2) ? &xlate : NULL));
    assert(p == (depends(2) ? &origin : NULL));
    assert(b == (depends(4) ? &brush : NULL));
    assert(base == (depends(4) ? &pattern : NULL));
    return accept;
}

static BOOL EngBitBlt(SURFOBJ *d, SURFOBJ *s, SURFOBJ *m, CLIPOBJ *c, XLATEOBJ *x, RECTL *r,
                      POINTL *p, POINTL *a, BRUSHOBJ *b, POINTL *base, ROP4 code)
{
    ++punts;
    assert(punts == 1 && d == &dst && s == &src && m == (masked ? &mask : NULL));
    assert(c == &clip && x == &xlate && r == &rect && p == &origin && a == &stencil);
    assert(b == &brush && base == &pattern && code == op);
    return FALSE;
}

#include "../rop.h"

int main(void)
{
    for (op = 0; op <= 65535; ++op)
        for (masked = 0; masked < 2; ++masked)
            for (accept = 0; accept < 2; ++accept) {
                BOOL simple = !masked && op/256 == op%256;
                calls = punts = 0;
                BOOL ok = DrvBitBlt(&dst, &src, masked ? &mask : NULL, &clip, &xlate, &rect,
                                    &origin, &stencil, &brush, &pattern, op);
                assert(ok == (simple && accept) && calls == (unsigned)simple && punts == (unsigned)!ok);
            }
    puts("NT5 BitBlt: all 65536 ROP4 values, explicit masks, operand selection and GDI retry OK");
}
