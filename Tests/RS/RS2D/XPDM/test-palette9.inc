// Exercise logical palette lifetimes separately from surface and process
// addresses. A tiny fake heap keeps the unaligned DP2 tests deterministic.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static DWORD table_memory9[1024];
static DWORD *map_table9(DWORD address)
{
    if (address < FB_SIZE || (address & 3) ||
        !allow(address - FB_SIZE, RS8_PALETTE_BYTES, sizeof table_memory9)) return NULL;
    return table_memory9 + (address - FB_SIZE) / 4;
}

static void test_palettes9(void)
{
    static Frame f;
    const DWORD bind[] = {0x2001e, 0x80000017,0x2001,11, 0x80000017,0x2001,12};
    const DWORD opaque[] = {0x1001e, 0x80000017,0x1,11};
    const DWORD remove[] = {0x1001e, 0,0,11};
    const DWORD update[] = {0x3001f, 0x80000017,0x200fe, 0x4589abcd,0xcdeedd12};
    const DWORD change[] = {0x1001f, 0x80000017,0x100ff, 0x124789ab};
    const DWORD other[] = {0x1001e, 0xff20,0x2001,11};
    const DWORD bad[] = {0x1001f, 0x80000017,0x200ff, 0x12345678,0xeeeeeeee};
    const DWORD missing[] = {0x1001e, 1,0x2001,17};
    const DWORD detached[] = {0x1001f, 0,0x10000, 0xffc0a000};
    const DWORD first = 0x45cdab89, last = 0xcd12ddee, changed = 0x12ab8947;
    const DWORD *a = table_memory9 + 4, *b = table_memory9 + 516;
    for (unsigned shift = 0; shift < 4; ++shift) {
        memset(&f, 0, sizeof f);
        memset(table_memory9, 0x71, sizeof table_memory9);
        RS8Image *p = replace8(&f, 11);
        *p = (RS8Image){.width=4,.height=2,.format=RS8_P8,.levels=1,.offset={FB_SIZE},.pitch={8}};
        RS8Image *q = replace8(&f, 12);
        *q = *p;
        q->offset[0] += 2048;
        q->format = RS8_A8P8;
#define PAL_SEND9(v) block_send8(&f, v, sizeof v, shift)
        assert(!PAL_SEND9(bind) && !PAL_SEND9(update) && !f.palettes);
        f.indexed_textures = TRUE;
        for (unsigned j = 1; j < sizeof update; ++j) assert(!block_send8(&f, update, j, shift));
        for (unsigned j = 1; j < sizeof bind; ++j) assert(!block_send8(&f, bind, j, shift));
        assert(!PAL_SEND9(missing) && !PAL_SEND9(bad) && !PAL_SEND9(detached) && !f.palettes);
        assert(PAL_SEND9(update) && a[255] == 0x71717171 && b[255] == 0x71717171);
        assert(PAL_SEND9(bind) && f.palettes->count == 1);
        assert(a[253] == 0xffffffff && a[254] == first && b[255] == last);
        assert(!PAL_SEND9(bad) && a[255] == last);
        assert(PAL_SEND9(other) && f.palettes->count == 2 && a[255] == 0xffffffff);
        assert(PAL_SEND9(change) && a[255] == 0xffffffff && b[255] == changed && b[254] == first);
        assert(PAL_SEND9(bind) && a[255] == changed);
        assert(PAL_SEND9(remove) && a[255] == 0xffffffff && b[255] == changed);
        assert(PAL_SEND9(opaque) && a[255] == (changed | 0xff000000) && b[255] == changed);
        assert(PAL_SEND9(update) && a[255] == (last | 0xff000000) && b[255] == last);
        assert(PAL_SEND9(change));
        // Neither a released slot nor a reused key may retain the binding.
        assert(PAL_SEND9(bind));
        forget8(&f, 11, FB_SIZE);
        assert(replace8(&f, 13) == p && replace8(&f, 12) == q);
        assert(PAL_SEND9(update) && a[255] == changed && b[255] == changed);
        assert(a[-1] == 0x71717171 && b[-1] == 0x71717171 && a[256] == 0x71717171 && b[256] == 0x71717171);
        free_palettes9(&f);
        assert(!f.palettes);
#undef PAL_SEND9
    }
    puts("Direct3D 9: partial palette updates, shared handles, rebinding and stale releases OK");
}
