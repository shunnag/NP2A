/* Win32 caller's view of texture handles. Check both the public
 * register fields and the packed cursor for split mipmaps.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdlib.h>

typedef struct {
    int board, valid, width, height, aspect;
    const void *pixels;
    int format, mode, mag, min, clamp_s, clamp_t;
    unsigned lod, texture, bias;
    int small, large, unit;
    unsigned mask, base;
    BOOL blend;
    DWORD ncc[28];
} HandleInfo;
_Static_assert(sizeof(HandleInfo) == 196, "32-bit GrMipMapInfo");

API(unsigned, guTexAllocateMemory, unsigned, BYTE, int, int, int, int, int, int, int,
    int, int, int, int, float, BOOL);
API(BOOL, guTexChangeAttributes, unsigned, int, int, int, int, int, int, int, int, int, int, int);
API(HandleInfo *, guTexGetMipMapInfo, unsigned);
API(unsigned, guTexGetCurrentMipMap, unsigned);
API(unsigned, guTexMemQueryAvail, unsigned);
API(void, guTexMemReset, void);
API(void, guTexDownloadMipMap, unsigned, const void *, const void *);
API(void, guTexDownloadMipMapLevel, unsigned, int, const void **);
API(void, guTexSource, unsigned);
API(WORD *, guTexCreateColorMipMap, void);

// Two successive calls must give the application independent, writable
// allocations. Check each packed level before uploading the entire chain.
static BOOL color_mip_map(void)
{
    static const WORD pixel[] = {0xf800, 0x07e0, 31, 65535, 0, 0xf800, 0x07e0, 31, 65535};
    WORD *a = guTexCreateColorMipMap();
    WORD *b = guTexCreateColorMipMap();
    BOOL ok = a && b && a != b;
    if (ok) {
        a[0] = a[87380] = 0;
        unsigned pos = 0;
        for (unsigned lod = 0; lod < 9; ++lod) {
            unsigned side = 256u >> lod;
            for (unsigned i = 0; i < side * side; ++i)
                if (b[pos++] != pixel[lod]) ok = FALSE;
        }
        guTexMemReset();
        unsigned id = guTexAllocateMemory(0, 3, 256, 256, RGB565, 1, 8, 0, 3, 0, 0, 0, 0, 0.f, FALSE);
        ok = ok && !id && guTexMemQueryAvail(0) == 4194304 - 174768;
        if (ok) {
            guTexDownloadMipMap(id, b, NULL);
            const HandleInfo *info = guTexGetMipMapInfo(id);
            ok = info && info->pixels == b;
        }
        guTexMemReset();
    }
    if (a != b) free(b);
    free(a);
    return ok;
}

static unsigned file_handle(const FileInfo *f, unsigned unit, unsigned mask)
{
    return guTexAllocateMemory(unit, mask, f->width, f->height, f->format, 0,
                               f->small, f->large, f->aspect, 0, 0, 0, 0, 0.f, FALSE);
}

static BOOL file_texture(const FileInfo *f)
{
    if (f != sample) {
        unsigned id = file_handle(f, 0, 3);
        if (id == ~0u) return FALSE;
        guTexDownloadMipMap(id, f->pixels, f->table);
        guTexSource(id);
        const HandleInfo *p = guTexGetMipMapInfo(id);
        return p && p->pixels == f->pixels && guTexGetCurrentMipMap(0) == id &&
               ((f->format != YIQ422 && f->format != AYIQ8422) || p->ncc[18] == f->table[18]);
    }

    if (!color_mip_map()) return FALSE;
    unsigned available = guTexMemQueryAvail(0), other = guTexMemQueryAvail(1);
    if (available != 4194304 || guTexMemQueryAvail(2) || guTexGetCurrentMipMap(0) != ~0u ||
        guTexGetMipMapInfo(0) || file_handle(f, 0, 0) != ~0u || file_handle(f, 2, 3) != ~0u) return FALSE;
    for (unsigned mask = 1; mask <= 2; ++mask) {
        unsigned id = file_handle(f, 0, mask);
        const void *pos = f->pixels;
        if (id != mask-1) return FALSE;
        for (int lod = 6; lod <= 8; ++lod) {
            guTexDownloadMipMapLevel(id, lod, &pos);
            if (pos != f->pixels + (lod == 6 ? 16 : lod == 7 ? 20 : 22)) return FALSE;
        }
        guTexDownloadMipMapLevel(id, 9, &pos);
        if (pos != f->pixels + 22) return FALSE;
    }
    unsigned id = file_handle(f, 0, 3);
    if (id != 2 || guTexMemQueryAvail(0) != available - 64 || guTexMemQueryAvail(1) != other) return FALSE;
    // Start with a black allocation. The following rendering checks
    // must see the texels submitted through the single-level API.
    static const BYTE blank[22];
    guTexDownloadMipMap(id, blank, NULL);
    const void *source = f->pixels;
    guTexDownloadMipMapLevel(id, 6, &source);
    if (source != f->pixels + 16) return FALSE;
    const HandleInfo *p = guTexGetMipMapInfo(id);
    if (!p || !p->valid || p->unit || p->board || p->pixels != blank || p->width != 4 || p->height != 2 ||
        p->large != 6 || p->small != 8 || p->aspect != 2 || p->mask != 3 || p->format != RGB565 ||
        p->base != 32u-87360u || p->texture != 0xa09 || p->lod != 0x300618) return FALSE;
    if (!guTexChangeAttributes(id,-1,-1,-1,2,-1,-1,-1,1,1,1,1) ||
        p->texture != 0xadf || p->lod != 0x300818 || p->pixels != blank ||
        guTexChangeAttributes(id,8,4,-1,-1,-1,5,-1,-1,-1,-1,-1) ||
        p->width != 4 || p->large != 6 ||
        !guTexChangeAttributes(id,-1,-1,-1,0,-1,-1,-1,0,0,0,0)) return FALSE;
    guTexSource(id);
    BYTE state[313];
    state[312] = 0x65;
    grGlideGetState(state);
    if (state[312] != 0x65 || guTexGetCurrentMipMap(0) != id) return FALSE;
    guTexSource(0);
    guTexSource(~0u);
    if (guTexGetCurrentMipMap(0) != 0) return FALSE;
    if (other) {
        unsigned another = file_handle(f, 1, 3);
        if (another != 3 || guTexMemQueryAvail(1) != other - 32) return FALSE;
        guTexDownloadMipMap(another, f->pixels, NULL);
        guTexSource(another);
        if (guTexGetCurrentMipMap(1) != another || guTexGetCurrentMipMap(0) != 0) return FALSE;
    }
    grGlideSetState(state);
    return guTexGetCurrentMipMap(0) == id && guTexGetCurrentMipMap(1) == ~0u;
}
