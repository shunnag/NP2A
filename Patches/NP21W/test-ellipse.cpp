// NP21/W rev108 beta 7 and 8 | Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
using UINT8 = uint8_t;
using UINT16 = uint16_t;
using UINT32 = uint32_t;
using SINT32 = int32_t;
using UINT64 = uint64_t;
using std::ceil;
using std::sqrt;

enum { side = 112, pitch = side+3 };
using Pixels = std::array<UINT32, pitch*side>;
static Pixels pixels;
static struct { int height, bpp; } npdisp = {side, 32};
static struct { void *pBits; unsigned stride; } npdispwin = {pixels.data(), pitch*4};
struct NPDISP_W2K_OUTPUT_BRUSH { bool patterned; UINT32 color; };
struct NPDISP_W2K_OUTPUT_DIRTY { UINT64 workPixels; };
static int fast, traces;
static void npdisp_w2k_traceFastEllipse() { ++fast; }
static void npdisp_w2k_traceOutput(int, UINT64) { ++traces; }
#define NPDISP_W2K_OUTPUT_TRACE_ELLIPSE 2
static void npdisp_w2k_outputMarkDirty(NPDISP_W2K_OUTPUT_DIRTY *d, int, int, int, int, UINT64 n)
{
    d->workPixels += n;
}
static void npdisp_w2k_outputSpanRaw(int y, int l, int r, const NPDISP_W2K_OUTPUT_BRUSH *b,
                                     UINT32 mix, NPDISP_W2K_OUTPUT_DIRTY *d)
{
    assert(!b->patterned && mix == 0x0d0d && y >= 0 && y < side && l >= 0 && l < r && r <= side);
    std::fill_n(pixels.begin()+y*pitch+l, r-l, b->color);
    d->workPixels += r-l;
}

namespace original {
#include "original.inc"
}
namespace proposed {
#include "patched.inc"
}
#undef NPDISP_W2K_ENABLE_HOST_ELLIPSE
#define NPDISP_W2K_ENABLE_HOST_ELLIPSE 1
namespace optional {
#include "patched.inc"
}

struct Result {
    UINT32 status;
    UINT64 written;
    int fast, traces;
    Pixels pixels;
};
template<class Request, class Rect, class Func>
static Result render(Func fn, unsigned n, unsigned width, int op, bool split, bool malformed=false)
{
    static_assert(sizeof(Request) == 116);
    Request q{};
    q.pathFlags = NPDISP_W2K_OUTPUT_PATH_ELLIPSE | (malformed ? NPDISP_W2K_OUTPUT_PATH_RECT : 0);
    q.operation = op;
    q.strokeWidth = width;
    q.strokeMix = q.fillMix = 0x0d0d;
    int last = (8+n-1)*16+1;
    q.pathBounds = {8*16,8*16,last,last};
    std::vector<Rect> clip = {{0,0,side,side}};
    if (split) clip = {{0,0,30,70}, {37,5,side,side}};
    pixels.fill(0x998877);
    fast = traces = 0;
    NPDISP_W2K_OUTPUT_DIRTY dirty{};
    UINT32 status = fn(q, clip, {false,1}, {false,2}, dirty);
    return {status, dirty.workPixels, fast, traces, pixels};
}

#define DRAW(NS, ...) render<NS::NPDISP_W2K_HOSTCALL_OUTPUT_REQUEST, NS::NPDISP_W2K_RECT>(NS::dispatch, __VA_ARGS__)
int main()
{
    unsigned count = 0;
    Pixels clear;
    clear.fill(0x998877);
    for (unsigned sideLength : {16,31,32,37,64,80}) {
        for (unsigned width : {1,2,3,8}) for (int op : {1,2,3}) for (bool split : {false,true}) {
            auto a = DRAW(original, sideLength, width, op, split);
            auto b = DRAW(proposed, sideLength, width, op, split);
            auto c = DRAW(optional, sideLength, width, op, split);
            assert(a.status == NPDISP_W2K_HOSTCALL_OK && a.traces == 1 && a.written);
            assert(a.fast == !split);
            assert(b.status == NPDISP_W2K_HOSTCALL_UNSUPPORTED && b.pixels == clear);
            assert(!b.written && !b.fast && !b.traces);
            assert(c.status == a.status && c.traces == a.traces && c.fast == a.fast);
            assert(c.written == a.written && c.pixels == a.pixels);
            ++count;
        }
    }
    auto invalid = DRAW(proposed, 32, 1, 3, false, true);
    assert(invalid.status == NPDISP_W2K_HOSTCALL_BAD_REQUEST && invalid.pixels == clear);
    std::printf("NT5 ellipses: %u clean declines, optional spans match, conflicting flags rejected\n", count);
}
