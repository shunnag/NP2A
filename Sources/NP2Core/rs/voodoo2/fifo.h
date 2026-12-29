/* Off-screen command FIFO, 3Dfx Voodoo2 1.16 §§5.60–66, 11.2–3.
 * Included after v2_issue: a packet cannot write the transport itself.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_FIFO_H
#define RS_V2_FIFO_H

/* The physical store lives in the card's 4 MiB, above both colour
   surfaces and Z. Only publication metadata lives outside the board. */
static uint32_t v2_command(const V2Card *c, unsigned offset)
{
    const V2Fifo *q = &c->fifo;
    unsigned i = q->base / 2 + 2 * (q->read + offset);
    return c->frame[i] | ((uint32_t)c->frame[i+1] << 16);
}

#include "setup.h"

/* §11.3.8. CVG producers store the low 25 bits of the mapped address.
   Space selects the port. Each transfer writes a dword with format-specific masks.
   Preflight the whole span before touching a target. A failed download
   must not leave half a texture in the next triangle's source. */
static bool v2_download(V2Card *c, unsigned space, unsigned count)
{
    uint32_t address = v2_command(c, 1);
    if (address & ~0x01fffffcu) return false;
    unsigned port = space == 3 ? V2_TEX : V2_LFB;
    unsigned offset = address & (port - 1);
    if (count > (port - offset) / 4) return false;
    // Keep the existing one-level packet limit. Now that the next
    // level can also be valid, checking each dword is insufficient.
    if (space == 3 && count > (0x20000u - (offset & 0x1ffffu)) / 4) return false;
    unsigned base = port + offset;
    for (unsigned i = 0; i < count; ++i) {
        uint16_t *target;
        if (space == 3) {
            unsigned pos;
            if (!v2_tex_target(c, base + i*4) && !v2_tex_destination(c, base + i*4, &pos)) return false;
        } else if (!v2_lfb_target(c, base + i*4, true, &target)) return false;
    }
    for (unsigned i = 0; i < count; ++i)
        if (!v2_issue(c, base + i*4, v2_command(c, i+2))) return false;
    return true;
}

static bool v2_fifo_drain(V2Card *c)
{
    V2Fifo *q = &c->fifo;
    uint32_t *depth = &c->reg[V2_CMD_DEPTH/4];
    while (*depth && !c->pending) {
        uint32_t h = v2_command(c, 0);
        unsigned type = h & 7, count = 0, padding = 0;
        unsigned reg = (h >> 1) & 0x3ffc, mask = 0;
        bool wrap = false;
        switch (type) {
        case 0:
            /* A local jump back to base is how the producer wraps.
               This subset drains before reusing earlier slots. */
            if (h) {
                if (h != ((q->base << 4) | 0x18) || q->stored != 1) return false;
                wrap = true;
            }
            break;
        case 1:
            count = h >> 16;
            if (!count || ((h & 0x8000) && count > (0x4000 - reg) / 4)) return false;
            break;
        case 3: {
            unsigned cmd = (h >> 3) & 7, vertices = (h >> 6) & 15;
            count = v2_vertex_size(h) * vertices;
            if (!count || cmd > 2 || (!cmd && vertices % 3)) return false;
            padding = h >> 29;
            break;
        }
        case 4:
            mask = (h >> 15) & 0x3fff;
            if (!mask) return false;
            count = (unsigned)__builtin_popcount(mask);
            padding = h >> 29;
            break;
        case 5:
            count = (h >> 3) & 0x7ffff;
            if (!count || (h >> 30) < 2 || (h & 0x3fc00000u)) return false;
            break;
        default: return false;
        }
        unsigned length = 1 + (type == 5) + count + padding;
        if (length > q->capacity - q->read) return false;
        if (*depth < length) return true; /* retain the incomplete packet */
        if (type == 3) {
            if (!v2_packet3(c, h)) return false;
        } else if (type == 5) {
            if (!v2_download(c, h >> 30, count)) return false;
        } else for (unsigned j = 0; j < count; ++j) {
            unsigned slot = type == 4 ? (unsigned)__builtin_ctz(mask) : (h & 0x8000) ? j : 0;
            unsigned dest = reg + slot * 4;
            if (type == 4) mask &= mask - 1;
            unsigned r = dest & 1023;
            if (dest >= 0x4000 || (r >= V2_CMD_BASE && r < V2_BLT_DST && r != V2_CLUT) ||
                !v2_issue(c, dest, v2_command(c, 1 + j))) return false;
        }
        for (unsigned j = 0; j < length; j++) {
            unsigned index = q->read + j;
            q->valid[index / 32] &= ~(1u << (index & 31));
        }
        *depth -= length;
        q->stored -= length;
        q->read += length;
        q->packets[type]++;
        if (wrap) {
            q->jumps++;
            q->read = q->high = 0;
            c->reg[V2_CMD_MIN/4] = c->reg[V2_CMD_MAX/4] = q->base - 4;
        }
        c->reg[V2_CMD_READ/4] = q->base + 4 * q->read;
    }
    return true;
}

