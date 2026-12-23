// Stand-in for the host display and guest page reader only. The ABI,
// dispatch, source snapshots and rasterization come from the NP21/W ZIP
// plus the proposed patch. Copyright (c) 2026 shunnag. MIT licence.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using UINT8 = uint8_t;
using UINT16 = uint16_t;
using UINT32 = uint32_t;
using SINT32 = int32_t;
using UINT64 = uint64_t;
using SINT64 = int64_t;
#include "commands.inc"

static_assert(sizeof(NPDISP_W2K_HOSTCALL_GDI_REQUEST) == 156, "check guest ABI");
static struct { int width, height, bpp, w2kLfb, enabled, updated; } npdisp;
static struct { void *pBits; UINT32 stride; } npdispwin;
static UINT64 charged;
static unsigned accepted[9];
using Reader = int (*)(void *, UINT32, void *, UINT32);
static Reader readMemory;
static void *context;
static int npdisp_w2k_guestRead(UINT32 address, void *dst, UINT32 n)
{
    return readMemory(context, address, dst, n);
}
static int npdisp_w2k_guestReadStrided(UINT32 address, SINT32 stride, void *dst, UINT32 pitch,
                                      UINT32 bytes, UINT32 rows)
{
    for (UINT32 i = 0; i < rows; ++i) {
        SINT64 p = address + (SINT64)stride * i;
        if (p < 0 || p > UINT32_MAX ||
            !npdisp_w2k_guestRead((UINT32)p, (UINT8 *)dst + pitch*i, bytes)) return 0;
    }
    return 1;
}
static void npdisp_setDirty(int x, int y, int r, int b)
{
    if (x < 0 || y < 0 || r > npdisp.width || b > npdisp.height || r <= x || b <= y) abort();
}
static void npdisp_w2k_chargePixels(UINT64 n)
{
    if (!n || n > (UINT64)npdisp.width * npdisp.height) abort();
    charged += n;
}
static void npdisp_w2k_traceGdi(UINT32 op, UINT32 status)
{
    if (status == NPDISP_W2K_HOSTCALL_OK && op < 9) ++accepted[op];
}
static UINT32 npdisp_w2k_hostCallText(UINT32, const NPDISP_W2K_HOSTCALL_GDI_REQUEST *)
{
    return NPDISP_W2K_HOSTCALL_UNSUPPORTED;
}
static UINT32 npdisp_w2k_hostCallStretch(UINT32, const NPDISP_W2K_HOSTCALL_GDI_REQUEST *)
{
    return NPDISP_W2K_HOSTCALL_UNSUPPORTED;
}
#include "effects.inc"

#ifdef TRIAL_RS
extern "C" unsigned np21_trial(void *ctx, Reader page, UINT32 address, UINT32 *pixels, unsigned w, unsigned h)
{
    readMemory = page;
    context = ctx;
    npdisp = {(int)w, (int)h, 32, 1, 1, 0};
    npdispwin = {pixels, w * 4};
    unsigned status = npdisp_w2k_hostCallGdi(address);
    context = nullptr;
    readMemory = nullptr;
    return status;
}
extern "C" void np21_trial_mark(unsigned n)
{
    if (n == 41) memset(accepted, 0, sizeof(accepted));
    if (n != 43 && n != 44) return;
    printf("NP21/W GDI %s lines=%u key=%u alpha=%u gradient=%u\n",
           n == 43 ? "reference" : "timed", accepted[4], accepted[6], accepted[7], accepted[8]);
    fflush(stdout);
    if (n == 43) {
        if (accepted[4] < 8) abort();
        memset(accepted, 0, sizeof(accepted));
    } else if (accepted[6] < 26 || accepted[7] < 50 || accepted[8] < 52) abort();
}
#else
static UINT8 ram[65536];
static unsigned fault;
static int read(void *, UINT32 address, void *dst, UINT32 n)
{
    if (!address || address >= sizeof(ram) || n > sizeof(ram) - address ||
        (address <= fault && fault < address + n)) return 0;
    memcpy(dst, ram + address, n);
    return 1;
}

