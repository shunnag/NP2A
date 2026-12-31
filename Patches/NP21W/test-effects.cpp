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
#ifdef NPDISP_W2K_ENABLE_HOST_LINE
    // Beta 8 also accounts for empty/clipped lines. The actual host
    // returns immediately when there are no visible pixels.
    if (!n) return;
#endif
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
static void npdisp_w2k_traceStretchMode(UINT32) {}
static void npdisp_w2k_traceStretchReject(UINT32) {}
#ifdef NPDISP_W2K_ENABLE_HOST_EFFECTS
static void npdisp_w2k_notifyGdiDraw() { npdisp.updated = 1; }
struct NPDISP_W2K_PATTERN {};
static int npdisp_w2k_patternLoad(UINT32, NPDISP_W2K_PATTERN *) { return 0; }
static UINT32 npdisp_w2k_patternPixel(const NPDISP_W2K_PATTERN *, int, int, int, int) { abort(); }
#endif
#include "effects.inc"

#ifdef TRIAL_RS
static bool compare_scale, compare_gradients;
static unsigned changed, requests;
static UINT64 total;
extern "C" unsigned np21_trial(void *ctx, Reader page, UINT32 address, UINT32 *pixels, unsigned w, unsigned h)
{
    readMemory = page;
    context = ctx;
    npdisp = {(int)w, (int)h, 32, 1, 1, 0};
    npdispwin = {pixels, w * 4};
    // Give the unmodified implementation the same source, stride, packet
    // and clipping as the proposed fix. Only the latter reaches Windows.
    std::vector<UINT32> original;
    NPDISP_W2K_HOSTCALL_GDI_REQUEST q;
    UINT32 prior = 0;
    if ((compare_scale || compare_gradients) && page(ctx, address, &q, sizeof(q)) &&
        ((compare_scale && (q.operation == 2 || q.operation == 3)) ||
         (compare_gradients && q.operation == 8 && q.value[2] < 2))) {
        original.assign(pixels, pixels+w*h);
        npdispwin.pBits = original.data();
#ifdef NPDISP_W2K_ENABLE_HOST_EFFECTS
        if (compare_gradients) prior = before::npdisp_w2k_hostCallEffects(address, &q);
        else
#endif
            prior = before::npdisp_w2k_hostCallStretch(address, &q);
        npdispwin.pBits = pixels;
    }
    unsigned status = npdisp_w2k_hostCallGdi(address);
    if (!original.empty()) {
        if (prior != status) abort();
        if (prior == NPDISP_W2K_HOSTCALL_OK) {
            unsigned wrong = 0;
            for (size_t i = 0; i < original.size(); ++i) wrong += !!((original[i] ^ pixels[i]) & 0xffffff);
            total += wrong;
            changed += !!wrong;
            ++requests;
        }
    }
    context = nullptr;
    readMemory = nullptr;
    return status;
}
extern "C" void np21_trial_mark(unsigned n)
{
#ifdef NPDISP_W2K_ENABLE_HOST_EFFECTS
    if (n == 41 || n == 43 || n == 44) {
        if (n != 41) {
            printf("NP21/W gradient %s: accepted=%u changed=%u RGB differences=%llu\n",
                   n == 43 ? "checks" : "loop", requests, changed, (unsigned long long)total);
            if (!requests || (n == 43 && (!changed || !total))) abort();
        }
        compare_gradients = n != 44;
        total = requests = changed = 0;
    }
#endif
    if (n == 46 || n == 48 || n == 49) {
        if (n != 46) {
            printf("NP21/W scaling %s: accepted=%u changed=%u RGB differences=%llu\n",
                   n == 48 ? "checks" : "loop", requests, changed, (unsigned long long)total);
            if (!changed || !total || (n == 49 && requests != 128)) abort();
        }
        compare_scale = n != 49;
        total = requests = changed = 0;
        return;
    }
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
static UINT8 ram[163840];
static unsigned fault;
static int read(void *, UINT32 address, void *dst, UINT32 n)
{
    if (!address || address >= sizeof(ram) || n > sizeof(ram) - address ||
        (address <= fault && fault < address + n)) return 0;
    memcpy(dst, ram + address, n);
    return 1;
}

static void scaling()
{
    enum { W = 96, H = 55, PITCH = 100, INFO = 12000, IMAGE = 16384 };
    unsigned oldWrong = 0, fixedWrong = 0, pixels = 0;
    for (unsigned bytes = 1; bytes <= 4; ++bytes) {
        npdisp = {W, H, (int)bytes*8, 1, 1, 0};
        const unsigned stride = PITCH * bytes;
        // Padded, bottom-up 96x55 bitmap. The low byte alone also
        // distinguishes horizontal and vertical one-pixel shifts.
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            UINT32 p = 0x81370000 + (y<<8) + ((x+31*y)&255);
            memcpy(ram+IMAGE+(H-y-1)*stride+x*bytes, &p, bytes);
        }
        UINT32 surf[] = {0,0,0,0,W,H,H*stride,IMAGE,IMAGE+(H-1)*stride,0u-stride,1,bytes+2,0};
        memcpy(ram+INFO,surf,sizeof surf);
        NPDISP_W2K_HOSTCALL_GDI_REQUEST q = {};
        q.version = 0x10000;
        q.size = sizeof(q);
        q.command = 0x12;
        q.surfaceFlags = 9;
        q.arg[0] = q.arg[1] = INFO;
        q.arg[6] = 8000;
        q.arg[7] = 8016;
        q.value[0] = 3;
        q.value[1] = 0xcccc;
        q.clipType = 1;
        q.clipBounds = {3,2,93,51};
        const int cases[][4] = {{35,28,92,50}, {86,47,73,39}, {46,34,77,41}, {59,30,59,30}};
        for (const auto &s : cases) {
            int sw=s[0], sh=s[1], dw=s[2], dh=s[3];
            q.operation = sw < dw ? 2 : 3;
            int rect[] = {-4,-1,dw-4,dh-1,5,3,sw+5,sh+3};
            memcpy(ram+8000,rect,sizeof rect);
            memcpy(ram+4090,&q,sizeof q);
            std::vector<UINT8> prior(stride*H,0x86), current(prior);
            npdispwin = {prior.data(),stride};
            assert(before::npdisp_w2k_hostCallStretch(4090,&q) == 1);
            npdispwin.pBits = current.data();
            assert(npdisp_w2k_hostCallGdi(4090) == 1);
            for (int y = 0; y < H; ++y) for (int x = 0; x < PITCH; ++x) {
                // Direct geometric projection at the pixel centre.
                unsigned offset = y*stride+x*bytes;
                if (x < 3 || x >= 93 || y < 2 || y >= 51 || x >= dw-4 || y >= dh-1) {
                    for (unsigned k = 0; k < bytes; ++k) assert(current[offset+k] == 0x86);
                    continue;
                }
                int sx = 5+(int)((x+4.5)*sw/dw), sy = 3+(int)((y+1.5)*sh/dh);
                const UINT8 *ref = ram+IMAGE+(H-1-sy)*stride+sx*bytes;
                oldWrong += !!memcmp(prior.data()+offset,ref,bytes);
                fixedWrong += !!memcmp(current.data()+offset,ref,bytes);
                ++pixels;
            }
        }
    }
    printf("NP21/W COLORONCOLOR: %u pixels, 8/16/24/32 bpp, mismatches %u -> %u\n",
           pixels, oldWrong, fixedWrong);
    assert(oldWrong && !fixedWrong);
}

