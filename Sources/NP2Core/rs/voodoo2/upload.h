/* Voodoo2 dword uploads on the bus-owning CPU. No general MMIO mapping.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

// A manual FIFO publishes its data only at CMD_BUMP. A complete range
// must be empty on every target. Otherwise let the scalar writes handle
// holes, duplicates, partial progress and any automatic packet execution.
static inline bool v2_fifo_range(V2Fifo *q, unsigned first, unsigned end, bool publish)
{
    while (first < end) {
        unsigned bit = first & 31;
        unsigned n = end - first < 32 - bit ? end - first : 32 - bit;
        uint32_t mask = (UINT32_MAX >> (32 - n)) << bit;
        uint32_t *word = q->valid + first / 32;
        if (publish) *word |= mask;
        else if (*word & mask) return false;
        first += n;
    }
    return true;
}

static inline bool v2_upload(V2Card *cards, unsigned count, uint32_t address, const void *source,
                             unsigned bytes)
{
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
    return false;
#else
    if (!cards || !count || count > 2 || !source || ((address | bytes) & 3) ||
        bytes < 16 || bytes > 4096 - (address & 4095)) return false;
    unsigned off = address & 0xffffff, n = bytes / 4;
    bool fifo = off >= V2_CMD && off < V2_CMD + V2_SWIZZLE;
    if (!fifo && off < V2_TEX) return false;
    unsigned hit = v2_target_count(cards, count, address, true);
    if (!hit) return false;
    unsigned first = (off - V2_CMD) / 4;
    uint16_t *to[2] = {NULL, NULL};
    for (unsigned i = 0; i < count; ++i) {
        if (!(hit & (1u << i))) continue;
        V2Card *c = cards + i;
        if (v2_wait_for_flip(c, off)) return false;
        if (fifo) {
            V2Fifo *q = &c->fifo;
            if (!(c->pci & V2_PCI_FIFO) ||
                (c->reg[V2_INIT7/4] & (V2_EN | V2_MANUAL)) != (V2_EN | V2_MANUAL) ||
                first < q->read || first + n > q->capacity || (q->base & 3) ||
                q->base > 2 * V2_WORDS - (first + n) * 4 ||
                !v2_fifo_range(q, first, first + n, false)) return false;
            to[i] = c->frame + q->base / 2 + first * 2;
        } else {
            // One 4 KiB page cannot cross a TMU or mip level. A texture
            // can wrap its backing store even in the middle of that page.
            to[i] = v2_tex_target(c, off);
            uint16_t *last = v2_tex_target(c, off + bytes - 4);
            if (!to[i] || !last || last - to[i] != (bytes - 4) / 2) return false;
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        if (!to[i]) continue;
        memcpy(to[i], source, bytes);
        V2Card *c = cards + i;
        if (fifo) {
            v2_fifo_range(&c->fifo, first, first + n, true);
            c->fifo.writes += n;
            c->fifo.stored += n;
        } else {
            c->downloads += n * 2;
        }
    }
    return true;
#endif
}
