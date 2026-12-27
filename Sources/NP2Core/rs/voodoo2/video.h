// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// CVG video and TMU configuration. The ICS PLL register file is visible
// through dacData. Its clocks do not drive the host's display link.
#ifndef RS_V2_VIDEO_H
#define RS_V2_VIDEO_H

static inline void v2_power_on(V2Card *c, bool paired)
{
    c->reg[V2_INIT5/4] = paired ? V2_CABLE : 0;
    // ICS5342 preset synthesizer dividers used for DAC identification.
    c->dac.pll[1][0] = 0x55;
    c->dac.pll[7][0] = 0x71;
    c->dac.pll[11][0] = 0x79;
}

static bool v2_dac(V2Card *c, uint32_t cmd)
{
    if (!(c->pci & V2_DAC_REMAP)) return false;
    unsigned index = (cmd >> 8) & 7;
    V2Dac *d = &c->dac;
    if (cmd & (1 << 11)) {
        if (index == 5) {
            d->latch = d->pll[(d->read >> 1) & 15][d->read & 1];
            d->read++;
        } else d->latch = d->port[index];
    } else {
        uint8_t value = (uint8_t)cmd;
        d->port[index] = value;
        if (index == 7) d->read = (uint8_t)(value * 2);
        if (index == 4) d->write = (uint8_t)(value * 2);
        if (index == 5) {
            d->pll[(d->write >> 1) & 15][d->write & 1] = value;
            d->write++;
        }
    }
    return true;
}

// Two Texelfx chips. Configuration and revision travel through the
// ordinary triangle, dither and LFB stages, just like colour texels.
static uint32_t v2_tex_config(const V2Card *c)
{
    unsigned select = (c->trex[0][1] >> 23) & 7;
    if (select == 5) return 1 | (1 << 8); // silicon revision 4 on both TMUs
    return 4 | (1 << 6) | (4 << 7);
}

#include "../dither565.h"

#endif
