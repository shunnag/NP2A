// Exhaustively check the four texture base registers against a direct
// walk of the selected levels, independent of the decoded texture cache.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "multibase.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    TexSpan local = texture_window(0, 0);
    TexSpan second = texture_window(1, 0), shared = texture_window(1, 1);
    assert(!texture_fits(texture_window(2, 1), 0, 8));
    assert(!texture_fits(shared, UINT32_MAX, 8) && !texture_fits(shared, 1, UINT32_MAX));
    assert(!texture_fits(second, MEM_BYTES-8, 16) && texture_fits(shared, MEM_BYTES-8, 16));
    assert(fragment_fits(shared, MEM_BYTES-8, 16));
    assert(!fragment_fits(shared, 2*MEM_BYTES-8, 16));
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
        assert(texture_map(local, &split, &l, base[0], &b));
        assert(texture_map(local, &ordinary, &l, 0x80000, &(TexBases){0}));
        // Both virtual views of the second bank must resolve to
        // identical physical spans. The first bank must stay distinct.
        TexMap upper, alias, combined, high;
        TexBases offset = b;
        for (unsigned j = 0; j < 3; ++j) offset.next[j] += MEM_BYTES;
        assert(texture_map(second, &upper, &l, base[0], &b));
        assert(texture_map(shared, &alias, &l, MEM_BYTES + base[0], &offset));
        assert(!texture_same_map(&upper, &split) && texture_same_map(&upper, &alias));
        assert(texture_map(texture_window(0, 1), &combined, &l, 0x480000, &(TexBases){0}));
        assert(texture_map(second, &high, &l, 0x80000, &(TexBases){0}));
        assert(texture_same_map(&combined, &high) && !texture_same_map(&ordinary, &high));
        assert(!texture_map(local, &high, &l, 0x480000, &(TexBases){0}) && !high.count);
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
            assert(mip_memory_address(&alias, m->offset) == MEM_BYTES + p);
            assert(texture_overlap(&upper, MEM_BYTES + p, MEM_BYTES + p + size));
            assert(!texture_overlap(&upper, p, p + size));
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
            assert(fragment_address(local, &l, k, base[k]) == !!used[k]);
            if (!used[k]) continue;
            ++active;
            assert(!fragment_address(local, &l, k, base[k] + 1));
            TexBases broken = b;
            if (k) broken.next[k-1] = 0;
            TexMap tmp;
            assert(!texture_map(local, &tmp, &l, k ? base[0] : MEM_BYTES, &broken) && !tmp.count);
            assert(!texture_overlap(&split, base[k] + used[k], base[k] + used[k] + 1));
        }
        assert(active == split.count && texture_same_map(&split, &split));
        assert(!texture_same_map(&ordinary, &split));
    }
    assert(!fragment_fits(local, 0x1ffff8, 16) && !fragment_fits(local, 0x3ffff8, 16));
    assert(!fragment_fits(local, UINT32_MAX, 8) && !fragment_fits(local, 0, UINT32_MAX));
    assert(fragment_fits(local, 0x1ffff8, 8) && fragment_fits(local, 0x3ffff8, 8));
    for (unsigned enable = 0; enable < 2; ++enable) {
        for (unsigned n = 0; n < MEM_BYTES; n += 8) {
            TexBases a = {{n+1, MEM_BYTES-7, 0}, enable}, copy = {0};
            SavedBases data;
            assert(save_bases(&data, &a) && restore_bases(local, &copy, &data));
            assert(!memcmp(&a, &copy, sizeof a));
            data.value[0][0] |= 2;
            assert(!restore_bases(local, &copy, &data));
        }
    }
    assert(!restore_bases(local, &b, &(SavedBases){.enabled=2}));
    assert(!restore_bases(local, &b, &(SavedBases){.value={{1,0,0x40}}}));
    SavedBases saved;
    TexBases top = {{2*MEM_BYTES-7, 1, MEM_BYTES+1}, 1}, restored;
    assert(save_bases(&saved, &top));
    assert(restore_bases(shared, &restored, &saved) && !memcmp(&top, &restored, sizeof top));
    assert(!restore_bases(second, &restored, &saved));
    assert(!restore_bases(shared, &restored, &(SavedBases){.value={{1,0,0x80}}}));
    assert(cases == 11466);
    printf("Glide multibase: %u layouts, %u levels and 1048576 saved register sets OK\n", cases, levels);
    return 0;
}
