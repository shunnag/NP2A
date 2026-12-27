// DirectDraw attaches the five other top-level faces to the root, in
// addition to each face's own mip chain. Never treat a smaller mip as
// a peer and never depend on the order of the attachment list.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static DWORD cube_flags8(PDD_SURFACE_LOCAL s)
{
    return s && s->lpSurfMore ? s->lpSurfMore->ddsCapsEx.dwCaps2 : 0;
}

static unsigned cube_index8(DWORD flags)
{
    DWORD bit = flags & DDSCAPS2_CUBEMAP_ALLFACES;
    if (!(flags & DDSCAPS2_CUBEMAP) || !bit || (bit & (bit - 1))) return 6;
    for (unsigned i = 0; i < 6; ++i)
        if (bit == ((DWORD)DDSCAPS2_CUBEMAP_POSITIVEX << i)) return i;
    return 6;
}

static BOOL register_cube8(Frame *f, const Display *p, PDD_SURFACE_LOCAL root, RS8Image *image)
{
    PDD_SURFACE_LOCAL queue[6] = {root};
    unsigned n = 1, have = 0, size = root->lpGbl->wWidth;
    if (size != root->lpGbl->wHeight || !rs8_dimension(size)) return FALSE;
    RS8Cube *cube = EngAllocMem(FL_ZERO_MEMORY, sizeof(*cube), 0x42435352);
    if (!cube) return FALSE;
    for (unsigned j = 0; j < n; ++j) {
        PDD_SURFACE_LOCAL s = queue[j];
        unsigned face = cube_index8(cube_flags8(s));
        if (face == 6 || (have & (1u << face)) || !record_image(p, s, cube->face + face)) goto fail;
        have |= 1u << face;
        if (!j) vertex_copy8(image, cube->face + face, sizeof(*image));
        if (image->format != cube->face[face].format || image->levels != cube->face[face].levels) goto fail;
        unsigned links = 0;
        for (PDD_ATTACHLIST a = s->lpAttachList; a; a = a->lpLink) {
            if (++links > 6 + RS8_WIDE_LODS) goto fail;
            PDD_SURFACE_LOCAL peer = a->lpAttached;
            if (!peer || !peer->lpGbl || peer->lpGbl->wWidth != size || peer->lpGbl->wHeight != size ||
                cube_index8(cube_flags8(peer)) == 6) continue;
            unsigned k = 0;
            while (k < n && queue[k] != peer) ++k;
            if (k == n) {
                if (n == 6) goto fail;
                queue[n++] = peer;
            }
        }
    }
    if (have != 63) goto fail;
    f->cube[image - f->images] = cube;
    ++f->cubes;
    return TRUE;
fail:
    EngFreeMem(cube);
    return FALSE;
}
