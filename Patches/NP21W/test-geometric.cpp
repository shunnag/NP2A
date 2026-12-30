// NP21/W rev108 beta 8 | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using UINT32 = uint32_t;
using SINT32 = int32_t;
using std::ceil;
using std::floor;
using std::sqrt;
enum { side = 80 };
static struct { int height, bpp; } npdisp = {side, 32};
struct NPDISP_W2K_OUTPUT_BRUSH { bool patterned; unsigned char id; };
using NPDISP_W2K_OUTPUT_DIRTY = std::array<unsigned char, side*side>;

static void npdisp_w2k_outputSpanRaw(int y, int left, int right, const NPDISP_W2K_OUTPUT_BRUSH *b,
                                     UINT32 mix, NPDISP_W2K_OUTPUT_DIRTY *image)
{
    assert(mix == 0x0d0d && y >= 0 && y < side && left >= 0 && right <= side);
    for (int x=left; x<right; ++x) {
        auto &pixel = (*image)[y*side+x];
        assert(!pixel);
        pixel = b->id;
    }
}

namespace original {
#include "original.inc"
}
namespace patched {
#include "patched.inc"
}

template<class Request, class Rect, class Draw>
static auto render(Draw fn, unsigned width, unsigned join, bool fill=true, bool clip=false,
                   double offset=0, int end=60, bool deferred=false)
{
    static_assert(sizeof(Request) == 116);
    Request q{};
    q.pathFlags = NPDISP_W2K_OUTPUT_PATH_RECT | NPDISP_W2K_OUTPUT_RECT_GEOMETRIC | join;
    q.operation = NPDISP_W2K_OUTPUT_STROKE | (fill ? NPDISP_W2K_OUTPUT_FILL : 0);
    q.strokeWidth = width;
    q.strokeMix = q.fillMix = 0x0d0d;
    std::vector<Rect> segments = {{0,0,side,side}};
    if (clip) segments = {{4,6,30,72}, {38,13,70,70}};
    const NPDISP_W2K_OUTPUT_BRUSH pen{false,1}, brush{false,2};
    NPDISP_W2K_OUTPUT_DIRTY result{};
    bool accepted = fn(&q, &segments, &pen, &brush, 20+offset, 20, end, end, &result);
    assert(accepted == !deferred);
    if (deferred) assert(result == NPDISP_W2K_OUTPUT_DIRTY{});
    return result;
}

#define OLD(...) render<original::NPDISP_W2K_HOSTCALL_OUTPUT_REQUEST, original::NPDISP_W2K_RECT>(original::npdisp_w2k_outputGeometricRect, __VA_ARGS__)
#define NEW(...) render<patched::NPDISP_W2K_HOSTCALL_OUTPUT_REQUEST, patched::NPDISP_W2K_RECT>(patched::npdisp_w2k_outputGeometricRect, __VA_ARGS__)

int main()
{
    // FNV-1a of 32 consecutive 80 x 80 Win2000 SP4 memory DIBs for
    // each join, in top-down order. See test-geometric-dib.c.
    for (unsigned join : {0u, unsigned(NPDISP_W2K_OUTPUT_RECT_JOIN_BEVEL)}) {
        uint32_t before = 2166136261u, after = before;
        unsigned changes = 0, cases = 0;
        for (unsigned w=1; w<=32; ++w) {
            const auto a = OLD(w,join);
            const auto b = NEW(w,join);
            cases += a != b;
            for (int i=0; i<side*side; ++i) {
                changes += a[i] != b[i];
                before = (before ^ a[i])*16777619u;
                after = (after ^ b[i])*16777619u;
            }
            for (bool fill : {false,true}) {
                const auto clipped = NEW(w,join,fill,true);
                for (int y=0; y<side; ++y) for (int x=0; x<side; ++x) {
                    bool visible = (x>=4 && x<30 && y>=6 && y<72) || (x>=38 && x<70 && y>=13 && y<70);
                    auto c = b[y*side+x];
                    assert(clipped[y*side+x] == (visible && (fill || c != 2) ? c : 0));
                }
            }
            assert(OLD(w,join,true,false,.25) == NEW(w,join,true,false,.25));
            assert(OLD(w,join,true,false,0,21) == NEW(w,join,true,false,0,21));
            npdisp.bpp = 16;
            assert(OLD(w,join) == NEW(w,join));
            npdisp.bpp = 32;
        }
        assert(after == (join ? 0xdae02f95u : 0x535ebc45u) && before != after);
        std::printf("%s %08x -> %08x, %u/32 changed, %u pixels\n",
                    join ? "bevel" : "miter",before,after,cases,changes);
    }
    const auto round = unsigned(NPDISP_W2K_OUTPUT_RECT_JOIN_ROUND);
    uint32_t before = 2166136261u;
    for (unsigned w=1; w<=32; ++w) {
        for (auto color : OLD(w,round)) before = (before ^ color)*16777619u;
        for (bool fill : {false,true}) for (bool clip : {false,true}) {
            NEW(w,round,fill,clip,0,60,true);
        }
        for (int bpp : {8,16}) {
            npdisp.bpp = bpp;
            assert(NEW(w,round) == OLD(w,round));
        }
        npdisp.bpp = 32;
    }
    // PS_ENDCAP_FLAT, counterclockwise. Other caps or directions
    // can have a different hash for the very same rectangle record.
    assert(before == 0xaffdbd4du);
    std::printf("round %08x vs 67cf0eb4, 128 clean fallbacks\n",before);
}
