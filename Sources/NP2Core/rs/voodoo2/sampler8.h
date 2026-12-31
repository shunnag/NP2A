// Texture descriptors are consumed by vertex and pixel programs alike.
// Fetch into draw-local storage while the synchronous request is live.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

static bool rs8_program_map(ND2 *request, RS8PSMap *m, unsigned faces, bool volume)
{
    const RS8Stage *s = &m->stage;
    if (!rs8_address_valid(s) || s->mag < 1 || s->mag > 2 ||
        s->min < 1 || s->min > RS8_MIN_LIMIT || !rs8_mip_valid(s)) return false;
    _Static_assert(RS8_VOLUME_MAX <= 65535, "host sampler volume depth");
    m->sampling = 0;
    if (volume) {
        RS8Volume v;
        if (faces != 1 || !nd2_request(request, &v, sizeof v) ||
            !rs8_volume_valid(&v.image, v.depth, XPDM_HEAP, nd2_texture_end(request)) ||
            v.address_w < 1 || v.address_w > 5) return false;
        m->face[0] = v.image;
        m->depth = v.depth;
        m->address_w = v.address_w;
        m->border = v.border;
        return true;
    }
    m->depth = 0;
    if ((faces != 1 && faces != 6) || !nd2_request(request, m->face, (unsigned)sizeof(RS8Image) * faces))
        return false;
    for (unsigned k = 0; k < faces; ++k) {
        const RS8Image *im = m->face + k;
        if (!rs8_image_valid(im, XPDM_HEAP, nd2_texture_end(request))) return false;
        if (rs8_shadow_format(im->format) && (faces != 1 || rs8_tmu_active(s->color))) return false;
        if (faces == 6 && (rs8_index_bytes(im->format) || rs8_pair_format(im->format) || im->width != im->height ||
            im->width != m->face->width || im->levels != m->face->levels ||
            im->format != m->face->format)) return false;
    }
    return true;
}
