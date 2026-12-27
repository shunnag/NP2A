/* Voodoo2 display gamma. The linear framebuffer and textures keep
 * their original numbers. Copyright (c) 2026 shunnag. MIT licence. */
#pragma once
#include "fog.h"

enum { GAMMA_ENTRIES = 32 };

static inline int gamma_valid(float value)
{
    return value > 0 && value <= 0x1.fffffep127f;
}

// Compute round(255 * pow(8*k/255, 1/gamma)) at the hardware control
// points without adding a runtime library to the freestanding DLLs.
// The table is -log(8*k/255) for k=1..31. Black is always zero.
static inline void gamma_curve(uint8_t *out, float value)
{
    static const double neg_log[GAMMA_ENTRIES - 1] = {
        3.4618220034785900, 2.7686748229186451, 2.3632097148104805, 2.0755276423586997,
        1.8523840910444898, 1.6700625342505353, 1.5159118544232770, 1.3823804617987543,
        1.2645974261423709, 1.1592369104845446, 1.0639267306802196, 0.97691535369058990,
        0.89687264601705352, 0.82276467386333163, 0.75377180237638020, 0.68923328123880900,
        0.62860865942237421, 0.57145024558242552, 0.51738302431214978, 0.46608972992459924,
        0.41729956575516725, 0.37077955012027436, 0.32632778754944053, 0.28376817313064462,
        0.24294617861038947, 0.20372546545710818, 0.16598513747426116, 0.12961749330338632,
        0.094526173492116200, 0.060624621816434854, 0.027834798993443988,
    };
    out[0] = 0;
    for (unsigned i = 1; i < GAMMA_ENTRIES; ++i) {
        double y = 1. - fog_coverage(neg_log[i-1] / value, 0);
        out[i] = (uint8_t)(255. * y + .5);
    }
}

// Interpolate each channel independently. Use white at the extra
// hardware endpoint. Keep all 256 codes exact on an identity curve.
static inline void gamma_expand(uint16_t *out, const uint8_t *in)
{
    for (unsigned i = 0; i < GAMMA_ENTRIES; ++i) {
        unsigned a = in[i], b = i == GAMMA_ENTRIES-1 ? 255 : in[i+1];
        unsigned n = i == GAMMA_ENTRIES-1 ? 7 : 8;
        for (unsigned j = 0; j < 8; ++j) {
            unsigned value = (a * (n-j) + b * j + n/2) / n;
            out[8*i+j] = (uint16_t)(value * 257);
        }
    }
}
