/* A Glide state contains no D3D object, vertex pointer or texture pointer.
 * Keep the Glide 2 representation inside the application's opaque storage.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef struct { uint32_t address; uint8_t large, small, aspect, format, mask; } SavedTexture;
typedef struct {
    uint32_t magic;
    BYTE fields[offsetof(State, image)];
    SavedTexture image[2];
} SavedState;

// Encode five flags in the tag so old opaque records retain every
// offset. Older tags decode to a back target with ARGB LFB writes.
// The Glide 2 / 3 discriminator (bit 24) is outside the flag field.
enum { SAVED_FRONT = 0x80000000u, SAVED_LFB_SHIFT = 27 };

#ifdef RS_GLIDE3
enum { STATE_MAGIC = 0x33544752 };
#else
enum { STATE_MAGIC = 0x32544752 };
_Static_assert(sizeof(SavedState) <= 312, "Glide 2 state ABI");
#endif

void WINAPI grGlideGetState(void *out)
{
    if (!g.dev || !out) return;
    const State *s = &g.state;
    unsigned flags = (s->front ? SAVED_FRONT : 0) | (s->lfb << SAVED_LFB_SHIFT);
    SavedState saved = {.magic = STATE_MAGIC ^ flags};
    memcpy(saved.fields, s, sizeof saved.fields);
    for (unsigned i = 0; i < 2; ++i) {
        const TextureSource *src = s->image + i;
        if (!src->bound) continue;
        const Layout *l = &src->layout;
        saved.image[i] = (SavedTexture){src->address, l->large, l->small, l->aspect, l->format, l->mask};
    }
    memcpy(out, &saved, sizeof saved);
}

void WINAPI grGlideSetState(const void *in)
{
    if (!g.dev || g.locked || !in) return;
    SavedState saved;
    memcpy(&saved, in, sizeof saved);
    unsigned flags = saved.magic ^ STATE_MAGIC;
    if (flags & ((1u << SAVED_LFB_SHIFT) - 1)) return;
    State s = {0};
    s.front = !!(flags & SAVED_FRONT);
    s.lfb = (flags >> SAVED_LFB_SHIFT) & 15;
    memcpy(&s, saved.fields, sizeof saved.fields);
    if (s.width != g.state.width || s.height != g.state.height || s.order != g.state.order ||
        s.origin > 1 || s.left > s.width || s.right > s.width || s.top > s.height ||
        s.bottom > s.height || s.test > 7 || s.compare > 7 || s.depth > 4 ||
        s.bias < -32768 || s.bias > 32767 || (s.front && !g.pages)) return;
#ifdef RS_GLIDE3
    if (s.transform.clip > 1 || !layout_fits3(&s.transform.layout, 65536)) return;
#endif
    for (unsigned i = 0; i < 2; ++i) {
        const SavedTexture *img = saved.image + i;
        if (!img->mask) continue;
        if (!valid_unit(i)) return;
        // Always reconstruct derived offsets from checked dimensions.
        Texture2 desc = {img->small, img->large, img->aspect, img->format, NULL};
        TextureSource *src = s.image + i;
        unsigned size = mip_layout(&src->layout, &desc, img->mask);
        if (!size || img->address > MEM_BYTES - size) return;
        src->address = img->address;
        src->bound = TRUE;
    }
    if (s.front != g.state.front && !end_scene()) return;
    invalidate();
    g.state = s;
    g.texture_dirty = TRUE;
#ifdef RS_GLIDE3
    g.chain.count = 0;
#endif
}
