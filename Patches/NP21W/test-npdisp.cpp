// Synthetic overlapping rectangles in NP21/W's Windows 2000 blitter.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using UINT8 = uint8_t;
using UINT16 = uint16_t;
using UINT32 = uint32_t;
using UINT64 = uint64_t;
struct NPDISP_W2K_RECT { int left, top, right, bottom; };
static struct { int width, height, bpp; } npdisp;
static struct { UINT8 *pBits; UINT32 stride; } npdispwin;
static std::vector<UINT8> npdisp_w2k_bltScratch, npdisp_w2k_bltRowScratch;
#include "blit.inc"

static void compare(int bytes, int dx, int dy, int w, int h, UINT8 rop)
{
    // Include padding, an odd width, nonzero origins and an inset clip.
    npdisp = {w + 18, h + 18, 8 * bytes};
    npdispwin.stride = (npdisp.width * bytes + 15u) & ~3u;
    std::vector<UINT8> picture(npdispwin.stride * npdisp.height);
    unsigned seed = 17;
    for (auto &p : picture) {
        seed = seed * 1664525u + 1013904223u;
        p = (UINT8)(seed >> 24);
    }
    std::vector<UINT8> expected = picture;
    const int x = 7 + dx, y = 6 + dy;
    const NPDISP_W2K_RECT rect = {x + 2, y + 3, x + 2 + w, y + 3 + h};
    const std::vector<NPDISP_W2K_RECT> clips(1, rect);

    npdispwin.pBits = expected.data();
    if (rop == 0xcc) {
        npdisp_w2k_bltCopyScreenRect(&rect, x, y, 7, 6, bytes);
    } else {
        NPDISP_W2K_RECT bounds;
        assert(npdisp_w2k_bltSnapshotScreen(&clips, x, y, 7, 6, bytes, &bounds));
        assert(bounds.left == rect.left && bounds.top == rect.top);
        for (int row = 0; row < h; ++row) {
            UINT8 *dst = expected.data() + (rect.top + row) * npdispwin.stride + rect.left * bytes;
            npdisp_w2k_bltApplyRow(dst, &npdisp_w2k_bltScratch[row * w * bytes], w, 0, rop);
        }
    }

    npdispwin.pBits = picture.data();
    npdisp_w2k_bltRowScratch.clear();
    npdisp_w2k_bltScreenRect(&rect, x, y, 7, 6, bytes, rop);
    assert(picture == expected);
    bool right = rop != 0xcc && dy == 0 && dx > 0 && dx < w;
    assert(npdisp_w2k_bltRowScratch.size() == (right ? size_t(w * bytes) : 0));
}

int main()
{
    int cases = 0;
    for (unsigned i = 0; i < 256; ++i) {
        UINT8 rop;
        int source, pattern;
        assert(npdisp_w2k_bltRopInfo(i * 0x101u, &rop, &source, &pattern));
        if (!source || pattern) continue;
        for (int bytes = 1; bytes <= 4; ++bytes) {
            for (int dx = -8; dx <= 8; ++dx) for (int dy = -8; dy <= 8; ++dy) {
                compare(bytes, dx, dy, 9, 9, rop);
                ++cases;
            }
            // Exercise wide vectorizable rows and both axes independently.
            for (int d : {-1, 0, 1}) {
                compare(bytes, d, 0, 513, 3, rop);
                compare(bytes, 0, d, 257, 19, rop);
                cases += 2;
            }
        }
    }
    assert(cases == 12 * 4 * (289 + 6));
    compare(4, 1, 0, 1024, 768, 0x66);
    assert(npdisp_w2k_bltScratch.size() == 3145728 && npdisp_w2k_bltRowScratch.size() == 4096);
    std::printf("%d cases OK (8/16/24/32 bpp). 1024x768 XOR scratch request: 3145728 -> 4096 bytes.\n",
                cases + 1);
}
