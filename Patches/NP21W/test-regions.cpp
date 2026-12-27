// Build upstream's original and patched BitBlt bodies with matching host services.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef uint64_t UINT64;
typedef int32_t SINT32;
typedef int64_t SINT64;

#include "records.inc"
typedef NPDISP_W2K_RECT Rect;
typedef NPDISP_W2K_HOSTCALL_BITBLT_REQUEST Request;
static_assert(sizeof(Rect) == 16 && sizeof(Request) == 100, "request layout");
static struct { int width, height, bpp, w2kLfb, enabled, updated; } npdisp;
static struct { void *pBits; UINT32 stride; } npdispwin;
static void *guest;
typedef int (*Reader)(void *, UINT32, void *, UINT32);
static Reader read_guest;
static int npdisp_w2k_guestRead(UINT32 a, void *p, UINT32 n)
{
    return read_guest(guest, a, p, n);
}
static int npdisp_w2k_guestReadStrided(UINT32 a, int pitch, UINT8 *p, unsigned step, UINT32 n, UINT32 h)
{
    for (UINT32 y = 0; y < h; ++y)
        if (!npdisp_w2k_guestRead(a + pitch * y, p + y*step, n)) return 0;
    return 1;
}
static int npdisp_w2k_checkLinearRows(UINT32 a, int pitch, UINT32 n, UINT32 h, int)
{
    std::vector<UINT8> row(n);
    for (UINT32 y = 0; y < h; ++y)
        if (!npdisp_w2k_guestRead(a + pitch * y, row.data(), n)) return 0;
    return 1;
}
struct NPDISP_W2K_PATTERN {};
static int npdisp_w2k_patternLoad(UINT32, NPDISP_W2K_PATTERN *) { return 0; }
static UINT32 npdisp_w2k_patternPixel(const NPDISP_W2K_PATTERN *, int, int, int, int) { abort(); }
static void npdisp_setDirty(int x, int y, int r, int b)
{
    if (x < 0 || y < 0 || r > npdisp.width || b > npdisp.height || r <= x || b <= y) abort();
}
static void npdisp_w2k_chargePixels(UINT64 n) { if (!n) abort(); }
static void npdisp_w2k_traceBitBltClass(UINT32, UINT64, UINT64, int) {}
static void npdisp_w2k_traceBitBltBatch(int, UINT64) {}
#ifdef NPDISP_W2K_BITBLT_DST_DDB
// This probe exercises screen-to-screen copies only.
static void npdisp_w2k_notifyGdiDraw() { npdisp.updated = 1; }
static void npdisp_w2k_traceDdbAttempt(UINT32) { abort(); }
static void npdisp_w2k_traceDdbDone(UINT32, UINT64) { abort(); }
#endif
#ifndef CPUCORE_IA32
#define CPUCORE_IA32 1
#endif
namespace original {
#include "old.inc"
}
namespace compact {
#include "compact.inc"
}

#ifdef TRIAL_RS
static std::vector<UINT32> expected, candidate;
static unsigned requests, packed, dense;
static size_t oldBytes, newBytes;
extern "C" int np21_regions(void *ctx, Reader reader, UINT32 addr, UINT32 *pixels, int w, int h)
{
    guest = ctx;
    read_guest = reader;
    npdisp = {w, h, 32, 1, 1, 0};
    expected.assign(pixels, pixels + w*h);
    candidate = expected;
    original::npdisp_w2k_bltScratch.clear();
    compact::npdisp_w2k_bltScratch.clear();
    npdispwin = {expected.data(), (UINT32)w*4};
    UINT32 a = original::npdisp_w2k_hostCallBitBlt(addr);
    npdispwin.pBits = candidate.data();
    UINT32 b = compact::npdisp_w2k_hostCallBitBlt(addr);
    if (a != b || expected != candidate) abort();
    const size_t total = original::npdisp_w2k_bltScratch.size();
    const size_t used = compact::npdisp_w2k_bltScratch.size();
    if (used > total || (total > 0 && used == 0)) abort();
    if (total > used) ++packed;
    else if (total) ++dense;
    oldBytes += total;
    newBytes += used;
    return a == NPDISP_W2K_HOSTCALL_OK;
}
extern "C" void np21_compare(const UINT32 *pixels, unsigned w, unsigned h)
{
    if (expected.size() != w*h || memcmp(pixels, expected.data(), 4*w*h)) abort();
    if (++requests == 128) {
        printf("NP21/W: %u full buffers, %u packed, %u dense, snapshot bytes %zu -> %zu\n",
               requests, packed, dense, oldBytes, newBytes);
        fflush(stdout);
        if (packed != 37 || dense != 37 || oldBytes != 6131988 || newBytes != 3792452) abort();
    }
}
#else
struct Memory {
    UINT32 pad;
    Request q;
    Rect clips[16], destination;
    int x, y;
    UINT32 brush[3];
};

