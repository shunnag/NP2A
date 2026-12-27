// Exhaustively check the four texture base registers against a direct
// walk of the selected levels, independent of the decoded texture cache.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "multibase.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    static const unsigned base[] = {0x3e0000, 0, 0x1fe000, 0x202000};
    TexBases b = {{1, 0x1fe001, 0x202001}, 1};
    TexMap split = {0}, ordinary = {0};
    unsigned cases = 0, levels = 0;
    for (int fmt = 0; fmt <= AP88; ++fmt)
    for (int aspect = 0; aspect <= 6; ++aspect)
    for (int large = 0; large <= 8; ++large)
    for (int small = large; small <= 8; ++small)
    for (unsigned mask = 1; mask <= 3; ++mask) {
        Texture2 t = {small, large, aspect, fmt, NULL};
        Layout l;
        if (!mip_layout(&l, &t, mask)) continue;
        ++cases;
        assert(texture_map(&split, &l, base[0], &b));
        assert(texture_map(&ordinary, &l, 0x80000, &(TexBases){0}));
        unsigned used[4] = {0}, total = 0, active = 0;
        for (int lod = large; lod <= small; ++lod) {
            const Mip *m = l.level + lod - large;
            if (!(mask & (1u << (lod & 1)))) {
                assert(m->offset == ABSENT_MIP);
                assert(mip_memory_address(&split, sampled_mip(&l, lod - large)->offset) < MEM_BYTES);
                continue;
            }
            unsigned slot = lod > 2 ? 3 : lod;
            unsigned w = 256u >> (lod + (aspect > 3 ? aspect - 3 : 0));
            unsigned h = 256u >> (lod + (aspect < 3 ? 3 - aspect : 0));
            unsigned size = (w > 1 ? w : 2) * (h > 1 ? h : 2) * (fmt >= 8 ? 2 : 1);
            unsigned p = base[slot] + used[slot];
            assert(mip_memory_address(&split, m->offset) == p);
            assert(mip_memory_address(&split, m->offset + size - 1) == p + size - 1);
            assert(mip_memory_address(&ordinary, m->offset) == 0x80000 + total);
            assert(texture_overlap(&split, p, p+1) && texture_overlap(&split, p+size-1, p+size));
            assert(!texture_overlap(&split, 0x100000, 0x1fe000));
            used[slot] += size;
            total += size;
            ++levels;
        }
        assert(mip_memory_address(&split, total) == ABSENT_MIP);
        for (unsigned k = 0; k < 4; ++k) {
            assert(fragment_address(&l, k, base[k]) == !!used[k]);
            if (!used[k]) continue;
            ++active;
            assert(!fragment_address(&l, k, base[k] + 1));
            TexBases broken = b;
            if (k) broken.next[k-1] = 0;
            TexMap tmp;
            assert(!texture_map(&tmp, &l, k ? base[0] : MEM_BYTES, &broken) && !tmp.count);
            assert(!texture_overlap(&split, base[k] + used[k], base[k] + used[k] + 1));
        }
        assert(active == split.count && texture_same_map(&split, &split));
        assert(!texture_same_map(&ordinary, &split));
    }
    assert(!fragment_fits(0x1ffff8, 16) && !fragment_fits(0x3ffff8, 16));
    assert(!fragment_fits(UINT32_MAX, 8) && !fragment_fits(0, UINT32_MAX));
    assert(fragment_fits(0x1ffff8, 8) && fragment_fits(0x3ffff8, 8));
    for (unsigned enable = 0; enable < 2; ++enable) {
        for (unsigned n = 0; n < MEM_BYTES; n += 8) {
            TexBases a = {{n+1, MEM_BYTES-7, 0}, enable}, copy = {0};
            SavedBases data;
            assert(save_bases(&data, &a) && restore_bases(&copy, &data));
            assert(!memcmp(&a, &copy, sizeof a));
            data.value[0][0] |= 2;
            assert(!restore_bases(&copy, &data));
        }
    }
    assert(!restore_bases(&b, &(SavedBases){.enabled=2}));
    assert(!restore_bases(&b, &(SavedBases){.value={{1,0,0x40}}}));
    assert(cases == 11466);
    printf("Glide multibase: %u layouts, %u levels and 1048576 saved register sets OK\n", cases, levels);
    return 0;
}
