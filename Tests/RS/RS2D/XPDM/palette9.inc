// A palette handle and a texture handle are independent runtime IDs.
// Never follow lpPalette. The DP2 stream owns the association and the
// entries, including partial updates made before a texture is bound.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
typedef struct Palette9 {
    struct Palette9 *next;
    DWORD handle, color[256];
} Palette9;

enum { PALETTE_BUCKETS9 = 256, PALETTE_ALPHA9 = 0x2000 }; // DDRAWIPAL_ALPHA
typedef struct PaletteStore9 {
    Palette9 *bucket[PALETTE_BUCKETS9], *bound[RS8_HANDLES];
    BYTE opaque[RS8_HANDLES];
    unsigned count;
} PaletteStore9;

static DWORD *map_table9(DWORD);

static void free_palettes9(Frame *f)
{
    PaletteStore9 *s = f->palettes;
    if (!s) return;
    for (unsigned i = 0; i < PALETTE_BUCKETS9; ++i) {
        Palette9 *p = s->bucket[i];
        while (p) {
            Palette9 *next = p->next;
            EngFreeMem(p);
            p = next;
        }
    }
    EngFreeMem(s);
    f->palettes = NULL;
}

static Palette9 *palette9(Frame *f, DWORD key)
{
    if (!key) return NULL;
    // No extra allocations for devices that never use indexed textures.
    PaletteStore9 *s = f->palettes;
    if (!s) {
        s = EngAllocMem(FL_ZERO_MEMORY, sizeof(*s), 0x39535052);
        if (!s) return NULL;
        f->palettes = s;
    }
    unsigned bucket = (key * 0x9e3779b1u) >> 24;
    for (Palette9 *p = s->bucket[bucket]; p; p = p->next)
        if (p->handle == key) return p;
    // Bound kernel allocations even for a stream of unrelated DWORDs.
    if (s->count == RS8_HANDLES) return NULL;
    Palette9 *p = EngAllocMem(FL_ZERO_MEMORY, sizeof(*p), 0x394c5052);
    if (!p) return NULL;
    p->handle = key;
    // Unspecified entries in a Direct3D 9 palette default to white.
    for (unsigned i = 0; i < 256; ++i) p->color[i] = 0xffffffff;
    p->next = s->bucket[bucket];
    s->bucket[bucket] = p;
    ++s->count;
    return p;
}

static BOOL store_palette9(const RS8Image *image, const Palette9 *p, BOOL opaque)
{
    if (!rs8_index_bytes(image->format) || !rs8_image_valid(image, FB_SIZE, texture_end9())) return FALSE;
    DWORD address = image->offset[0] + rs8_pitch_at(image, 0) * image->height;
    DWORD *out = map_table9(address);
    if (!out) return FALSE;
    DWORD mask = opaque ? 0xff000000 : 0;
    for (unsigned i = 0; i < 256; ++i) out[i] = p ? p->color[i] | mask : 0xffffffff;
    return TRUE;
}

static BOOL set_palette9(Frame *f, const BYTE *data)
{
    DWORD key = wide(data), surface = wide(data + 8);
    unsigned slot = surface ? *image_link8(f, surface) : 0;
    if (!slot || !rs8_index_bytes(f->images[slot - 1].format)) return FALSE;
    Palette9 *p = palette9(f, key);
    if (key && !p) return FALSE;
    // The same palette can be used with different flags by different
    // surfaces. A8P8 takes alpha from the index plane in either case.
    BOOL opaque = !(wide(data + 4) & PALETTE_ALPHA9);
    if (!store_palette9(&f->images[slot - 1], p, opaque)) return FALSE;
    if (f->palettes) {
        f->palettes->bound[slot - 1] = p;
        f->palettes->opaque[slot - 1] = (BYTE)opaque;
    }
    return TRUE;
}

static BOOL update_palette9(Frame *f, const BYTE *data, DWORD left, DWORD *bytes)
{
    // D3DHAL_DP2UPDATEPALETTE has one header regardless of wStateCount.
    if (left < 8) return FALSE;
    unsigned start = word(data + 4), n = word(data + 6);
    if (!n || !allow(start, n, 256) || n * 4 > left - 8) return FALSE;
    Palette9 *p = palette9(f, wide(data));
    if (!p) return FALSE;
    // Direct3D 9.0c on NT5 passes PALETTEENTRY bytes unchanged
    // (red, green, blue, flags). The RS sampler consumes ARGB words.
    for (unsigned i = 0; i < n; ++i) {
        DWORD v = wide(data + 8 + i * 4);
        p->color[start + i] = (v & 0xff00ff00) | ((v & 255) << 16) | ((v >> 16) & 255);
    }
    *bytes = 8 + n * 4;
    PaletteStore9 *s = f->palettes;
    for (unsigned i = 0; i < f->used; ++i)
        if (s->bound[i] == p && !store_palette9(f->images + i, p, s->opaque[i])) return FALSE;
    return TRUE;
}