static int read_memory(void *raw, UINT32 a, void *dst, UINT32 n)
{
    if (!a || (UINT64)a + n > sizeof(Memory)) return 0;
    memcpy(dst, (const UINT8 *)raw + a, n);
    return 1;
}

static void prepare(Memory &m, int w, int h, int depth, int dx, int dy, int edge)
{
    npdisp = {w, h, depth, 1, 1, 0};
    npdispwin.stride = (w * (depth / 8) + 15u) & ~15u;
    guest = &m;
    read_guest = read_memory;
    Request &q = m.q;
    q.version = NPDISP_W2K_HOSTCALL_VERSION;
    q.command = NPDISP_W2K_HOSTCALL_BITBLT;
    q.surfaceFlags = 11;
    q.dstSurfaceAddr = q.srcSurfaceAddr = 1;
    q.dstRectAddr = offsetof(Memory, destination);
    q.srcPointAddr = offsetof(Memory, x);
    q.brushObjAddr = offsetof(Memory, brush);
    m.brush[0] = 0xaa75f81c;
    q.clipType = NPDISP_W2K_CLIP_COMPLEX;
    q.clipRectCount = 4;
    q.size = sizeof(q) + 4*sizeof(Rect);
    m.destination = {dx, dy, w+dx, h+dy};
    int l = std::max(0,dx), r = std::min(w,w+dx);
    int t = std::max(0,dy), b = std::min(h,h+dy);
    int bx = std::min(edge, (r-l-1)/2);
    int by = std::min(edge, (b-t-1)/2);
    // Never visit these in a safe scan-line order by accident.
    m.clips[0] = {r-bx,b-by,r,b};
    m.clips[1] = {l,t,l+bx,t+by};
    m.clips[2] = {l,b-by,l+bx,b};
    m.clips[3] = {r-bx,t,r,t+by};
}

static void check()
{
    unsigned cases = 0;
    for (int edge : {2, 7, 32}) for (int depth : {8,16,24,32})
    for (int x : {-7,-1,0,1,5}) for (int y : {-3,0,3}) {
        Memory m = {};
        prepare(m, 33, 29, depth, x, y, edge);
        std::vector<UINT8> initial(npdispwin.stride * npdisp.height);
        for (unsigned i = 0; i < initial.size(); i++) initial[i] = (i*371 + 29) ^ (i >> 4);
        for (unsigned op = 0; op < 256; ++op) {
            m.q.rop4 = 0x101*op;
            std::vector<UINT8> before(initial), after(initial);
            npdispwin.pBits = before.data();
            assert(original::npdisp_w2k_hostCallBitBlt(offsetof(Memory,q)) == 1);
            npdispwin.pBits = after.data();
            assert(compact::npdisp_w2k_hostCallBitBlt(offsetof(Memory,q)) == 1);
            assert(before == after);
            ++cases;
        }
    }
    printf("%u complete surfaces, all 256 ternary ROPs, 8/16/24/32-bit OK\n", cases);
}

static void timing(int edge)
{
    Memory m = {};
    prepare(m, 1024, 768, 32, 7, 5, edge);
    m.q.rop4 = 0x6666;
    std::vector<UINT8> a(npdispwin.stride * npdisp.height, 0x5a), b(a);
    using Clock = std::chrono::steady_clock;
    double times[2][10];
    for (int i = 0; i < 20; ++i) {
        int v = ((i+1)/2) & 1;
        npdispwin.pBits = v ? b.data() : a.data();
        auto call = v ? compact::npdisp_w2k_hostCallBitBlt : original::npdisp_w2k_hostCallBitBlt;
        auto start = Clock::now();
        for (unsigned j = 0; j < 32; j++) {
            auto result = call(offsetof(Memory,q));
            if (result != 1) abort();
        }
        times[v][i/2] = std::chrono::duration<double,std::micro>(Clock::now()-start).count() / 32;
    }
    assert(a == b);
    double mid[2];
    for (int v = 0; v < 2; ++v) {
        std::sort(times[v], times[v]+10);
        mid[v] = (times[v][4]+times[v][5])/2;
    }
    printf("1024x768, edge=%d, scratch bytes %zu -> %zu, median us %.2f -> %.2f\n", edge,
           original::npdisp_w2k_bltScratch.size(), compact::npdisp_w2k_bltScratch.size(), mid[0], mid[1]);
}

int main(int argc, char **argv)
{
    check();
    if (argc == 2 && !strcmp(argv[1], "--timing")) {
        timing(32);
        timing(256);
        timing(512);
    }
}
#endif
