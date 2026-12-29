// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// RS-V2PCI. V2Card is pointer-free. Store only nonzero 4 KiB pages
// (including partially published command packets), with a CRC over the
// header, presence map and payload. No frame cache or PCI callback on disk.
#ifndef RS_V2_STATE_H
#define RS_V2_STATE_H
#include <stddef.h>

// All three card layouts share the same page map.
enum { V2_OLD_BYTES = offsetof(V2Card, palette), V2_PAL_BYTES = offsetof(V2Card, mipbase) };

enum { V2_BLOCK = 4096, V2_BLOCKS = (sizeof(V2Card) + V2_BLOCK - 1) / V2_BLOCK };
typedef struct {
    uint32_t count, bytes;
    uint32_t map[(2 * V2_BLOCKS + 31) / 32];
} V2Header;
_Static_assert((V2_OLD_BYTES + V2_BLOCK - 1) / V2_BLOCK == V2_BLOCKS, "V2 map layout");

static uint32_t v2_crc(uint32_t crc, const void *ptr, unsigned bytes)
{
    const uint8_t *data = ptr;
    for (unsigned i = 0; i < bytes; i += 4) {
        uint32_t word;
        memcpy(&word, data + i, 4);
        crc = rs_crc32c(crc, word, 4);
    }
    return crc;
}

static bool v2_valid(const V2Card *c)
{
    for (unsigned unit = 0; unit < 2; ++unit)
        for (unsigned i = 0; i < 256; ++i) if (c->palette[unit][i] >> 24) return false;
    for (unsigned unit = 0; unit < 2; ++unit)
        for (unsigned i = 0; i < 3; ++i)
            if (c->mipbase[unit][i] & ~(V2_WORDS-4u)) return false;
    const V2Fifo *q = &c->fifo;
    if (c->front > 1 || c->pending > 1 || c->enabled > 1 || !v2_host_valid(c) ||
        ((c->texbase[0] | c->texbase[1]) & 3) || c->texbase[0] >= V2_WORDS ||
        c->texbase[1] >= V2_WORDS || (q->base & 4095) || q->base > 2 * V2_WORDS ||
        q->capacity > 65536 || q->base + 4 * q->capacity > 2 * V2_WORDS ||
        q->read > q->capacity || q->high > q->capacity ||
        q->stored > q->capacity - q->read) return false;
    for (unsigned i = 0; i < 2; ++i) {
        V2Point p = q->previous[i].at;
        if (p.x != (int16_t)p.x || p.y != (int16_t)p.y) return false;
    }
    if (!(c->reg[V2_INIT7/4] & V2_EN)) return true;
    unsigned depth = c->reg[V2_CMD_DEPTH/4], stored = 0;
    if (!q->capacity || depth > q->stored || depth > 65535) return false;
    for (unsigned i = 0; i < 65536; ++i) {
        bool present = q->valid[i / 32] & (1u << (i & 31));
        if (present && (i < q->read || i >= q->capacity)) return false;
        if (!present && i >= q->read && i < q->read + depth) return false;
        stored += present;
    }
    return stored == q->stored;
}

// Use the shortest layout that retains the settings on both boards.
// Only a block straddling the cards needs a contiguous temporary copy.
static const uint8_t *v2_state_page(unsigned stride, unsigned off, unsigned n, uint8_t *split)
{
    const uint8_t *p = (const uint8_t *)v2_chip;
    if (stride == sizeof(V2Card) || off+n <= stride) return p+off;
    if (off >= stride) return p+sizeof(V2Card)+(off-stride);
    unsigned first = stride-off;
    memcpy(split, p+off, first);
    memcpy(split+first, p+sizeof(V2Card), n-first);
    return split;
}

bool rs_v2_save(STFLAGH file)
{
    v2_finish();
    _Static_assert(sizeof(V2Card) % 4 == 0, "CRC word alignment");
    _Static_assert(sizeof v2_chip->palette <= V2_BLOCK, "palette fits in zero block");
    static const uint8_t empty[V2_BLOCK];
    if (!rs_v2_count || rs_v2_count > 2) return false;
    V2Header h = {rs_v2_count, V2_OLD_BYTES, {0}};
    uint8_t split[V2_BLOCK];
    for (unsigned i = 0; i < h.count; ++i) {
        if (memcmp(v2_chip[i].mipbase, empty, sizeof v2_chip[i].mipbase)) {
            h.bytes = sizeof(V2Card);
            break;
        }
        if (memcmp(v2_chip[i].palette, empty, sizeof v2_chip[i].palette)) h.bytes = V2_PAL_BYTES;
    }
    unsigned bytes = h.count * h.bytes;
    for (unsigned i = 0, off = 0; off < bytes; ++i, off += V2_BLOCK) {
        unsigned n = bytes - off < V2_BLOCK ? bytes - off : V2_BLOCK;
        if (memcmp(v2_state_page(h.bytes, off, n, split), empty, n)) h.map[i/32] |= 1u << (i & 31);
    }
    if (statflag_write(file, &h, sizeof h)) return false;
    uint32_t crc = v2_crc(~0u, &h, sizeof h);
    for (unsigned i = 0, off = 0; off < bytes; ++i, off += V2_BLOCK) {
        if (!(h.map[i/32] & (1u << (i & 31)))) continue;
        unsigned n = bytes - off < V2_BLOCK ? bytes - off : V2_BLOCK;
        const uint8_t *page = v2_state_page(h.bytes, off, n, split);
        if (statflag_write(file, page, n)) return false;
        crc = v2_crc(crc, page, n);
    }
    return !statflag_write(file, &crc, sizeof crc);
}

bool rs_v2_load(STFLAGH file, unsigned size, bool restore)
{
    v2_finish();
    V2Header h;
    uint32_t expected;
    if (!rs_v2_count || rs_v2_count > 2 || size < sizeof h + sizeof expected ||
        statflag_read(file, &h, sizeof h) || h.count != rs_v2_count ||
        (h.bytes != sizeof(V2Card) && h.bytes != V2_PAL_BYTES && h.bytes != V2_OLD_BYTES)) return false;
    size -= sizeof h + sizeof expected;
    V2Card *copy = calloc(h.count, sizeof *copy);
    if (!copy) return false;
    uint8_t *p = (uint8_t *)copy;
    unsigned bytes = h.bytes * h.count;
    uint32_t crc = v2_crc(~0u, &h, sizeof h);
    bool ok = false;
    for (unsigned i = 0, off = 0; i < 32 * (sizeof h.map / sizeof h.map[0]); ++i, off += V2_BLOCK) {
        if (!(h.map[i/32] & (1u << (i & 31)))) continue;
        if (off >= bytes) goto done;
        unsigned n = bytes - off < V2_BLOCK ? bytes - off : V2_BLOCK;
        if (n > size || statflag_read(file, p + off, n)) goto done;
        size -= n;
        crc = v2_crc(crc, p + off, n);
    }
    if (size || statflag_read(file, &expected, sizeof expected) || crc != expected) goto done;
    if (h.bytes < sizeof(V2Card) && h.count == 2) {
        // Verify the original byte stream before widening the stride.
        memmove(copy+1, p+h.bytes, h.bytes);
        memset(p+h.bytes, 0, sizeof(V2Card)-h.bytes);
    }
    for (unsigned i = 0; i < h.count; ++i) if (!v2_valid(copy + i)) goto done;
    if (restore) {
        free(v2_chip);
        v2_chip = copy;
        copy = NULL;
        rs_v2_invalidate();
    }
    ok = true;
done:
    free(copy);
    return ok;
}
#endif
