// One record per run of adjacent triangles. Indices and transformed
// vertices are counted in uints and 64-byte slots, respectively.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
RS8_CUT_LAYOUT(
    enum { RS8_CUT_GROUP = 64, RS8_CUT_STRIDE = 80 };
    // The first word is zero if the optional cache is disabled.
    // Otherwise it holds the word offset of the corner array.
    enum { RS8_CUT_BASE, RS8_CUT_CAPACITY, RS8_CUT_USED, RS8_CUT_DRAWS };
    typedef struct {
        unsigned indices, vertices, step, material, first, count;
        unsigned shade, fog, cull;
    } RS8CutGroup;
)
#undef RS8_CUT_LAYOUT
