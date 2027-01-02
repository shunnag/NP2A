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
static struct { int width, height, bpp; } npdisp = {side, side, 32};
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
static UINT32 npdisp_w2k_outputBrushPixel(const NPDISP_W2K_OUTPUT_BRUSH *brush, int, int)
{
    assert(brush && !brush->patterned);
    return brush->color;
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

constexpr UINT32 background = 0x97ab2481, strokeColor = 0x236df7, fillColor = 0x93bea2;
struct Result {
    UINT32 status;
    UINT64 written;
    int fast, traces;
    Pixels pixels;
};
template<class Request, class Rect, class Func>
static Result render(Func fn, unsigned w, unsigned h, unsigned width, int op, bool split,
                     unsigned mix, bool malformed=false)
{
    static_assert(sizeof(Request) == 116);
    Request q{};
    q.pathFlags = NPDISP_W2K_OUTPUT_PATH_ELLIPSE | (malformed ? NPDISP_W2K_OUTPUT_PATH_RECT : 0);
    q.operation = op;
    q.strokeWidth = width;
    q.strokeMix = q.fillMix = mix * 257;
    q.pathBounds = {8*16,8*16,int(8+w-1)*16+1,int(8+h-1)*16+1};
    std::vector<Rect> clip = {{0,0,side,side}};
    if (split) clip = {{0,0,30,70}, {37,5,side,side}};
    pixels.fill(background);
    fast = traces = 0;
    NPDISP_W2K_OUTPUT_DIRTY dirty{};
    UINT32 status = fn(q, clip, {false,strokeColor}, {false,fillColor}, dirty);
    return {status, dirty.workPixels, fast, traces, pixels};
}

#define DRAW(NS, ...) render<NS::NPDISP_W2K_HOSTCALL_OUTPUT_REQUEST, NS::NPDISP_W2K_RECT>(NS::dispatch, __VA_ARGS__)
// Use the unpatched COPY result for coverage only. The four bits
// of mix-1 define the result at each (pen, destination) bit pair.
static UINT32 expected(unsigned mix, UINT32 ink)
{
    if (ink == background) return background;
    assert(ink == strokeColor || ink == fillColor);
    UINT32 result = 0;
    for (unsigned i = 0; i < 32; ++i) {
        unsigned slot = ((ink >> i & 1) << 1) | (background >> i & 1);
        result |= ((mix - 1) >> slot & 1) << i;
    }
    return result;
}

static unsigned compare(unsigned w, unsigned h, unsigned width, int op, bool split)
{
    Pixels clear;
    clear.fill(background);
    auto copy = DRAW(original, w,h,width,op,split,13);
    assert(copy.status == NPDISP_W2K_HOSTCALL_OK && copy.written);
    for (unsigned mix = 1; mix <= 16; ++mix) {
        auto a = DRAW(original, w,h,width,op,split,mix);
        auto b = DRAW(proposed, w,h,width,op,split,mix);
        auto c = DRAW(optional, w,h,width,op,split,mix);
        assert(a.status == NPDISP_W2K_HOSTCALL_OK && a.traces == 1 && a.written == copy.written);
        assert(a.fast == (!split && mix == 13));
        assert(b.status == NPDISP_W2K_HOSTCALL_UNSUPPORTED && b.pixels == clear);
        assert(!b.written && !b.fast && !b.traces);
        assert(c.status == a.status && c.traces == a.traces && c.fast == a.fast);
        assert(c.written == a.written && c.pixels == a.pixels);
        for (size_t n = 0; n < pixels.size(); ++n)
            assert(a.pixels[n] == expected(mix,copy.pixels[n]));
    }
    return 16;
}

int main()
{
    unsigned count = 0;
    for (int op : {1,2,3}) for (bool split : {false,true}) {
        for (unsigned n : {16,31,32,37,64,80}) for (unsigned width : {1,2,3,8})
            count += compare(n,n,width,op,split);
        count += compare(22,6,1,op,split);
        count += compare(6,22,1,op,split);
    }
    auto invalid = DRAW(proposed, 32,32,1,3,false,13,true);
    assert(invalid.status == NPDISP_W2K_HOSTCALL_BAD_REQUEST);
    assert(!invalid.written && !invalid.fast && !invalid.traces);
    assert(std::all_of(invalid.pixels.begin(), invalid.pixels.end(), [](UINT32 p) { return p == background; }));
    assert(count == 2496);
    std::printf("NT5 ellipses: %u clean declines, 16 ROP2 modes, optional spans match, conflicting flags rejected\n", count);
}
