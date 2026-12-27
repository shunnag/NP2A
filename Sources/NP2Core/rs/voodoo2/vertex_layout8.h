// The CPU decoder and the Metal command encoder share this snapshot.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "program8.h"

struct RS8VS {
    RS8Vec c[RS8_VS_CONSTANTS];
    RS8VSInstruction instruction[RS8_VS_SLOTS];
    struct { uint8_t offset, type, target; } input[RS8_VS_INPUTS];
    unsigned count, inputs;
    // Present only for synchronous CPU transformation. Indexed Metal
    // commands carry a null here and retain the original 1.1 layout.
    const struct RS8VS20 *extended;
};

// Keep the validated CPU decoder and Metal input layout in lockstep.
_Static_assert(sizeof(RS8VSInstruction) == 16 && sizeof(RS8VS) == 3648 &&
               __builtin_offsetof(RS8VS, input) == 3584 &&
               __builtin_offsetof(RS8VS, count) == 3632 && RS8_VS_V == 12 &&
               RS8_VS_POS == 28 && RS8_VS_FOG == 29 && RS8_VS_COLOR == 31 &&
               RS8_VS_UV == 33 && RS8_VS_ADDR == 41 && RS8_VS_C == 128,
               "Metal vertex program layout");
