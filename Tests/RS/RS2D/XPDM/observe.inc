/* Test copy of voodoo2.c only. Observe the genuine PCI device while
 * the Windows driver still owns it. No guest-selected host addresses.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "rs_display.h"
#define XPDM_V2_SOURCE
#include "transfer.h"

bool xpdm_copy(uint32_t *dst, const CopyRequest *q)
{
    if (!dst || !valid_copy(q, 1024 * 768 * 4, ND2_SIZE)) return false;
    v2_checked_finish();
    return pull_back(v2_chip, rs_v2_count, dst, ND2_SIZE, q);
}

V2_API void xpdm_inventory(unsigned cards)
{
    V2_REQUIRE(pcidev.enable && rs_v2_count == cards);
    for (unsigned i = 0; i < cards; i++) {
        PCIDEVICE p = v2_slot(i);
        V2_REQUIRE(p->enable && p->header.vendorID == 0x121a && p->header.deviceID == 2);
        printf("00:%02x.0 121a:0002 BAR0=%08x\n", SLOT_A + i, p->header.baseaddrregs[0]);
    }
}

V2_API unsigned xpdm_pixels(unsigned base, unsigned width, unsigned height, unsigned pitch, unsigned tris,
                            uint32_t *window)
{
    V2Surface s;
    V2_REQUIRE(rs_v2_count && rs_v2_count <= 2 && rs_nd2.pixels);
    V2_REQUIRE((width == 128 && height == 96 && tris == 1) || (width == 640 && height == 480 && tris == 486));
    V2_REQUIRE(!(pitch & 3) && !(base & 3) && base >= 1024 * 768 * 4 && pitch >= width * 4 && pitch <= 4096);
    V2_REQUIRE(base <= ND2_SIZE - height * pitch && !reference && !v2_submitted && !v2_swaps);
    V2_REQUIRE(rs_v2_count == 1 || v2_linked(v2_chip, v2_chip + 1));
    for (unsigned i = 0; i < rs_v2_count; i++) {
        const V2Card *c = v2_chip + i;
        V2_REQUIRE(c->enabled && !c->pending && !c->front && v2_changes[i]);
        V2_REQUIRE(v2_surface(c, &s) && s.step == rs_v2_count && s.phase == i && s.width == 640 &&
                   s.height == 480 && c->fifo.packets[3] == tris && c->fifo.jumps == 1);
    }
    unsigned changed[2] = {0, 0}, hash = 2166136261u;
    for (unsigned y = 0; y < height; y++) {
        const V2Card *c = v2_chip + y % rs_v2_count;
        const uint32_t *line = rs_nd2.pixels + (base + y * pitch) / 4;
        const uint16_t *rgb = c->frame + v2_index(&s, 1, 0, y);
        for (unsigned x = 0; x < width; x++) {
            unsigned v = rgb[x];
            unsigned r = (v & 0xf800) << 8, g = (v & 0x07e0) << 5, b = (v & 31) << 3;
            unsigned expected = r | ((r >> 5) & 0x070000) | g | ((g >> 6) & 0x300) | b | (b >> 5);
            V2_REQUIRE(line[x] == expected);
            if (tris == 486) window[y * width + x] = expected;
            if (tris == 1) {
                // Exact pixel centres for the independent triangle in
                // directx.h. No centre lies on a sloping edge.
                int dx = 2 * (int)x + 1 - 128, dy = 2 * (int)y + 1 - 16;
                bool inside = dy > 0 && dy < 160 && 10 * abs(dx) < 7 * dy;
                V2_REQUIRE(expected == (inside ? 0xff0000u : 0x0000ffu));
            } else if (!(x % 13) && !(y % 13))
                hash = (hash ^ expected) * 16777619u;
            if (expected != (tris == 1 ? 0x0000ffu : 0x080c21u)) changed[y & 1]++;
        }
    }
    if (tris == 1)
        V2_REQUIRE(changed[0] == 2216 && changed[1] == 2264);
    else
        V2_REQUIRE(changed[0] > 50000 && changed[1] > 50000);
    printf("RS3D %ux%u, %u triangles, %u + %u foreground pixels, %u Metal batches\n", width, height, tris,
           changed[0], changed[1], metal_checked);
    return hash;
}

V2_API void xpdm_result(unsigned n)
{
    V2_REQUIRE(!reference && !v2_submitted && !replays);
    if (getenv("NP2A_RS_VERIFY_V2_METAL")) {
        V2_REQUIRE(n && metal_checked == n && !metal_declined);
        printf("Metal and CPU matched all card bytes in %u frames\n", n);
    }
}
