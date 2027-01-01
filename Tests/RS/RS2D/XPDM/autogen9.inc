// GENERATEMIPSUBLEVELS is a hint. The runtime can send it before
// uploading a managed texture, and can combine successive changes to
// the filter. Generate the private levels from the last upload at use.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL generate_packet9(const RS8AutoMip *);

static BOOL autogen9(Frame *f, const BYTE *data, unsigned n)
{
    if (!f->autogen || !f->automatic) return FALSE;
    for (unsigned j = 0; j < n; ++j) {
        DWORD key = wide(data + j*8), filter = wide(data + j*8 + 4);
        unsigned slot = image_face9(f, key, NULL);
        if (!slot || !f->mip_filter[slot-1] || !filter ||
            filter > ((f->cube[slot-1] ? f->cube_anisotropy : f->anisotropy) ? 3u : 2u)) return FALSE;
    }
    for (unsigned j = 0; j < n; ++j) {
        unsigned slot = image_face9(f, wide(data + j*8), NULL) - 1;
        f->mip_filter[slot] = (f->mip_filter[slot] & AUTO_WRITE9) | wide(data + j*8 + 4);
        dirty_mips9(f, slot);
    }
    return TRUE;
}

static BOOL generate9(Frame *f, unsigned slot)
{
    const RS8Image *s = &f->images[slot];
    const Cube8 *cube = f->cube[slot];
    unsigned filter = f->mip_filter[slot] & 3;
#ifdef RS_XPDM_AUTOGEN16
    if (!filter || !rs8_auto_enabled(f->autogen, s->format)) return FALSE;
    unsigned version = rs8_auto_16(s->format) ? RS8_AUTOGEN_PACKED : RS8_AUTOGEN_VERSION;
#else
    if (!filter || !f->autogen || !rs8_auto_format(s->format)) return FALSE;
    unsigned version = RS8_AUTOGEN_VERSION;
#endif
    RS8AutoMip q = {version, sizeof q, filter, s->format,
                    s->width, s->height, cube ? 6u : 1u, {{0,0}}};
    for (unsigned j = 0; j < q.count; ++j) {
        const RS8Image *m = cube ? cube->map.face + j : s;
        q.face[j].base = rs8_offset_at(m, 0);
        q.face[j].pitch = rs8_pitch_at(m, 0);
        if (!sync_surface9(f, q.face[j].base, VRAM)) return FALSE;
    }
    if (s->levels > 1 && !generate_packet9(&q)) return FALSE;
    f->mip_filter[slot] &= ~AUTO_DIRTY9;
    return TRUE;
}
