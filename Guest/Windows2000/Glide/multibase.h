/* Glide 2.1, 2.x and 3 fragmented texture memory.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"

// Each TMU normally addresses its own four MiB. In Glide 3 UMA
// mode both address the same eight MiB starting at physical zero.
// Decoded images always retain physical spans, even when the game
// switches back to separate address spaces.
typedef struct { unsigned start, bytes; } TexSpan;

static inline TexSpan texture_window(unsigned unit, unsigned shared)
{
    if (unit > 1) return (TexSpan){0, 0};
    return shared ? (TexSpan){0, 2*MEM_BYTES} : (TexSpan){unit*MEM_BYTES, MEM_BYTES};
}

static inline int texture_fits(TexSpan window, unsigned start, unsigned bytes)
{
    return bytes && bytes <= window.bytes && start <= window.bytes - bytes;
}

// grTexSource owns the first register. Retain the other three even
// while disabled. Zero means unset so address zero is encoded as one.
typedef struct {
    unsigned next[3], enabled;
} TexBases;

// Six additional TMU registers and two enables must fit in the
// remaining 20 bytes of a 312-byte Glide 2 state. No guest pointers.
typedef struct { uint8_t value[3][3], enabled; } SavedBases;
_Static_assert(sizeof(SavedBases) == 10 && 2*MEM_BYTES < (1u << 24), "saved texture registers");

static inline int save_bases(SavedBases *out, const TexBases *b)
{
    out->enabled = b->enabled;
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 3; ++j) out->value[i][j] = b->next[i] >> (8*j);
    return b->enabled || b->next[0] || b->next[1] || b->next[2];
}

static inline int restore_bases(TexSpan window, TexBases *b, const SavedBases *saved)
{
    if (saved->enabled > 1) return 0;
    TexBases next = {.enabled = saved->enabled};
    for (unsigned i = 0; i < 3; ++i) {
        const uint8_t *v = saved->value[i];
        unsigned n = v[0] | (v[1] << 8) | (v[2] << 16);
        if (n > window.bytes || (n && ((n-1) & 7))) return 0;
        next.next[i] = n;
    }
    *b = next;
    return 1;
}

typedef struct {
    TexSpan span[4];
    unsigned count;
} TexMap;

static inline unsigned texture_fragment(unsigned lod)
{
    return lod < 3 ? lod : 3;
}

static inline int fragment_fits(TexSpan window, unsigned start, unsigned bytes)
{
    const unsigned bank = 2u * 1024 * 1024;
    return !(start & 7) && texture_fits(window, start, bytes) &&
           (window.bytes > MEM_BYTES || bytes <= bank - start % bank);
}

// The descriptor may cover one fragment or the whole mip chain.
static inline int fragment_address(TexSpan window, const Layout *l, unsigned range, unsigned start)
{
    unsigned bytes = 0;
    for (unsigned i = 0; i < l->count; ++i) {
        const Mip *m = l->level + i;
        if (m->offset != ABSENT_MIP && texture_fragment(l->large + i) == range)
            bytes += m->footprint;
    }
    return fragment_fits(window, start, bytes);
}

// Derive an ordered sequence of occupied spans. The compact offsets
// in Layout still describe the selected parity, including its padding.
// A partially programmed set of registers is legal between calls, but
// cannot be sampled until every required fragment has a valid span.
static inline int texture_map(TexSpan window, TexMap *out, const Layout *l, unsigned start,
                              const TexBases *bases)
{
    out->count = 0;
    if (!l->bytes || l->bytes > window.bytes) return 0;
    if (!bases->enabled) {
        if (!texture_fits(window, start, l->bytes)) return 0;
        out->span[0] = (TexSpan){window.start + start, l->bytes};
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
        out->span[count-1].bytes += m->footprint;
    }
    for (unsigned i = 0; i < count; ++i) {
        if (!fragment_fits(window, out->span[i].start, out->span[i].bytes)) return 0;
        out->span[i].start += window.start;
    }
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
