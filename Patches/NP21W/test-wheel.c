/* Test the actual NP21/W patch functions with a synchronous sysport.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int16_t SINT16, SHORT, *PSHORT;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG;
typedef uint8_t UCHAR, *PUCHAR;
typedef int BOOLEAN, KIRQL;
typedef void VOID;
typedef struct { USHORT ButtonFlags, ButtonData; } MOUSE_INPUT_DATA, *PMOUSE_INPUT_DATA;
#define MOUSE_WHEEL 0x400u
#define WHEEL_DELTA 120
#define TRUE 1
#define FALSE 0
#define NP2_CMD_PORT 0x7ef

static int mousecaptureflg, np2userpause, px, py;
static struct { int mouse_nc, MOUSE_SW; } np2oscfg = {1, 0};
static int mousemng_getabspos(int *x, int *y)
{
    *x = px;
    *y = py;
    return !mousecaptureflg && np2oscfg.mouse_nc;
}
#include "host.inc"

static int g_IOSpinLock, sent, pos, corrupt, legacy;
static char result[10];
static void KeAcquireSpinLock(int *l, int *i)
{
    assert(!*l);
    *i = 2;
    *l = 1;
    sent = pos = 0;
}
static void KeReleaseSpinLock(int *l, int i)
{
    assert(*l && i == 2 && sent == 3 && pos && pos <= 10);
    *l = 0;
}
static void WRITE_PORT_UCHAR(PUCHAR p, UCHAR b)
{
    assert((uintptr_t)p == NP2_CMD_PORT && g_IOSpinLock);
    assert(sent < 3 && "mw1"[sent] == b);
    if (++sent == 3) {
        memset(result, 0, sizeof(result));
        if (!legacy) mousemng_wheelreply(result);
        if (corrupt) result[corrupt-1] ^= 1;
    }
}
static UCHAR READ_PORT_UCHAR(PUCHAR p)
{
    assert((uintptr_t)p == NP2_CMD_PORT && g_IOSpinLock && sent == 3 && pos < 10);
    return (UCHAR)result[pos++];
}
#include "guest.inc"

static void sample(int expected)
{
    SHORT delta;
    USHORT x, y;
    assert(NP2ReadWheel(&x, &y, &delta));
    assert(x == (px < 0 ? 0 : px > 65535 ? 65535 : px));
    assert(y == (py < 0 ? 0 : py > 65535 ? 65535 : py));
    assert(delta == expected && !mwWake && !g_IOSpinLock);
}
static void wake(int dx, int dy, int expected)
{
    SINT16 x = dx, y = dy;
    mousemng_wheelwake(&x, &y);
    assert(x == expected && y == dy);
}
int main(void)
{
    USHORT x, y;
    SHORT steps;
    legacy = 1;
    np2Wheel = NP2ReadWheel(NULL, NULL, NULL);
    assert(!np2Wheel && !mwReady);
    legacy = 0;
    /* No guest request, no artificial movement for an old driver. */
    mousemng_wheelevent(-120, 1);
    wake(0, 0, 0);
    mousecaptureflg = 1;
    assert(NP2ReadWheel(NULL, NULL, NULL) && !NP2ReadWheel(&x, &y, &steps));
    mousemng_wheelevent(120, 1);
    wake(0, 0, 0);
    mousecaptureflg = 0;
    mousemng_wheelevent(-120, 1);
    if (!mwReady || !mwWake) {
        fputs("First wheel detent lost after a relative-mode probe\n", stderr);
        return 1;
    }
    wake(0, 0, 1);
    sample(-1);
    mousemng_wheelreset();
    assert(!mwReady);
    mousemng_wheelevent(-120, 1);
    wake(0, 0, 0);
    sample(0);
    for (px = 0; px <= 65535; ++px) {
        int d = px % 63 - 31;
        py = 65535 - px;
        mousemng_wheelevent(d * 120, 1);
        wake(0, 0, !!d);
        wake(0, 0, 0);
        sample(d);
        sample(0);
    }
    px = -1;
    py = 65536;
    for (corrupt = 1; corrupt <= 10; ++corrupt)
        assert(!NP2ReadWheel(NULL, NULL, NULL));
    corrupt = 0;
    mousemng_wheelevent(60, 1);
    wake(0, 0, 0);
    sample(0);
    mousemng_wheelevent(180, 1);
    wake(4, -3, 4);
    sample(2);
    mousemng_wheelevent(-180, 1);
    sample(-1);
    mousemng_wheelevent(-60, 1);
    sample(-1);
    mousemng_wheelevent(32767, 1);
    sample(31);
    mousemng_wheelevent(-32768, 1);
    sample(-31);
    mousemng_wheelevent(240, 1);
    mousemng_wheelevent(-240, 1);
    wake(0, 0, 0);
    sample(0);
    mousemng_wheelevent(300, 1);
    mousemng_wheelevent(0, 0);
    mousemng_wheelevent(60, 1);
    sample(0);
    mousemng_wheelevent(120, 1);
    np2userpause = 1;
    wake(0, 0, 0);
    np2userpause = 0;
    sample(0);
    np2oscfg.MOUSE_SW = 1;
    mousemng_wheelevent(120, 1);
    np2oscfg.MOUSE_SW = 0;
    sample(0);
    mousemng_wheelevent(120, 1);
    np2oscfg.mouse_nc = 0;
    assert(!NP2ReadWheel(&x, &y, &steps) && mwReady && !mwWake && !mwDelta);
    np2oscfg.mouse_nc = 1;
    mousemng_wheelevent(120, 1);
    wake(0, 0, 1);
    sample(1);
    sample(0);
    MOUSE_INPUT_DATA m[3] = {{1, 3}, {2, 0}, {MOUSE_WHEEL, 120}};
    NP2ApplyWheel(m, 3, -2);
    assert(m[0].ButtonFlags == 1 && m[0].ButtonData == 3);
    assert(m[1].ButtonFlags == (MOUSE_WHEEL | 2) && (SHORT)m[1].ButtonData == -240);
    assert(m[2].ButtonFlags == MOUSE_WHEEL && m[2].ButtonData == 120);
    m[0].ButtonFlags |= MOUSE_HWHEEL;
    NP2ApplyWheel(m, 3, 1);
    assert(m[0].ButtonData == 3 && (SHORT)m[1].ButtonData == -240 && m[2].ButtonData == 120);
    assert(!g_IOSpinLock);
    puts("mw1: 65536 positions, sub-detents, limits, malformed replies, wakeups and buttons OK");
    return 0;
}
