/* Glide 2.1, 2.x and 3 fragmented texture memory.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"

// grTexSource owns the first register. Retain the other three even
// while disabled. Zero means unset so address zero is encoded as one.
typedef struct {
    unsigned next[3], enabled;
} TexBases;

// Six additional TMU registers and two enables must fit in the
// remaining 20 bytes of a 312-byte Glide 2 state. No guest pointers.
typedef struct { uint8_t value[3][3], enabled; } SavedBases;
_Static_assert(sizeof(SavedBases) == 10 && MEM_BYTES < (1u << 24), "saved texture registers");

static inline int save_bases(SavedBases *out, const TexBases *b)
{
    out->enabled = b->enabled;
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 3; ++j) out->value[i][j] = b->next[i] >> (8*j);
    return b->enabled || b->next[0] || b->next[1] || b->next[2];
}

static inline int restore_bases(TexBases *b, const SavedBases *saved)
{
    if (saved->enabled > 1) return 0;
    TexBases next = {.enabled = saved->enabled};
    for (unsigned i = 0; i < 3; ++i) {
        const uint8_t *v = saved->value[i];
        unsigned n = v[0] | (v[1] << 8) | (v[2] << 16);
        if (n > MEM_BYTES || (n && ((n-1) & 7))) return 0;
        next.next[i] = n;
    }
    *b = next;
    return 1;
}

typedef struct { unsigned start, bytes; } TexSpan;
typedef struct {
    TexSpan span[4];
    unsigned count;
} TexMap;

static inline unsigned texture_fragment(unsigned lod)
{
    return lod < 3 ? lod : 3;
}

static inline int fragment_fits(unsigned start, unsigned bytes)
{
    const unsigned bank = 2u * 1024 * 1024;
    return !(start & 7) && start < MEM_BYTES && bytes && bytes <= bank - start % bank;
}

// The descriptor may cover one fragment or the whole mip chain.
static inline int fragment_address(const Layout *l, unsigned range, unsigned start)
{
    unsigned bytes = 0;
    for (unsigned i = 0; i < l->count; ++i) {
        const Mip *m = l->level + i;
        if (m->offset != ABSENT_MIP && texture_fragment(l->large + i) == range)
            bytes += mip_footprint(m->width, m->height, color_bytes(l->format));
    }
    return fragment_fits(start, bytes);
}

// Derive an ordered sequence of occupied spans. The compact offsets
// in Layout still describe the selected parity, including its padding.
// A partially programmed set of registers is legal between calls, but
// cannot be sampled until every required fragment has a valid span.
static inline int texture_map(TexMap *out, const Layout *l, unsigned start, const TexBases *bases)
{
    out->count = 0;
    if (!l->bytes || l->bytes > MEM_BYTES) return 0;
    if (!bases->enabled) {
        if (start > MEM_BYTES - l->bytes) return 0;
        out->span[0] = (TexSpan){start, l->bytes};
        out->count = 1;
        return 1;
    }
    unsigned count = 0, last = 4;
    for (unsigned i = 0; i < l->count; ++i) {
        const Mip *m = l->level + i;
        if (m->offset == ABSENT_MIP) continue;
        unsigned region = texture_fragment(l->large + i);
        if (region != last) {
            if (region && !bases->next[region-1]) return 0;
            unsigned a = region ? bases->next[region-1] - 1 : start;
            out->span[count++] = (TexSpan){a, 0};
            last = region;
        }
        out->span[count-1].bytes += mip_footprint(m->width, m->height, color_bytes(l->format));
    }
    for (unsigned i = 0; i < count; ++i)
        if (!fragment_fits(out->span[i].start, out->span[i].bytes)) return 0;
    out->count = count;
    return count != 0;
}

static inline unsigned mip_memory_address(const TexMap *map, unsigned offset)
{
    for (unsigned i = 0; i < map->count; ++i) {
        if (offset < map->span[i].bytes) return map->span[i].start + offset;
        offset -= map->span[i].bytes;
    }
    return ABSENT_MIP;
}

static inline int texture_overlap(const TexMap *map, unsigned start, unsigned end)
{
    for (unsigned i = 0; i < map->count; ++i) {
        TexSpan s = map->span[i];
        if (s.start < end && start < s.start + s.bytes) return 1;
    }
    return 0;
}

static inline int texture_same_map(const TexMap *a, const TexMap *b)
{
    if (a->count != b->count) return 0;
    for (unsigned i = 0; i < a->count; ++i)
        if (a->span[i].start != b->span[i].start || a->span[i].bytes != b->span[i].bytes) return 0;
    return 1;
}