// Replay the single-rectangle 32-bpp COLORONCOLOR cases of RSINDEX.
// The first is a control. The guest also makes complex-region requests,
// which are outside this isolated test. Both scan directions use the
// guest's actual DIB bytes, including their repeated RGB values.
static void index32()
{
    enum { W = 237, H = 143, PITCH = W*4, INFO = 12000, IMAGE = 16384 };
    static_assert(IMAGE + PITCH*H <= sizeof ram, "index DIB");
    npdisp = {W, H, 32, 1, 1, 0};
    for (int y=0; y<H; ++y) for (int x=0; x<PITCH; ++x)
        ram[IMAGE+y*PITCH+x] = x%4 == 3 ? 0 : (UINT8)(x*61 + y*133 + x*y + 35);
    struct Sample {
        int dst[4], src[4];
        NPDISP_W2K_RECT clip;
        unsigned wrong;
    };
    const Sample cases[] = {
        {{3,4,222,129},  {5,1,111,43},  {0,0,W,H}, 0},
        {{1,2,229,114},  {1,7,229,84},  {0,0,W,H}, 9618},
        {{17,0,190,141}, {3,2,33,141},  {23,9,171,136}, 1500},
        {{0,0,161,87},   {9,3,218,123}, {0,0,W,H}, 12494}
    };
    unsigned oldWrong = 0, fixedWrong = 0;
    for (int bottom = 0; bottom < 2; ++bottom) {
        UINT32 first = IMAGE + (bottom ? (H-1)*PITCH : 0);
        int stride = bottom ? -PITCH : PITCH;
        UINT32 surf[] = {0,0,0,0,W,H,PITCH*H,IMAGE,first,(UINT32)stride,1,6,0};
        memcpy(ram+INFO, surf, sizeof surf);
        for (const auto &v : cases) {
            int dx=v.dst[0], dy=v.dst[1], dw=v.dst[2], dh=v.dst[3];
            int sx=v.src[0], sy=v.src[1], sw=v.src[2], sh=v.src[3];
            int rect[] = {dx,dy,dx+dw,dy+dh,sx,sy,sx+sw,sy+sh};
            memcpy(ram+8000, rect, sizeof rect);
            NPDISP_W2K_HOSTCALL_GDI_REQUEST q = {};
            q.version = 0x10000;
            q.size = sizeof q;
            q.command = 0x12;
            q.operation = 3;
            q.surfaceFlags = 9;
            q.arg[0] = q.arg[1] = INFO;
            q.arg[6] = 8000;
            q.arg[7] = 8016;
            q.value[0] = 3;
            q.value[1] = 0xcccc;
            q.clipType = 1;
            q.clipBounds = v.clip;
            memcpy(ram+4090, &q, sizeof q);
            std::vector<UINT32> prior(W*H, 0xffffff), current(prior);
            npdispwin = {prior.data(), PITCH};
            assert(before::npdisp_w2k_hostCallStretch(4090,&q) == 1);
            npdispwin.pBits = current.data();
            assert(npdisp_w2k_hostCallGdi(4090) == 1);
            unsigned changed = 0;
            for (int y=0; y<H; ++y) for (int x=0; x<W; ++x) {
                UINT32 expected = 0xffffff;
                if (x>=dx && x<dx+dw && y>=dy && y<dy+dh &&
                    x>=q.clipBounds.left && x<q.clipBounds.right &&
                    y>=q.clipBounds.top && y<q.clipBounds.bottom) {
                    int u = sx+(int)((x-dx+0.5)*sw/dw), t = sy+(int)((y-dy+0.5)*sh/dh);
                    memcpy(&expected, ram+(int)first+t*stride+u*4, 4);
                }
                changed += !!((expected^prior[y*W+x]) & 0xffffff);
                fixedWrong += !!((expected^current[y*W+x]) & 0xffffff);
            }
            assert(changed == v.wrong);
            oldWrong += changed;
        }
    }
    printf("NP21/W RSINDEX: 8 single-clip stages, mismatches %u -> %u\n", oldWrong, fixedWrong);
    assert(oldWrong == 47224 && !fixedWrong);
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
#ifdef NPDISP_W2K_ENABLE_HOST_EFFECTS
    assert(issue() == 3 && !charged); // upstream limits coordinates to +/-32768
    q.value[0] = q.value[2] = 0;
    assert(issue() == 1 && !charged && !npdisp.updated);
    q.value[0] = (UINT32)-W;
    q.value[2] = W;
#endif
    assert(issue() == 1 && charged == W && frame[W-1] == 0x672b75 && frame[W] == 0x57891d);
    q.value[3] = 1;
    assert(issue() == 3 && charged == W);
    q.operation = 8;
    q.value[0] = 2; q.value[1] = 1; q.value[2] = 1;
    q.arg[2] = 8190; q.arg[3] = 8300;
    q.arg[4] = 8400;
    NPDISP_W2K_RECT extent = {0,0,223,125};
    memcpy(ram+8400,&extent,sizeof extent);
    UINT32 v[] = {0, 0, 0x0700b900, 0xca00, 223, 125, 0xad000400, 0x6100};
    UINT32 pair[] = {0,1};
    memcpy(ram+8190,v,sizeof v);
    memcpy(ram+8300,pair,sizeof pair);
#ifdef NPDISP_W2K_ENABLE_HOST_EFFECTS
    assert(before::npdisp_w2k_hostCallEffects(4090, &q) == 1);
    assert((frame[STRIDE*25] & 255) == 181);
    charged = W;
    frame.assign(H*STRIDE, 0x57891d);
    npdispwin.pBits = frame.data();
#endif
    assert(issue() == 1 && (frame[STRIDE*25] & 255) == 180);
    assert(frame[STRIDE*25+223] == 0x57891d && charged == W+223*125);
    q.clipType = 2;
    q.clipRectCount = 1; // a missing rectangle in the variable-length request
    assert(issue() == 3);
    q.clipRectCount = 0;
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
    // Beta 8 preserves the unused high byte of the destination.
#ifdef NPDISP_W2K_ENABLE_HOST_EFFECTS
    constexpr UINT32 constant = 0x48581a, premul = 0x697127, copied = 0x7339261e;
#else
    constexpr UINT32 constant = 0x3948581a, premul = 0x73697127, copied = 0x39261e;
#endif
    assert(issue() == 1 && frame[STRIDE*8+1] == constant && frame[STRIDE*8+129] == 0x57891d);
    blend = 0x01ff0000;
    memcpy(ram+8500,&blend,4);
    frame[STRIDE*8+1] = 0x57891d;
    assert(issue() == 1 && frame[STRIDE*8+1] == premul);
    q.operation = 6;
    q.value[0] = 0x392617; q.value[1] = 0;
    assert(issue() == 1 && frame[STRIDE*8+1] == premul && frame[STRIDE+1] == copied);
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
#ifndef NPDISP_W2K_ENABLE_HOST_LINE
    assert(issue() == 3 && frame == old); // a line has no source surface
#endif
    q.surfaceFlags &= ~NPDISP_W2K_GDI_SRC_SCREEN;
    assert(issue() == 1);
    for (int i = 0; i < 19; ++i)
        assert(frame[i*(STRIDE+1)] == (i >= 3 && i < 8 ? 0x672b75u : old[i*(STRIDE+1)]));
#ifndef NPDISP_W2K_ENABLE_HOST_LINE
    npdispwin.stride = W*4-1;
    assert(issue() == 3);
    npdispwin.stride = STRIDE*4;
    npdisp.bpp = 16;
    assert(issue() == 3);
#endif
    puts("NP21/W GDI: clipped line, gradient, key, opacity, premultiplied pixels and late read failure OK");
    scaling();
    index32();
}
#endif
