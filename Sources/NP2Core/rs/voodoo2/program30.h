// Shader Model 3 vertex outputs and semantic declarations. Stored in
// decoded host state, not in legacy Metal mesh or draw command layouts.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

enum {
    RS8_VS30 = 0xfffe0300u, RS8_VS30_MODE = 2,
    RS8_VS30_OUTPUTS = 12, RS8_VS30_SAMPLERS = 4,
    RS8_VS30_SLOTS = 512, RS8_VS30_PAGES = 5,
    RS8_VS30_WORDS = RS8_VS30_PAGES * RS8_VS20_PAGE,
    RS8_VS30_O = RS8_VS2X_END, RS8_VS30_END = RS8_VS30_O + RS8_VS30_OUTPUTS,
    RS8_VS30_SAT = 16, RS8_VS30_INDEX = 32,
    RS8_SEM_POSITION = 1, RS8_SEM_SIZE = 5, RS8_SEM_TEX = 6,
    RS8_SEM_COLOR = 11, RS8_SEM_FOG = 12
};
_Static_assert(RS8_VS30_END <= RS8_VS_C, "outputs and constants must not overlap");

// 1 + usage + 16 * index, with zero reserved for an undeclared lane.
// Different semantics may share an output using disjoint masks.
typedef struct {
    unsigned char semantic[RS8_VS30_OUTPUTS][4];
    unsigned char mask[RS8_VS30_OUTPUTS], sampler[RS8_VS30_SAMPLERS];
    unsigned position, size, sampled; // four bits of texture type per used sampler
} RS8VS30Signature;

static inline unsigned rs8_semantic30(unsigned t)
{
    if ((t & ~0x000f000fu) != 0x80000000u || (t & 15) > 13) return 0;
    return 1 + (t & 15) + ((t >> 12) & 240);
}

static inline int rs8_vs30_declare(RS8VS30Signature *s, unsigned usage, unsigned dest)
{
    unsigned index = dest & 0x7ff, mask = (dest >> 16) & 15;
    if ((dest & 0xfffff800u) == 0xa00f0800u) { // sampler
        unsigned type = (usage >> 27) & 15;
        if (index >= RS8_VS30_SAMPLERS || s->sampler[index] || type < 2 || type > 4 ||
            (usage & ~0x78000000u) != 0x80000000u) return 0;
        s->sampler[index] = (unsigned char)type;
        return 1;
    }
    unsigned id = rs8_semantic30(usage);
    if ((dest & 0xfff0f800u) != 0xe0000000u || index >= RS8_VS30_OUTPUTS ||
        !id || !mask || (mask & s->mask[index])) return 0;
    for (unsigned k = 0; k < RS8_VS30_OUTPUTS; ++k)
        for (unsigned j = 0; j < 4; ++j)
            if (s->semantic[k][j] == id) return 0;
    if (id == RS8_SEM_POSITION) {
        if (mask != 15) return 0;
        s->position = index;
    } else if (id == RS8_SEM_SIZE) {
        if (mask != 1) return 0;
        s->size = index;
    }
    s->mask[index] |= (unsigned char)mask;
    for (unsigned j = 0; j < 4; ++j)
        if (mask & (1u << j)) s->semantic[index][j] = (unsigned char)id;
    return 1;
}

static inline int rs8_vs30_indexable(const RS8VS30Signature *s, unsigned index)
{
    return s->position == 0 && (s->size == 1 || s->size == RS8_VS30_OUTPUTS) &&
           index < RS8_VS30_OUTPUTS && index != s->position && index != s->size && s->mask[index];
}
