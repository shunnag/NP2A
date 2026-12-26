/* A Glide state contains no D3D object, vertex pointer or texture pointer.
 * Keep the Glide 2 representation inside the application's opaque storage.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef struct {
    uint32_t magic;
    BYTE fields[offsetof(State, layout)];
    unsigned large, small, aspect, format, mask;
} SavedState;

#ifdef RS_GLIDE3
enum { STATE_MAGIC = 0x33534752 };
#else
enum { STATE_MAGIC = 0x32534752 };
_Static_assert(sizeof(SavedState) <= 312, "Glide 2 state ABI");
#endif

void WINAPI grGlideGetState(void *out)
{
    if (!g.dev || !out) return;
    const State *s = &g.state;
    SavedState saved = {.magic = STATE_MAGIC};
    memcpy(saved.fields, s, sizeof saved.fields);
    if (s->bound) {
        saved.large = s->layout.large;
        saved.small = s->layout.small;
        saved.aspect = s->layout.aspect;
        saved.format = s->layout.format;
        saved.mask = s->layout.mask;
    }
    memcpy(out, &saved, sizeof saved);
}

void WINAPI grGlideSetState(const void *in)
{
    if (!g.dev || g.locked || !in) return;
    SavedState saved;
    memcpy(&saved, in, sizeof saved);
    if (saved.magic != STATE_MAGIC) return;
    State s = {0};
    memcpy(&s, saved.fields, sizeof saved.fields);
    if (s.width != g.state.width || s.height != g.state.height || s.order != g.state.order ||
        s.origin > 1 || s.left > s.width || s.right > s.width || s.top > s.height ||
        s.bottom > s.height || s.test > 7 || s.compare > 7 || s.bias < -32768 || s.bias > 32767) return;
#ifdef RS_GLIDE3
    if (s.transform.clip > 1 || !layout_fits3(&s.transform.layout, 65536)) return;
#endif
    if (saved.mask) {
        // Always reconstruct derived offsets from checked dimensions.
        Texture2 desc = {saved.small, saved.large, saved.aspect, saved.format, NULL};
        unsigned size = mip_layout(&s.layout, &desc, saved.mask);
        if (!size || s.address > MEM_BYTES - size) return;
        s.bound = TRUE;
    }
    invalidate();
    g.state = s;
    g.texture_dirty = TRUE;
#ifdef RS_GLIDE3
    g.chain.count = 0;
#endif
}
