/* Texture utilities exported by GLIDE.DLL and GLIDE2X.DLL only.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "texmem.h"
#include <stdlib.h>

// The caller owns the allocation and releases it with MSVCRT free.
uint16_t *WINAPI guTexCreateColorMipMap(void)
{
    return gu_color_mips(malloc(GU_COLOR_TEXELS * sizeof(uint16_t)));
}

static GuMemory gu;
static unsigned mp_image[2] = {GU_NONE, GU_NONE}, mp_function;

void WINAPI guMPInit(void)
{
    mp_image[0] = mp_image[1] = GU_NONE;
    mp_function = 0;
}

void WINAPI guTexMemReset(void)
{
    // Newly allocated textures may reuse the same numerical handles.
    guMPInit();
    for (unsigned i = 0; i < 2; ++i) {
        g.state.image[i].handle = 0;
        gu.used[i] = gu.next_ncc[i] = 0;
    }
    // Invalidate previously returned info pointers. The TMU bytes and
    // the last applied sampler remain, just as for direct grTex calls.
    memset(gu.info, 0, gu.count * sizeof *gu.info);
    gu.count = 0;
}

unsigned WINAPI guTexMemQueryAvail(unsigned unit)
{
    return valid_unit(unit) ? MEM_BYTES - gu.used[unit] : 0;
}

unsigned WINAPI guTexGetCurrentMipMap(unsigned unit)
{
    // Internally use zero for no handle. The public index starts at 0.
    return valid_unit(unit) ? g.state.image[unit].handle - 1u : GU_NONE;
}

GuMipMap *WINAPI guTexGetMipMapInfo(unsigned id)
{
    return id < gu.count ? gu.info + id : NULL;
}

unsigned WINAPI guTexAllocateMemory(unsigned unit, BYTE mask, int width, int height,
                                     int format, int mode, int small_lod, int large_lod, int aspect,
                                     int wrap_s, int wrap_t, int min_filter, int mag_filter,
                                     float bias, BOOL blend)
{
    if (!valid_unit(unit) || bias != bias) return GU_NONE;
    GuMipMap m = {.valid=TRUE, .width=width, .height=height, .aspect=aspect,
                  .format=format, .mode=mode, .mag=mag_filter, .min=min_filter,
                  .wrap_s=wrap_s, .wrap_t=wrap_t, .bias=glide_bias(0, bias) >> 2,
                  .small=small_lod, .large=large_lod, .unit=unit, .mask=mask, .blend=!!blend};
    return gu_allocate(&gu, m);
}

BOOL WINAPI guTexChangeAttributes(unsigned id, int width, int height, int format, int mode,
                                   int small_lod, int large_lod, int aspect, int wrap_s, int wrap_t,
                                   int min_filter, int mag_filter)
{
    if (id >= gu.count) return FALSE;
    GuMipMap m = gu.info[id];
    if (width != -1) m.width = width;
    if (height != -1) m.height = height;
    if (format != -1) m.format = format;
    if (mode != -1) m.mode = mode;
    if (small_lod != -1) m.small = small_lod;
    if (large_lod != -1) m.large = large_lod;
    if (aspect != -1) m.aspect = aspect;
    if (wrap_s != -1) m.wrap_s = wrap_s;
    if (wrap_t != -1) m.wrap_t = wrap_t;
    if (min_filter != -1) m.min = min_filter;
    if (mag_filter != -1) m.mag = mag_filter;
    Layout l;
    if (!gu_fits(gu.slot + id, &m, &l)) return FALSE;
    gu_words(&m, gu.slot[id].start);
    gu.info[id] = m;
    return TRUE;
}

void WINAPI guTexDownloadMipMap(unsigned id, const void *data, const NccTable *table)
{
    GuMipMap *m = guTexGetMipMapInfo(id);
    Layout l;
    if (!m || !data || !gu_fits(gu.slot + id, m, &l) || !valid_unit(m->unit)) return;
    // data is metadata for guTexGetMipMapInfo only. Applications can
    // dispose of both source buffers as soon as this call returns.
    m->data = data;
    if (is_ncc(l.format) && table) memcpy(&m->ncc, table, sizeof m->ncc);
    Texture2 texture = {m->small, m->large, m->aspect, m->format, data};
    grTexDownloadMipMap(m->unit, gu.slot[id].start, m->mask, &texture);
}

void WINAPI guTexDownloadMipMapLevel(unsigned id, int lod, const void **data)
{
    GuMipMap *m = guTexGetMipMapInfo(id);
    Layout l;
    if (!m || !data || !*data || !gu_fits(gu.slot + id, m, &l) || !valid_unit(m->unit) ||
        lod < m->large || lod > m->small) return;
    const Mip *level = l.level + (lod - m->large);
    unsigned bytes = level->row * level->height;
    if (level->offset != ABSENT_MIP)
        write_texels(m->unit, gu.slot[id].start + level->offset, bytes, *data);
    // Host input is packed and includes the other parity. Even an
    // omitted level consumes its texels, but no TMU padding.
    *data = (const BYTE *)*data + bytes;
}

static void gu_ncc(unsigned unit, const NccTable *ncc)
{
    for (unsigned i = 0; i < 2; ++i) {
        unsigned k = 0;
        while (k < 12 && banks[unit].ncc[i].words[k] == ncc->packed[k]) ++k;
        if (k == 12) {
            choose_ncc(unit, i);
            return;
        }
    }
    unsigned index = gu.next_ncc[unit];
    gu.next_ncc[unit] ^= 1;
    upload_table(unit, index, ncc, 0, 11);
    choose_ncc(unit, index);
}

void WINAPI guTexSource(unsigned id)
{
    const GuMipMap *m = guTexGetMipMapInfo(id);
    Layout l;
    if (!m || !gu_fits(gu.slot + id, m, &l) || !valid_unit(m->unit)) return;
    unsigned unit = m->unit;
    if (is_ncc(l.format)) gu_ncc(unit, &m->ncc);
    grTexClampMode(unit, m->wrap_s, m->wrap_t);
    grTexFilterMode(unit, m->min, m->mag);
    grTexMipMapMode(unit, m->mode, m->blend);
    grTexLodBiasValue(unit, glide_lod(m->bias << 2));
    Texture2 texture = {m->small, m->large, m->aspect, m->format, NULL};
    grTexSource(unit, gu.slot[id].start, m->mask, &texture);
    g.state.image[unit].handle = id + 1;
}
