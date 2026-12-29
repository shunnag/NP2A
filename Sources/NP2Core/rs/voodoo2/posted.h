// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Direct PCI path, Voodoo2 §§5.1, 5.25 and fbiInit0. No timing model
// for the small on-chip FIFO, memory arbitration or PCI wait states.
#ifndef RS_V2_POSTED_H
#define RS_V2_POSTED_H

static inline bool v2_host_active(const V2Card *c)
{
    return (c->pci & V2_PCI_FIFO) && (c->reg[V2_INIT0/4] & V2_HOST_EN) &&
           !(c->reg[V2_INIT7/4] & V2_EN);
}

static inline bool v2_host_data(unsigned off)
{
    unsigned reg = off & 1023;
    return off >= V2_LFB || (reg >= V2_AX && reg < V2_CMD_BASE) || reg >= V2_BLT_DST;
}

static inline bool v2_wait_for_flip(const V2Card *c, unsigned off)
{
    if (!c->pending || !v2_host_active(c)) return false;
    if (off >= V2_LFB) return c->reg[V2_INIT0/4] & (off >= V2_TEX ? V2_HOST_TEX : V2_HOST_LFB);
    return v2_host_data(off);
}

static inline bool v2_host_flip(unsigned off)
{
    return off < 0x100000 && (off & 1023) == V2_SWAP &&
           (!(off & 0x3c00) || (off & 0x400));
}

// Resolve byte lanes at execution, after all previous register, texture
// and LFB writes. Two partial stores to the same texel must compose.
static bool v2_execute(V2Card *c, unsigned off, uint32_t data, uint32_t mask)
{
    if (mask != UINT32_MAX) {
        uint32_t old;
        if (off >= V2_TEX) {
            unsigned pos, n = v2_tex_destination(c, off, &pos);
            if (!n) return false;
            unsigned unit = (off - V2_TEX) / V2_TMU_APERTURE;
            old = 0;
            for (unsigned i = 0; i < n; ++i)
                old |= (uint32_t)v2_tex_byte(c, unit, pos+i) << (8*i);
            old = v2_download_lanes(c->lod[unit], old);
        } else if (off >= V2_LFB) {
            uint16_t *p;
            if (!v2_lfb_target(c, off, true, &p) || !p) return false;
            old = p[0] | ((uint32_t)p[1] << 16);
            unsigned pixels = !!(mask & 0xffffu) + !!(mask >> 16);
            v2_lfb_store(c, p, (old & ~mask) | (data & mask), pixels);
            return true;
        } else if (off < 1024) old = c->reg[off/4];
        else return false;
        data = (old & ~mask) | (data & mask);
    }
    return v2_put(c, off, data);
}

static inline bool v2_host_write(V2Card *c, unsigned off, uint32_t data, uint32_t mask)
{
    // SST-1 Glide flushes its PCI packer with a dummy write to an
    // unpopulated fourth TMU. It consumes no texture storage or swap.
    if (off == V2_TEX + 3*V2_TMU_APERTURE + (1u << 17)) return true;
    if (!v2_wait_for_flip(c, off)) return v2_execute(c, off, data, mask);
    V2Host *q = &c->host;
    bool swap = v2_host_flip(off);
    if (q->used >= V2_HOST_SIZE - 1 || (off & 3) || off >= 0x1000000 || !mask ||
        (swap && (q->swaps >= 6 || mask != UINT32_MAX || data != 1))) return false;
    q->entries[(q->head + q->used++) & (V2_HOST_SIZE-1)] = (V2HostWrite){off, data, mask};
    q->swaps += swap;
    return true;
}

static void v2_host_drain(V2Card *c)
{
    V2Host *q = &c->host;
    while (q->used && !c->pending) {
        V2HostWrite w = q->entries[q->head];
        q->entries[q->head] = (V2HostWrite){0};
        q->head = (q->head + 1) & (V2_HOST_SIZE - 1);
        --q->used;
        q->swaps -= v2_host_flip(w.off);
        (void)v2_execute(c, w.off, w.value, w.mask);
    }
    if (!q->used) q->head = 0;
}

static inline bool v2_host_valid(const V2Card *c)
{
    const V2Host *q = &c->host;
    if (q->head >= V2_HOST_SIZE || q->used >= V2_HOST_SIZE || q->swaps > 6 ||
        (q->used && (!c->pending || (c->reg[V2_INIT7/4] & V2_EN)))) return false;
    unsigned flips = 0;
    for (unsigned i = 0; i < q->used; ++i) {
        V2HostWrite w = q->entries[(q->head+i) & (V2_HOST_SIZE-1)];
        if (!v2_host_data(w.off) || w.off >= 0x1000000 || (w.off & 3) || !w.mask) return false;
        if (v2_host_flip(w.off)) {
            if (w.value != 1 || w.mask != UINT32_MAX) return false;
            ++flips;
        }
    }
    return flips == q->swaps;
}

static inline uint32_t v2_host_status(const V2Card *c)
{
    unsigned n = c->host.used, space = 65535u - n;
    unsigned status = (space << 12) | (space >= 63 ? 63 : space);
    if (n || (c->pending && v2_host_active(c))) status |= 1u << 9;
    return status | (c->front << 10) | ((c->pending + c->host.swaps) << 28);
}

#endif
