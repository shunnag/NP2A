/* A Glide state contains no D3D object, vertex pointer or texture pointer.
 * Keep the Glide 2 representation inside the application's opaque storage.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
// Use the old alignment padding for the LFB constants.
typedef struct { uint32_t address; uint8_t large, small, aspect, format, mask, lfb[3]; } SavedTexture;
_Static_assert(sizeof(SavedTexture) == 12, "Glide saved texture ABI");
// Only selector state is saved. Table contents live in the TMU just
// like palette entries. The selector can be set before binding a mip.
enum { SAVED_NCC = 0x80, SAVED_HANDLE = 0x40 };
typedef struct {
    uint32_t magic;
    BYTE fields[offsetof(State, image)];
    SavedTexture image[2];
#ifndef RS_GLIDE3
    uint32_t delta_rgb;
#endif
    SavedBases bases[2];
#ifdef RS_GLIDE3
    TexChroma tex_chroma[2];
    ND2Stipple stipple;
    GlideH5 h5;
    Pixel3 pixel;
#endif
} SavedState;

// Encode the flags in the tag so old opaque records retain every
// offset. Older tags decode to a back target with ARGB LFB writes.
// The Glide 2 / 3 discriminator (bit 24) is outside the flag field.
enum { SAVED_FRONT = 0x80000000u, SAVED_LFB_SHIFT = 27, SAVED_LINEAR = 1u << 26,
       SAVED_LIGHT = 1u << 25, SAVED_DELTA = 1u << 23, SAVED_BASES = 1u << 22,
       SAVED_ALPHA_SHIFT = 14, SAVED_ALPHA = 7u << SAVED_ALPHA_SHIFT };

#ifdef RS_GLIDE3
_Static_assert(sizeof(SavedState) < 512, "Glide 3 state probe size");
enum { STATE_MAGIC = 0x33544752, SAVED_PIXEL = 1u << 8, SAVED_RGBA = 1u << 9,
       SAVED_COMBINE = 1u << 10, SAVED_UMA = 1u << 11, SAVED_STIPPLE = 1u << 12, SAVED_TEXCHROMA = 1u << 13,
       SAVED_1555 = 1u << 24, SAVED_FILTER = 1u << 21, SAVED_MIP_DITHER = 1u << 20,
       SAVED_AA_SHIFT = 17, SAVED_ORDERED = AA_ALL << SAVED_AA_SHIFT };
#else
enum { STATE_MAGIC = 0x32544752 };
_Static_assert(sizeof(SavedState) <= 312, "Glide 2 state ABI");
#endif

void WINAPI grGlideGetState(void *out)
{
    if (!g.dev || !out) return;
    const State *s = &g.state;
    unsigned flags = (s->front ? SAVED_FRONT : 0) | (s->lfb << SAVED_LFB_SHIFT);
    if (s->texture_lighting) flags |= SAVED_LIGHT;
    flags |= s->aux_alpha << SAVED_ALPHA_SHIFT;
#ifdef RS_GLIDE3
    if (g.rgba) flags |= SAVED_RGBA;
    if (g.argb1555) flags |= SAVED_1555;
    if (s->unified) flags |= SAVED_UMA;
    if (g.video_filter) flags |= SAVED_FILTER;
    if (g.allow_mip_dither) flags |= SAVED_MIP_DITHER;
    flags |= g.ordered << SAVED_AA_SHIFT;
#endif
    SavedState saved = {.magic = STATE_MAGIC ^ flags};
    memcpy(saved.fields, s, sizeof saved.fields);
#ifndef RS_GLIDE3
    // Previous records end after image[]. Ignore any trailing bytes
    // unless the producer explicitly saved the RGB iterators.
    if (s->delta_rgb) {
        saved.magic ^= SAVED_DELTA;
        saved.delta_rgb = s->delta_rgb;
    }
#endif
    BOOL extended = FALSE;
    for (unsigned i = 0; i < 2; ++i) {
        const TextureSource *src = s->image + i;
        if (save_bases(saved.bases + i, &src->bases)) extended = TRUE;
        if (src->bound) {
            // A valid fragment may end at the last byte of a TMU.
            // Disabling multibase in that state leaves a pending
            // binding until the registers are re-enabled or replaced.
            if (!src->map.count) extended = TRUE;
            const Layout *l = &src->layout;
            saved.image[i] = (SavedTexture){src->address, l->large, l->small, l->aspect, l->format, l->mask, {0}};
#ifndef RS_GLIDE3
            // A 4 MiB bank leaves ten high bits for a utility ID.
            _Static_assert(MEM_BYTES == 1u << 22 && GU_HANDLES == 1024, "saved handle width");
            if (src->handle) {
                saved.image[i].address |= (src->handle - 1) << 22;
                saved.image[i].mask |= SAVED_HANDLE;
            }
#endif
        }
        if (s->ncc[i]) saved.image[i].mask |= SAVED_NCC;
    }
    if (s->lfb_alpha != 255 || s->lfb_depth) {
        saved.magic ^= SAVED_LINEAR;
        saved.image[0].lfb[0] = (BYTE)s->lfb_alpha;
        saved.image[0].lfb[1] = (BYTE)s->lfb_depth;
        saved.image[0].lfb[2] = (BYTE)(s->lfb_depth >> 8);
#ifdef RS_GLIDE3
        // Unit 1's spare bytes are shared with the separate 2.1 ABI.
        // Earlier Glide 3 records initialized unused bytes to zero.
        if (g.rgba) saved.image[1].lfb[0] = (BYTE)(s->lfb_depth >> 16);
#endif
    }
#ifdef RS_GLIDE3
    // Earlier states zero this spare byte. Store the disabled taps
    // so a record from a single-sample context enables all four.
    if (g.samples >= 4) saved.image[1].lfb[2] = (BYTE)(s->tbuffer ^ 15u);
    // Only a wide page uses the stencil constant. Older narrow
    // records have zero here, which means ADD for both equations.
    if (g.narrow_eq) saved.image[1].lfb[1] = (BYTE)(s->pixel.rgb_op | (s->pixel.alpha_op << 2));
#endif
#ifdef RS_GLIDE21
    saved.image[1].lfb[0] = (BYTE)g.lfb21.format;
    saved.image[1].lfb[1] = (BYTE)g.lfb21.origin;
    saved.image[1].lfb[2] = (BYTE)g.lfb21.bypass;
#endif
    if (extended) saved.magic ^= SAVED_BASES;
    size_t bytes = offsetof(SavedState, bases) + (extended ? sizeof saved.bases : 0);
#ifdef RS_GLIDE3
    // Append the two TMU ranges only when set. Older records end after
    // the textures or the optional multibase registers.
    for (unsigned i = 0; i < 2; ++i) {
        const TexChroma *key = s->tex_chroma + i;
        if (key->enabled || key->rgb.low || key->rgb.high) {
            saved.magic ^= SAVED_TEXCHROMA;
            memcpy(saved.tex_chroma, s->tex_chroma, sizeof saved.tex_chroma);
            bytes = offsetof(SavedState, stipple);
            break;
        }
    }
    // Glide saves the programmed word. Restoring the state reloads
    // that word. A whole-machine save instead preserves the live phase.
    if (g.stipple.mode) {
        saved.magic ^= SAVED_STIPPLE;
        saved.stipple = g.stipple;
        bytes = offsetof(SavedState, h5);
    }
    if (h5_active(&s->h5) || s->h5.constant[0] || s->h5.constant[1]) {
        saved.magic ^= SAVED_COMBINE;
        saved.h5 = s->h5;
        bytes = offsetof(SavedState, pixel);
    }
    if (g.wide_pixel) {
        saved.magic ^= SAVED_PIXEL;
        saved.pixel = s->pixel;
        saved.image[1].lfb[1] = s->lfb_stencil;
        bytes = sizeof saved;
    }
#endif
    memcpy(out, &saved, bytes);
}

void WINAPI grGlideSetState(const void *in)
{
    if (!g.dev || g.locked || !in) return;
    SavedState saved;
    memcpy(&saved, in, offsetof(SavedState, bases));
    unsigned flags = saved.magic ^ STATE_MAGIC;
    State s = {0};
#ifdef RS_GLIDE3
    if (g.samples >= 4 && saved.image[1].lfb[2] > 15) return;
    s.tbuffer = g.samples >= 4 ? saved.image[1].lfb[2] ^ 15u : 15u;
    if (!!(flags & SAVED_RGBA) != !!g.rgba) return;
    if (!!(flags & SAVED_1555) != !!g.argb1555) return;
    if (g.argb1555) s.aux_alpha = (flags >> SAVED_ALPHA_SHIFT) & 3;
    flags &= ~(SAVED_RGBA | SAVED_1555);
    if (flags & SAVED_PIXEL) {
        if (!g.wide_pixel) return;
        if (g.pp.EnableAutoDepthStencil) s.lfb_stencil = saved.image[1].lfb[1];
        Pixel3 *p = &s.pixel;
        memcpy(p, (const BYTE *)in + offsetof(SavedState, pixel), sizeof *p);
        if (p->stencil > !!g.pp.EnableAutoDepthStencil || !alpha_factor3(p->src) || !alpha_factor3(p->dst) ||
            p->rgb_op > 2 || p->alpha_op > 2 || (p->func | p->fail | p->zfail | p->pass) > 7 ||
            (p->ref | p->read | p->write) > 255) return;
        flags ^= SAVED_PIXEL;
    } else if (g.rgba) s.pixel = (Pixel3){.src=4, .func=7, .read=255};
    else if (g.narrow_eq) {
        unsigned ops = saved.image[1].lfb[1];
        if ((ops & 3) > 2 || (ops >> 2) > 2) return;
        s.pixel.rgb_op = ops & 3;
        s.pixel.alpha_op = ops >> 2;
    }
    if (flags & SAVED_UMA) {
        if (!g.ps14) return;
        s.unified = TRUE;
        flags ^= SAVED_UMA;
    }
#endif
    BOOL extended = !!(flags & SAVED_BASES);
    if (extended) {
        memcpy(saved.bases, (const BYTE *)in + offsetof(SavedState, bases), sizeof saved.bases);
        for (unsigned i = 0; i < 2; ++i)
            if (!restore_bases(tmu_window(&s, i), &s.image[i].bases, saved.bases + i)) return;
        flags ^= SAVED_BASES;
    }
#ifndef RS_GLIDE3
    if (flags & SAVED_DELTA) {
        if (saved.delta_rgb & ~(DELTA0 | 0xffffffu)) return;
        s.delta_rgb = saved.delta_rgb;
        flags ^= SAVED_DELTA;
    }
#endif
#ifdef RS_GLIDE3
    if (flags & SAVED_TEXCHROMA) {
        memcpy(s.tex_chroma, (const BYTE *)in + offsetof(SavedState, tex_chroma), sizeof s.tex_chroma);
        for (unsigned i = 0; i < 2; ++i)
            if (!tex_chroma_valid(s.tex_chroma[i]) ||
                (s.tex_chroma[i].enabled && (!g.tex_chroma || !valid_unit(i)))) return;
        flags ^= SAVED_TEXCHROMA;
    }
    if (flags & SAVED_COMBINE) {
        if (!g.glide_combine) return;
        memcpy(&s.h5, (const BYTE *)in + offsetof(SavedState, h5), sizeof s.h5);
        if (!h5_valid(&s.h5)) return;
        flags ^= SAVED_COMBINE;
    }
    ND2Stipple stipple = {0};
    if (flags & SAVED_STIPPLE) {
        memcpy(&stipple, (const BYTE *)in + offsetof(SavedState, stipple), sizeof stipple);
        if (!g.stipple_supported || !nd2_stipple_valid(stipple.mode)) return;
        flags ^= SAVED_STIPPLE;
    }
    BOOL smooth = !!(flags & SAVED_FILTER), dither = !!(flags & SAVED_MIP_DITHER);
    unsigned ordered = (flags & SAVED_ORDERED) >> SAVED_AA_SHIFT;
    flags &= ~(SAVED_FILTER | SAVED_MIP_DITHER | SAVED_ORDERED);
#endif
    if (g.glide_alpha) s.aux_alpha = (flags & SAVED_ALPHA) >> SAVED_ALPHA_SHIFT;
    flags &= ~SAVED_ALPHA;
    if (flags & (SAVED_LIGHT - 1)) return;
#ifdef RS_GLIDE21
    if (!nd2_lfb_size(saved.image[1].lfb[0]) ||
        saved.image[1].lfb[1] > 1 || saved.image[1].lfb[2] > 1) return;
#endif
    s.front = !!(flags & SAVED_FRONT);
    s.texture_lighting = !!(flags & SAVED_LIGHT);
    s.lfb = (flags >> SAVED_LFB_SHIFT) & 15;
    s.lfb_alpha = flags & SAVED_LINEAR ? saved.image[0].lfb[0] : 255;
    if (flags & SAVED_LINEAR) {
        s.lfb_depth = saved.image[0].lfb[1] | (saved.image[0].lfb[2] << 8);
#ifdef RS_GLIDE3
        if (g.rgba) s.lfb_depth |= (unsigned)saved.image[1].lfb[0] << 16;
#endif
    }
    memcpy(&s, saved.fields, sizeof saved.fields);
    int range = 32768;
#ifdef RS_GLIDE3
    if (g.wide_pixel) range = 0x800000;
#endif
    if (s.width != g.state.width || s.height != g.state.height || s.order != g.state.order ||
        s.origin > 1 || s.left > s.width || s.right > s.width || s.top > s.height ||
        s.bottom > s.height || s.test > 7 || s.compare > 7 || s.depth > 4 ||
        s.bias < -range || s.bias >= range || (s.front && !g.pages)) return;
#ifdef RS_GLIDE3
    if (s.mask > (g.rgba ? 15u : 1u) || s.transform.clip > 1 || !layout_fits3(&s.transform.layout, 65536)) return;
    if (g.narrow_eq && (!nd2_lfb_rgb_factor(s.src) || !nd2_lfb_rgb_factor(s.dst))) return;
    if ((s.chroma & 0xfc) || ((s.chroma & RANGE_ON) && !g.glide_range)) return;
#else
    if (s.chroma > KEY_ON) return;
#endif
    for (unsigned i = 0; i < 2; ++i) {
        const SavedTexture *img = saved.image + i;
        unsigned mask = img->mask & ~SAVED_NCC;
        unsigned start = img->address;
#ifndef RS_GLIDE3
        if (mask & SAVED_HANDLE) {
            mask &= ~SAVED_HANDLE;
            if (!mask) return;
            start &= MEM_BYTES - 1;
        }
#endif
        s.ncc[i] = !!(img->mask & SAVED_NCC);
        if (!mask) continue;
        if (!valid_unit(i)) return;
        // Always reconstruct derived offsets from checked dimensions.
        Texture2 desc = {img->small, img->large, img->aspect, img->format, NULL};
        TextureSource *src = s.image + i;
#ifdef RS_GLIDE3
        if (desc.large >= BIG_MIP && !g.big_textures) return;
#endif
        unsigned size = mip_layout(&src->layout, &desc, mask);
        TexSpan window = tmu_window(&s, i);
        if (!size || start >= window.bytes || (!extended && !texture_fits(window, start, size))) return;
        src->address = start;
        src->bound = TRUE;
        // An incomplete map has zero spans and cannot be sampled.
        texture_map(window, &src->map, &src->layout, start, &src->bases);
#ifndef RS_GLIDE3
        if (img->mask & SAVED_HANDLE) {
            unsigned id = img->address >> 22;
            // Never revive a freed ID. A snapshot still owns the raw
            // address and sampler settings, not the allocator itself.
            if (id < gu.count && gu.slot[id].start == start && gu.slot[id].unit == i &&
                gu.slot[id].mask == mask && size <= gu.slot[id].capacity) src->handle = id + 1;
        }
#endif
    }
    if (s.front != g.state.front && !end_scene()) return;
#ifdef RS_GLIDE3
    if ((stipple.mode || g.stipple.mode) && !set_stipple(stipple, TRUE)) return;
#endif
    invalidate();
    g.state = s;
    g.texture_dirty = TRUE;
#ifdef RS_GLIDE21
    g.lfb21.format = saved.image[1].lfb[0];
    g.lfb21.origin = saved.image[1].lfb[1];
    g.lfb21.bypass = saved.image[1].lfb[2];
#endif
#ifdef RS_GLIDE3
    g.chain.count = 0;
    g.allow_mip_dither = dither;
    g.ordered = ordered;
    video_smoothing(smooth);
#endif
}
