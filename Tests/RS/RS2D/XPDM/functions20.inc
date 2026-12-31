// DDI 9 shader model 2 and 3. Copy words while the DP2 stream is pinned.
// Neither DEF data nor comment payloads consume executable space.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL vs_code20(VertexFunction20 *s, const BYTE *p, unsigned bytes, BOOL allow_2x)
{
    if (bytes < 8) return FALSE;
    DWORD model = wide(p);
    BOOL sm3 = model == RS8_VS30, commands = FALSE;
    if (!sm3 && model != RS8_VS20 && model != RS8_VS2X) return FALSE;
    unsigned limit = sm3 ? RS8_VS30_WORDS : RS8_VS20_WORDS;
    unsigned inputs = 0;
    p += 4;
    bytes -= 4;
    while (bytes >= 4) {
        unsigned t = wide(p);
        if (t == 0xffff) {
            if (bytes != 4) return FALSE;
            // Keep the instruction table off the kernel stack. The host
            // independently performs the same validation before drawing.
            RS8VS20Program *check = EngAllocMem(0, sizeof(*check), 0x32465352);
            if (!check) return FALSE;
            int mode = sm3 ? RS8_VS30_MODE : model == RS8_VS2X;
            BOOL ok = rs8_vs20_decode_mode(check, s->words, s->count, inputs, mode);
            // Direct3D 9 on NT5 rewrites vs_2_x to 0xfffe0200 before
            // CREATE_FUNC9, retaining r31, p0 and the flow instructions.
            // Keep ordinary vs_2_0 on its original register path.
            if (!ok && allow_2x && model == RS8_VS20) {
                ok = rs8_vs20_decode_mode(check, s->words, s->count, inputs, 1);
                if (ok) model = RS8_VS2X;
            }
            if (ok && sm3) s->sampled = check->output.sampled;
            EngFreeMem(check);
            if (ok) s->base.shader.code.size = model;
            return ok;
        }
        unsigned n = (1 + ((t >> 24) & 15)) * 4;
        if ((t & 0x8000ffffu) == 0xfffe) {
            n = (1 + (t >> 16)) * 4;
            if (n > bytes) return FALSE;
        } else if (n > bytes) return FALSE;
        else if (t == 0x0200001f) {
            unsigned dest = wide(p + 8);
            if (commands) return FALSE;
            if (sm3 && rs8_sm2_bank(dest) != 1) {
                if (n / 4 > limit - s->count) return FALSE;
                vertex_copy8(s->words + s->count, p, n);
                s->count += n / 4;
            } else {
                if (!vs_semantic9(s->base.semantic, wide(p + 4), dest)) return FALSE;
                inputs |= 1u << (dest & 0x7ff);
            }
        } else if (t == 0x05000051) {
            unsigned d = wide(p + 4), k = d & 255;
            if ((d & ~255u) != 0xa00f0000u) return FALSE;
            vertex_copy8(s->initial.bits[k], p + 8, 16);
            s->defined[k / 32] |= 1u << (k % 32);
            s->base.local_constants = TRUE;
        } else if (t == 0x05000030) {
            unsigned d = wide(p + 4), k = d & 15;
            if ((d & ~15u) != 0xf00f0000u) return FALSE;
            vertex_copy8(s->integers[k], p + 8, 16);
            s->defined_i |= 1u << k;
        } else if (t == 0x0200002f) {
            unsigned d = wide(p + 4), k = d & 15;
            if ((d & ~15u) != 0xe00f0800u) return FALSE;
            unsigned mask = 1u << k;
            s->booleans = (s->booleans & ~mask) | (wide(p + 8) ? mask : 0);
            s->defined_b |= mask;
        } else {
            commands = TRUE;
            if (n / 4 > limit - s->count) return FALSE;
            vertex_copy8(s->words + s->count, p, n);
            s->count += n / 4;
        }
        p += n;
        bytes -= n;
    }
    return FALSE;
}

static BOOL vertex_maps30(Frame *f, VertexFunction20 *s, RS8VS30Header *header)
{
    for (unsigned i = 2; i < RS8_VS30_PAGES; ++i)
        header->more[i-2] = address8(s->words + i * RS8_VS20_PAGE);
    for (unsigned i = 0; i < RS8_VS30_SAMPLERS; ++i) {
        unsigned type = (s->sampled >> (4*i)) & 15;
        if (!type) continue;
        unsigned j = RS8_PS20_SAMPLERS + i, index = j - RS8_PS14_SAMPLERS;
        DWORD key = f->tex20[index];
        unsigned slot = key ? *image_link8(f, key) : 0;
        if (!slot || !f->images[--slot].levels ||
            !!f->cube[slot] != (type == 3) || !!f->volume_depth[slot] != (type == 4))
            return FALSE;
        if ((f->mip_filter[slot] & AUTO_DIRTY9) && !generate9(f, slot)) return FALSE;
        RS8Stage *stage = &header->stages[i];
        *stage = f->sampler20[index];
        rs8_set_sampler(stage, f->border[j], f->linearize[j]);
        rs8_set_levels(stage, f->lod_bias[j], f->max_level[j]);
        if (type == 3) header->maps[i] = address8(&f->cube[slot]->map);
        else if (type == 4) {
            RS8Volume *volume = &f->volume_map[j];
            volume->image = f->images[slot];
            volume->depth = f->volume_depth[slot];
            volume->address_w = f->address_w[j] ? f->address_w[j] : 1;
            volume->border = f->border[j];
            header->maps[i] = address8(volume);
        } else header->maps[i] = address8(&f->images[slot]);
    }
    return TRUE;
}

static const void *constants20(Frame *f, VertexFunction20 *s)
{
    RS8VS20Header h;
    h.words = s->count;
    h.address[0] = address8(s->words);
    h.address[1] = address8(s->words + RS8_VS20_PAGE);
    h.booleans = s->booleans;
    for (unsigned j = 0; j < 16; ++j) {
        unsigned mask = 1u << j;
        if (!(s->defined_b & mask) && f->vs_bool[j]) h.booleans |= mask;
        vertex_copy8(h.integers[j], s->defined_i & mask ? s->integers[j] : f->vs_int[j], 16);
    }
    if (s->base.shader.code.size == RS8_VS30) {
        RS8VS30Header full = {.base=h};
        if (!vertex_maps30(f, s, &full)) return NULL;
        vertex_copy8(s->base.shader.code.code, &full, sizeof full);
    } else vertex_copy8(s->base.shader.code.code, &h, sizeof h);
    if (!s->base.local_constants) return &f->constants20;
    vertex_copy8(&f->local_vs20, &f->constants20, sizeof f->local_vs20);
    for (unsigned j = 0; j < RS8_VS20_CONSTANTS / 32; ++j) {
        for (unsigned bits = s->defined[j]; bits; bits &= bits - 1) {
            unsigned i = j * 32 + __builtin_ctz(bits);
            vertex_copy8(f->local_vs20.bits[i], s->initial.bits[i], 16);
        }
    }
    return &f->local_vs20;
}
