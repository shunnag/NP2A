/* Test DdFlip attachment lists without installing the display driver.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>

enum { TRUE = 1, FALSE = 0, DDSCAPS_FLIP = 16, DDSCAPS_ZBUFFER = 0x20000 };
typedef int BOOL;
typedef struct Page *PDD_SURFACE_LOCAL;
typedef struct Link {
    struct Link *lpLink;
    PDD_SURFACE_LOCAL lpAttached;
} Link, *PDD_ATTACHLIST;
typedef struct Page {
    struct { unsigned dwCaps; } ddsCaps;
    PDD_ATTACHLIST lpAttachList, lpAttachListFrom;
} Page;

#include "flip8.inc"

static void rotate(unsigned count)
{
    Page page[4] = {0}, z = {.ddsCaps = {DDSCAPS_ZBUFFER}};
    Link depth[4], forward[4], reverse[4];
    for (unsigned i = 0; i < count; ++i) {
        page[i].ddsCaps.dwCaps = DDSCAPS_FLIP;
        depth[i] = (Link){NULL, &z};
        page[i].lpAttachList = depth + i;
        if (i) {
            reverse[i] = (Link){NULL, page + i - 1};
            page[i].lpAttachListFrom = reverse + i;
            forward[i] = (Link){NULL, page + i};
            depth[i - 1].lpLink = forward + i;
        }
    }
    PDD_SURFACE_LOCAL other[3];
    assert(flip_peers(page + 1, other) == (count > 2 ? count - 1 : 0));
    if (count > 2) assert(other[0] == page && other[1] == page + 2);
    if (count > 3) assert(other[2] == page + 3);
    assert(!flip_peers(page, other));
    depth[count - 1].lpLink = forward + 1;
    assert(!flip_peers(page + 1, other));
    depth[count - 1].lpLink = NULL;
    for (unsigned i = 0; i < 3 * count; ++i)
        assert(flip_successor(page + i % count, page + (i + 1) % count) == page + (i + 2) % count);
    // Explicit front selection can skip over an intermediate surface.
    assert(flip_successor(page, page + count - 1) == page);
    reverse[1].lpAttached = page + count - 1;
    assert(!flip_successor(page, page + count - 1));
    forward[1].lpAttached = page;
    assert(!flip_successor(page + 1, page));
    forward[1].lpAttached = page + 1;
    forward[1].lpLink = depth;
    assert(!flip_successor(page + 1, page));
    forward[1].lpLink = NULL;
    depth[0].lpAttached = page + 1;
    assert(!flip_successor(page + 1, page));
}

int main(void)
{
    Page pair[2] = {0};
    assert(flip_successor(pair, pair + 1) == pair);
    Link chain[17] = {0};
    for (unsigned i = 1; i < 17; ++i) chain[i].lpLink = chain + i - 1;
    pair[1].lpAttachList = chain + 15;
    assert(flip_successor(pair, pair + 1) == pair);
    pair[1].lpAttachList = chain + 16;
    assert(!flip_successor(pair, pair + 1));
    pair[1].lpAttachList = NULL;
    pair[1].lpAttachListFrom = chain;
    chain->lpLink = chain;
    assert(!flip_successor(pair, pair + 1));
    for (unsigned n = 2; n <= 4; ++n) rotate(n);
    puts("DirectDraw: 2 to 4 pages, reverse links, depth attachment and malformed chains OK");
}