static bool v2_fifo_control(V2Card *c, unsigned reg, uint32_t value)
{
    V2Fifo *q = &c->fifo;
    unsigned init = c->reg[V2_INIT7/4];
    uint32_t *depth = &c->reg[V2_CMD_DEPTH/4];
    if (!(c->pci & V2_PCI_INIT)) return false;
    if (reg == V2_CMD_BUMP) {
        if (!(init & V2_EN) || !(init & V2_MANUAL) || !value || value > 65535 - *depth ||
            value > q->capacity - q->read - *depth) return false;
        for (unsigned i = q->read + *depth; i < q->read + *depth + value; ++i)
            if (!(q->valid[i / 32] & (1u << (i & 31)))) return false;
        *depth += value;
        return v2_fifo_drain(c);
    }
    if (init & V2_EN) {
        // LFB locks temporarily redirect the aperture without discarding the FIFO.
        if (reg != V2_INIT7 || ((value & V2_EN) && ((init ^ value) & ~V2_OFFSCREEN))) return false;
        if (q->stored) {
            // An incomplete packet normally owns its slots until retirement.
            // A driver tearing down a failed context asserts both reset pins
            // and disables command fetching. Do not erase framebuffer data.
            unsigned reset = V2_GFX_RESET | V2_FIFO_RESET;
            if ((value & V2_EN) || (c->reg[V2_INIT0/4] & reset) != reset) return false;
            memset(q, 0, sizeof *q);
            *depth = c->reg[V2_CMD_HOLES/4] = 0;
        }
    } else if (reg == V2_INIT7 && (value & V2_EN)) {
        V2Surface s;
        uint32_t pages = c->reg[V2_CMD_BASE/4];
        unsigned base = (pages & 1023) << 12, end = ((pages >> 16) + 1) << 12;
        if (!(value & V2_OFFSCREEN) || (pages & ~0x03ff03ffu) || end <= base ||
            end - base > 0x40000 || !v2_surface(c, &s) || base < s.words * 6 ||
            c->reg[V2_CMD_READ/4] != base || c->reg[V2_CMD_MIN/4] != base - 4 ||
            c->reg[V2_CMD_MAX/4] != base - 4 || *depth || c->reg[V2_CMD_HOLES/4]) return false;
        memset(q, 0, sizeof *q);
        q->base = base;
        q->capacity = (end - base) / 4;
    }
    c->reg[reg/4] = value;
    return true;
}

static bool v2_fifo_write(V2Card *c, unsigned offset, uint32_t value)
{
    V2Fifo *q = &c->fifo;
    unsigned i = (offset & 0x3ffff) / 4;
    uint32_t bit = 1u << (i & 31);
    if (!(c->pci & V2_PCI_FIFO) || offset >= 0x80000 || i >= q->capacity ||
        i < q->read || (q->valid[i / 32] & bit)) return false;
    if (offset & V2_SWIZZLE) value = __builtin_bswap32(value);
    unsigned where = q->base / 2 + i * 2;
    c->frame[where] = (uint16_t)value;
    c->frame[where+1] = (uint16_t)(value >> 16);
    q->valid[i / 32] |= bit;
    q->stored++;
    q->writes++;
    if (c->reg[V2_INIT7/4] & V2_MANUAL) return true;

    /* With automatic hole counting, a gap holds subsequent writes
       until the last missing word arrives. */
    uint32_t *holes = &c->reg[V2_CMD_HOLES/4];
    if (i >= q->high) {
        *holes += i - q->high;
        q->high = i + 1;
        c->reg[V2_CMD_MAX/4] = q->base + i * 4;
    } else {
        if (!*holes) return false;
        --*holes;
    }
    if (*holes) return true;
    if (q->stored > 65535) return false;
    c->reg[V2_CMD_MIN/4] = c->reg[V2_CMD_MAX/4];
    c->reg[V2_CMD_DEPTH/4] = q->stored;
    return v2_fifo_drain(c);
}

#endif
