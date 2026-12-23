/* Test copy of voodoo2.c only. Observe the genuine PCI device while
 * the Windows driver still owns it. No guest-selected host addresses.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "rs_display.h"

V2_API void xpdm_inventory(unsigned cards)
{
    v2_scalar_writes = !!getenv("XPDM_SCALAR");
    V2_REQUIRE(pcidev.enable && rs_v2_count == cards);
    for (unsigned i = 0; i < cards; i++) {
        PCIDEVICE p = v2_slot(i);
        V2_REQUIRE(p->enable && p->header.vendorID == 0x121a && p->header.deviceID == 2);
        printf("00:%02x.0 121a:0002 BAR0=%08x\n", SLOT_A + i, p->header.baseaddrregs[0]);
    }
}

V2_API unsigned xpdm_pixels(unsigned base, unsigned width, unsigned height, unsigned pitch, unsigned tris,
                            unsigned depth, unsigned zPitch, unsigned texture, unsigned draws,
                            uint32_t *window)
{
    V2Surface s;
    V2_REQUIRE(rs_v2_count && rs_v2_count <= 2 && rs_nd2.pixels);
    V2_REQUIRE((width == 128 && height == 96 && tris == 1) || (width == 640 && height == 480 && tris == 486));
    V2_REQUIRE(!(pitch & 3) && !(base & 3) && base >= 1024 * 768 * 4 && pitch >= width * 4 && pitch <= 4096);
    V2_REQUIRE(base <= XPDM_BYTES - height * pitch && !reference && !v2_submitted && !v2_swaps);
    V2_REQUIRE(!!texture == (tris == 486 && getenv("XPDM_TEXTURE")));
    if (texture) {
        V2_REQUIRE(!(texture & 3) && texture >= 1024 * 768 * 4 && texture <= XPDM_BYTES - 131072);
        static unsigned uploads;
        static uint32_t original;
        unsigned frames = (unsigned)atoi(getenv("XPDM_FRAMES"));
        V2_REQUIRE(frames && uploads < 2 * frames);
        // The client rotates the four material columns after half
        // of each pass. Assert that the changed pixels reach both TMUs.
        uint32_t pair = rs_nd2.pixels[texture / 4 + (10 + 40 * 256) / 2];
        if (!uploads) original = pair;
        V2_REQUIRE(pair && ((pair != original) == (uploads % frames >= frames / 2)));
        ++uploads;
    }
    if (depth)
        V2_REQUIRE(tris == 486 && !(depth & 3) && !(zPitch & 3) && depth >= 1024 * 768 * 4 &&
                   zPitch >= 2 * width && zPitch <= 4096 && depth <= XPDM_BYTES - height * zPitch);
    V2_REQUIRE(rs_v2_count == 1 || v2_linked(v2_chip, v2_chip + 1));
    for (unsigned i = 0; i < rs_v2_count; i++) {
        const V2Card *c = v2_chip + i;
        if (texture) {
            unsigned combiner = getenv("XPDM_MODULATE") ? V2_MUL_RGB : V2_TEX_COLOR;
            V2_REQUIRE(c->reg[V2_COLOR_PATH / 4] == (V2_CLAMP | combiner));
            V2_REQUIRE(c->mode[0] == (V2_REPLACE | V2_565 | V2_PERSPECTIVE | V2_LINEAR) && !c->texbase[0]);
            V2_REQUIRE(!memcmp(c->texture[0], rs_nd2.pixels + texture / 4, 131072));
        }
        // The connection resets the command FIFO, but the hardware
        // counts triangles across Direct3D sessions. Check both units.
        static uint64_t previous[2];
        V2_REQUIRE(c->triangles - previous[i] == tris);
        previous[i] = c->triangles;
        V2_REQUIRE(c->enabled && !c->pending && !c->front && v2_changes[i]);
        V2_REQUIRE(v2_surface(c, &s) && s.step == rs_v2_count && s.phase == i && s.width == 640 &&
                   s.height == 480 && c->fifo.packets[3] == draws * ((tris + 4) / 5) &&
                   c->fifo.jumps == draws * (1u + 2u * (depth && getenv("XPDM_SLOW"))) + 2u * !!texture &&
                   s.words <= V2_WORDS / 3);
    }
    unsigned changed[2] = {0, 0}, hash = 2166136261u;
    for (unsigned y = 0; y < height; y++) {
        const V2Card *c = v2_chip + y % rs_v2_count;
        const uint32_t *line = rs_nd2.pixels + (base + y * pitch) / 4;
        const uint16_t *rgb = c->frame + v2_index(&s, 1, 0, y);
        const uint16_t *aux = c->frame + v2_index(&s, 2, 0, y);
        if (depth) V2_REQUIRE(!memcmp(aux, rs_nd2.pixels + (depth + y * zPitch) / 4, width * 2));
        for (unsigned x = 0; x < width; x++) {
            unsigned v = rgb[x];
            unsigned r = (v & 0xf800) << 8, g = (v & 0x07e0) << 5, b = (v & 31) << 3;
            unsigned expected = r | ((r >> 5) & 0x070000) | g | ((g >> 6) & 0x300) | b | (b >> 5);
            V2_REQUIRE(line[x] == expected);
            if (depth) {
                // An interpolated shadow can quantise to the same RGB565
                // value as the clear colour. Only Z reveals coverage.
                if (aux[x] == 65535)
                    V2_REQUIRE(expected == 0x080c21u);
                else
                    V2_REQUIRE((aux[x] & 127) == 127 && aux[x] < 486 * 128);
            }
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

// Compare the live desktop after every successful IDirectDrawSurface7::Blt.
// This is independent of both the transfer to the offscreen surface and
// the final composited screenshot, which may contain a mouse pointer.
V2_API void xpdm_window(unsigned origin, const uint32_t *scene)
{
    unsigned w, h, x = origin & 65535, y = origin >> 16;
    V2_REQUIRE(nd2_geometry(&rs_nd2, &w, &h) && w == 1024 && h == 768 && !rs_nd2.scan_base);
    V2_REQUIRE(rs_nd2.state.active != ND2_RGB565 && rs_nd2.pixels && x && y && x <= w - 640 && y <= h - 480);
    for (unsigned i = 0; i < 480; ++i)
        V2_REQUIRE(!memcmp(rs_nd2.pixels + (y + i) * w + x, scene + i * 640, 640 * sizeof(*scene)));
}

V2_API void xpdm_result(unsigned n)
{
    V2_REQUIRE(!reference && !v2_submitted && !replays);
    if (getenv("XPDM_UPLOAD")) {
        V2_REQUIRE(!!v2_uploaded[0] == !v2_scalar_writes && !!v2_uploaded[1] == !v2_scalar_writes);
        printf("PCI REP MOVSD: FIFO %u, textures %u bytes\n", v2_uploaded[0], v2_uploaded[1]);
    }
    if (getenv("NP2A_RS_VERIFY_V2_METAL")) {
        V2_REQUIRE(n && metal_checked == n && !metal_declined);
        printf("Metal and CPU matched all card bytes in %u frames\n", n);
    }
}
