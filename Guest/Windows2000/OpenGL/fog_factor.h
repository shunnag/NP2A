// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// GL_EXT_fog_coord. Mesa's TNL passes the visible fraction f, in [0,1].
// Glide treats it as reciprocal W. Entry i samples f = (8 - i%4) /
// (8 << (i/4)) and stores round(255 * (1 - f)) for the fog colour.
#pragma once

static const unsigned char rs_fog_coverage[64] = {
      0,  32,  64,  96, 128, 143, 159, 175, 191, 199, 207, 215, 223, 227, 231, 235,
    239, 241, 243, 245, 247, 248, 249, 250, 251, 252, 252, 253, 253, 253, 254, 254,
    254, 254, 254, 254, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255
};
