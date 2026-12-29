/* Glide 2.x utility texture handles. Public Win32 records are separate
 * from the allocation bounds used by the adapter.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"
#include "ncc.h"
#include "lod.h"

enum { GU_HANDLES = 1024, GU_BANK = 2 * 1024 * 1024 };
#define GU_NONE UINT32_MAX

typedef struct {
    int32_t board, valid, width, height, aspect;
    const void *data;
    int32_t format, mode, mag, min, wrap_s, wrap_t;
    uint32_t lod_word, texture_word, bias;
    int32_t small, large, unit;
    uint32_t mask, base;
    int32_t blend;
    NccTable ncc;
} GuMipMap;

#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(GuMipMap) == 196 && offsetof(GuMipMap, ncc) == 84, "Win32 GrMipMapInfo");
#endif

typedef struct {
    unsigned unit, mask, start, capacity;
} GuAllocation;

typedef struct {
    unsigned count, used[2], next_ncc[2];
    GuAllocation slot[GU_HANDLES];
    GuMipMap info[GU_HANDLES];
} GuMemory;

// Allocate one packed RGB565 mip chain, including a single 1x1 texel.
// The public buffer never contains the alignment padding of TMU memory.
enum { GU_COLOR_TEXELS = ((1u << (2 * LOD_COUNT)) - 1) / 3 };

static inline uint16_t *gu_color_mips(uint16_t *base)
{
    if (!base) return NULL;
    static const uint16_t colors[] = {0xf800, 0x07e0, 0x001f, 0xffff, 0};
    uint16_t *dst = base;
    for (unsigned lod = 0, n = 1u << (2 * (LOD_COUNT - 1)); n; ++lod, n >>= 2) {
        uint16_t value = colors[lod % 5];
        for (unsigned i = 0; i < n; ++i) *dst++ = value;
    }
    return base;
}

static inline int gu_layout(Layout *l, const GuMipMap *m)
{
    if (!m->valid || m->width < 1 || m->width > 256 || m->height < 1 || m->height > 256 ||
        (unsigned)m->unit > 1 || (unsigned)m->mode > 2 || (unsigned)m->mag > 1 ||
        (unsigned)m->min > 1 || (unsigned)m->wrap_s > 1 || (unsigned)m->wrap_t > 1 ||
        (unsigned)m->blend > 1 || m->bias > 63) return 0;
    Texture2 texture = {m->small, m->large, m->aspect, m->format, NULL};
    return mip_layout(l, &texture, m->mask) != 0;
}

// The public base is where level 256 would have started. It can wrap
// modulo 2^32. Use the actual reservation for all reads and writes.
static inline void gu_words(GuMipMap *m, unsigned start)
{
    Texture2 all = {m->small, 0, m->aspect, m->format, NULL};
    Layout l;
    mip_layout(&l, &all, m->mask);
    unsigned first = m->large;
    if (l.level[first].offset == ABSENT_MIP) ++first;
    m->base = start - l.level[first].offset;
    unsigned range = m->mode ? m->small : m->large;
    unsigned shape = m->aspect < 3 ? (unsigned)(3-m->aspect)*2+1 : (unsigned)(m->aspect-3)*2;
    unsigned split = m->mask == 3 ? 0 : m->mask == 1 ? 2 : 3;
    if (m->blend && (m->mask & 2)) split |= 1;
    m->lod_word = (unsigned)m->large << 2 | range << 8 | m->bias << 12 | split << 18 | shape << 20;
    m->texture_word = 9u | (unsigned)m->min << 1 | (unsigned)m->mag << 2 |
                      (unsigned)(m->mode == 2) << 4 | (unsigned)m->wrap_s << 6 |
                      (unsigned)m->wrap_t << 7 | (unsigned)m->format << 8 | (unsigned)m->blend << 30;
}

static inline unsigned gu_allocate(GuMemory *mem, GuMipMap m)
{
    Layout l;
    if (mem->count >= GU_HANDLES || !gu_layout(&l, &m)) return GU_NONE;
    unsigned start = mem->used[m.unit];
    if (start < GU_BANK && l.bytes > GU_BANK - start) start = GU_BANK;
    if (start > MEM_BYTES - l.bytes) return GU_NONE;
    gu_words(&m, start);
    unsigned id = mem->count++;
    mem->slot[id] = (GuAllocation){m.unit, m.mask, start, l.bytes};
    mem->used[m.unit] = start + l.bytes;
    mem->info[id] = m;
    return id;
}

static inline int gu_fits(const GuAllocation *a, const GuMipMap *m, Layout *l)
{
    return a->unit == (unsigned)m->unit && a->mask == m->mask && gu_layout(l, m) &&
           l->bytes <= a->capacity;
}
