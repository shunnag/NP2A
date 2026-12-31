/* NT5 full-screen page order. The runtime owns every pointer below.
 * Walk them only inside the callback and retain offsets and handles.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

// A depth buffer can be attached to the same page. Only the unique
// flipping neighbour belongs to the chain. Bound malformed link lists.
static BOOL flip_link(PDD_ATTACHLIST list, PDD_SURFACE_LOCAL *page)
{
    *page = NULL;
    unsigned visited = 0;
    for (; list; list = list->lpLink) {
        PDD_SURFACE_LOCAL s = list->lpAttached;
        if (++visited > 16) return FALSE;
        if (!s || !(s->ddsCaps.dwCaps & DDSCAPS_FLIP)) continue;
        if (*page) return FALSE;
        *page = s;
    }
    return TRUE;
}

// ContextCreate supplies the first back. Its parent becomes writable
// on the first flip, and the other children can be targeted immediately.
// Ignore an incomplete or cyclic list. A pair needs no extra bindings.
static unsigned flip_peers(PDD_SURFACE_LOCAL first, PDD_SURFACE_LOCAL pages[3])
{
    PDD_SURFACE_LOCAL page;
    if (!flip_link(first->lpAttachListFrom, &page) || !page || page == first) return 0;
    pages[0] = page;
    unsigned count = 1;
    PDD_SURFACE_LOCAL current = first;
    for (;;) {
        if (!flip_link(current->lpAttachList, &page)) return 0;
        if (!page) return count == 1 ? 0 : count;
        if (count == 3 || page == first) return 0;
        for (unsigned i = 0; i < count; ++i) if (pages[i] == page) return 0;
        pages[count++] = page;
        current = page;
    }
}

// The new front's successor is the next writable buffer. NT5 keeps
// the chain linear across flips. Its last buffer leads back to the
// first through the reverse links. A surface without links retains
// the original two-page exchange. D3D8/9 allow up to three backs.
static PDD_SURFACE_LOCAL flip_successor(PDD_SURFACE_LOCAL front, PDD_SURFACE_LOCAL target)
{
    PDD_SURFACE_LOCAL next;
    if (!flip_link(target->lpAttachList, &next)) return NULL;
    if (next) return next == target ? NULL : next;
    PDD_SURFACE_LOCAL head = target;
    for (unsigned i = 0; i < 4; ++i) {
        if (!flip_link(head->lpAttachListFrom, &next)) return NULL;
        if (!next) return head == target ? front : head;
        head = next;
    }
    return NULL;
}