int main()
{
    enum { W = 240, H = 130, STRIDE = 247, INFO = 12000, IMAGE = 16384 };
    std::vector<UINT32> frame(H*STRIDE, 0x57891d);
    npdisp = {W, H, 32, 1, 1, 0};
    npdispwin = {frame.data(), STRIDE * 4};
    readMemory = read;
    NPDISP_W2K_HOSTCALL_GDI_REQUEST q = {};
    q.version = 0x10000;
    q.size = sizeof(q);
    q.command = 0x12;
    q.surfaceFlags = 9;
    q.arg[0] = q.arg[1] = INFO;
    auto issue = [&]() {
        memcpy(ram + 4090, &q, sizeof(q));
        return npdisp_w2k_hostCallGdi(4090);
    };
    q.operation = 4;
    q.value[0] = UINT32_C(0x80000000);
    q.value[2] = INT32_MAX;
    q.value[4] = 0x0d0d;
    q.value[5] = 0x672b75;
    assert(issue() == 1 && charged == W && frame[W-1] == 0x672b75 && frame[W] == 0x57891d);
    q.value[3] = 1;
    assert(issue() == 3 && charged == W);
    q.operation = 8;
    q.value[0] = 2; q.value[1] = 1; q.value[2] = 1;
    q.arg[2] = 8190; q.arg[3] = 8300;
    UINT32 v[] = {0, 0, 0x0700b900, 0xca00, 223, 125, 0xad000400, 0x6100};
    UINT32 pair[] = {0,1};
    memcpy(ram+8190,v,sizeof v);
    memcpy(ram+8300,pair,sizeof pair);
    assert(issue() == 1 && (frame[STRIDE*25] & 255) == 180);
    assert(frame[STRIDE*25+223] == 0x57891d && charged == W+223*125);
    q.clipType = 2;
    assert(issue() == 3);
    q.clipType = 0;
    q.operation = 7;
    q.arg[4] = 8400; q.arg[5] = 8500;
    NPDISP_W2K_RECT src = {0,0,128,8}, dst = {1,1,129,9};
    memcpy(ram+8300,&dst,sizeof dst);
    memcpy(ram+8400,&src,sizeof src);
    UINT32 surf[] = {0,0,0,0,128,8,4096,IMAGE,IMAGE+3584,(UINT32)-512,1,6,0};
    memcpy(ram+INFO,surf,sizeof surf);
    for (int i = 0; i < 1024; ++i) {
        UINT32 p = 0x73392617 + (i / 128);
        memcpy(ram+IMAGE+i*4,&p,4);
    }
    UINT32 blend = 0x007f0000;
    memcpy(ram+8500,&blend,4);
    frame.assign(STRIDE*H, 0x57891d);
    npdispwin.pBits = frame.data();
    fault = IMAGE;
    auto old = frame;
    npdisp.updated = 0;
    assert(issue() == 3 && !npdisp.updated && frame == old);
    fault = 0;
    assert(issue() == 1 && frame[STRIDE*8+1] == 0x3948581a && frame[STRIDE*8+129] == 0x57891d);
    blend = 0x01ff0000;
    memcpy(ram+8500,&blend,4);
    frame[STRIDE*8+1] = 0x57891d;
    assert(issue() == 1 && frame[STRIDE*8+1] == 0x73697127);
    q.operation = 6;
    q.value[0] = 0x392617; q.value[1] = 0;
    assert(issue() == 1 && frame[STRIDE*8+1] == 0x73697127 && frame[STRIDE+1] == 0x39261e);
    // Screen-to-screen copy overlapping in both axes with a clipped target.
    q.surfaceFlags |= NPDISP_W2K_GDI_SRC_SCREEN;
    q.clipType = 1;
    q.clipBounds = {3,2,42,8};
    q.value[0] = 4;
    for (unsigned i = 0; i < frame.size(); ++i) frame[i] = i;
    old = frame;
    assert(issue() == 1);
    for (unsigned i = 0; i < frame.size(); ++i) {
        unsigned x = i%STRIDE, y = i/STRIDE;
        bool inside = x >= 3 && x < 42 && y >= 2 && y < 8;
        assert(frame[i] == old[inside ? i-STRIDE-1 : i]);
    }
    old = frame;
    src.left = INT32_MIN;
    src.right = INT32_MIN+128;
    memcpy(ram+8400,&src,sizeof src);
    assert(issue() == 3 && frame == old);
    q.operation = 7;
    blend = 0x01800000; // unsupported per-pixel + constant opacity
    memcpy(ram+8500,&blend,4);
    assert(issue() == 3 && frame == old);
    q.operation = 4;
    q.value[0] = q.value[1] = 18;
    q.value[2] = q.value[3] = 0;
    assert(issue() == 3 && frame == old); // a line has no source surface
    q.surfaceFlags &= ~NPDISP_W2K_GDI_SRC_SCREEN;
    assert(issue() == 1);
    for (int i = 0; i < 19; ++i)
        assert(frame[i*(STRIDE+1)] == (i >= 3 && i < 8 ? 0x672b75u : old[i*(STRIDE+1)]));
    npdispwin.stride = W*4-1;
    assert(issue() == 3);
    npdispwin.stride = STRIDE*4;
    npdisp.bpp = 16;
    assert(issue() == 3);
    puts("NP21/W GDI: clipped line, gradient, key, opacity, premultiplied pixels and late read failure OK");
}
#endif
