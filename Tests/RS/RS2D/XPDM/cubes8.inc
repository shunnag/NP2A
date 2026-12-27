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

static BOOL cube_faces8(PDD_SURFACE_LOCAL root, PDD_SURFACE_LOCAL faces[6])
{
    PDD_SURFACE_LOCAL queue[6] = {root};
    unsigned n = 1, have = 0, size = root->lpGbl->wWidth;
    if (size != root->lpGbl->wHeight || !rs8_dimension(size)) return FALSE;
    for (unsigned j = 0; j < n; ++j) {
        PDD_SURFACE_LOCAL s = queue[j];
        unsigned face = cube_index8(cube_flags8(s));
        if (face == 6 || (have & (1u << face))) return FALSE;
        faces[face] = s;
        have |= 1u << face;
        unsigned links = 0;
        for (PDD_ATTACHLIST a = s->lpAttachList; a; a = a->lpLink) {
            if (++links > 6 + RS8_WIDE_LODS) return FALSE;
            PDD_SURFACE_LOCAL peer = a->lpAttached;
            if (!peer || !peer->lpGbl || peer->lpGbl->wWidth != size || peer->lpGbl->wHeight != size ||
                cube_index8(cube_flags8(peer)) == 6) continue;
            unsigned k = 0;
            while (k < n && queue[k] != peer) ++k;
            if (k == n) {
                if (n == 6) return FALSE;
                queue[n++] = peer;
            }
        }
    }
    return have == 63;
}

#ifdef RS_XPDM_DDI9
// System-memory faces are registered together and released separately.
// Copy their descriptors now. The attachment list is gone at release.
static BOOL stage_cube9(const Display *p, const void *local, PDD_SURFACE_LOCAL root)
{
    PDD_SURFACE_LOCAL faces[6];
    if (!cube_faces8(root, faces)) return FALSE;
    unsigned n = 0;
    for (; n < 6; ++n) {
        DWORD key = faces[n]->lpSurfMore->dwSurfaceHandle;
        for (unsigned k = 0; k < n; ++k)
            if (faces[k]->lpSurfMore->dwSurfaceHandle == key) goto fail;
        RS8Image image = {0};
        if (!record_chain(p, faces[n], &image, DDSCAPS_SYSTEMMEMORY) ||
            !stage_image9(local, key, &image)) goto fail;
        (*staged9(local, key))->cube_face = n + 1;
    }
    return TRUE;
fail:
    while (n) stage_image9(local, faces[--n]->lpSurfMore->dwSurfaceHandle, NULL);
    return FALSE;
}
#endif

static BOOL register_cube8(Frame *f, const Display *p, PDD_SURFACE_LOCAL root, RS8Image *image)
{
    PDD_SURFACE_LOCAL faces[6];
    if (!cube_faces8(root, faces)) return FALSE;
    Cube8 *cube = EngAllocMem(FL_ZERO_MEMORY, sizeof(*cube), 0x42435352);
    if (!cube) return FALSE;
    for (unsigned j = 0; j < 6; ++j) {
        PDD_SURFACE_LOCAL s = faces[j];
        RS8Image *face = cube->map.face + j;
        if (!record_image(p, s, face)) goto fail;
#ifdef RS_XPDM_DDI9
        cube->handle[j] = s->lpSurfMore->dwSurfaceHandle;
        if (cube->handle[j]) for (unsigned k = 0; k < j; ++k)
            if (cube->handle[k] == cube->handle[j]) goto fail;
        if (automatic9(s) != automatic9(root) || lightweight_cube9(s) != lightweight_cube9(root)) goto fail;
        if ((automatic9(s) || lightweight_cube9(s)) && !tail_chain9(s, face)) goto fail;
        if (!automatic9(s) && lightweight_cube9(s)) {
            if (s->lpGbl->dwReserved1 != root->lpGbl->dwReserved1) goto fail;
            face->levels = 1;
        }
#endif
        if (s == root) vertex_copy8(image, face, sizeof(*image));
        if (face->format != cube->map.face[0].format || face->levels != cube->map.face[0].levels) goto fail;
    }
#ifdef RS_XPDM_DDI9
    // D3D9 can recycle a previous cube's root as any one of these
    // peers. Retire old associations before publishing the new group.
    for (unsigned j = 0; j < 6; ++j)
        if (faces[j] != root && cube->handle[j]) forget8(f, cube->handle[j], 0);
    if (root->ddsCaps.dwCaps & DDSCAPS_3DDEVICE) {
        for (unsigned j = 0; j < 6; ++j) {
            if (faces[j] == root) continue;
            const RS8Image *m = cube->map.face + j;
            if (!keep_color9(f, cube->handle[j], m->offset[0], rs8_pitch_at(m, 0),
                             m->width, m->height, m->format, FALSE)) {
                for (unsigned k = 0; k < j; ++k)
                    if (faces[k] != root)
                        release_surface8(f, cube->handle[k], cube->map.face[k].offset[0]);
                goto fail;
            }
        }
    }
#endif
    f->cube[image - f->images] = cube;
#ifdef RS_XPDM_DDI9
    if (automatic9(root)) register_auto9(f, root, image);
    else if (lightweight_cube9(root)) f->mip_bytes[image - f->images] = root->lpGbl->dwReserved1;
#endif
    ++f->cubes;
    return TRUE;
fail:
    EngFreeMem(cube);
    return FALSE;
}
