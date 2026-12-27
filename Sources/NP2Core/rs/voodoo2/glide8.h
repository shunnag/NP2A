// Optional Glide adapter extension. No public D3D capability depends on it.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

// The display driver answers a private ExtEscape with no payload. Only
// after this handshake may the DLL put a mode and 16-bit grDepthBiasLevel
// into a ZBIAS token. D3D8 applications normally use levels 0 through 16.
enum {
    RS8_GLIDE_QUERY = 0x52534744, RS8_GLIDE_REPLY = 0x475a0001,
    RS8_GLIDE_TAG = 0x47500000, RS8_GLIDE_Z = 0x5800,
    RS8_GLIDE_MIP_QUERY = 0x5253474d, RS8_GLIDE_MIP_REPLY = 0x474d0001,
    RS8_GLIDE_MIP_TAG = 0x4d800000
};

static inline unsigned rs8_glide_tag(unsigned mode, int bias)
{
    return mode && mode <= 4 ? RS8_GLIDE_TAG | (mode << 16) | ((unsigned)bias & 65535) : 0;
}

static inline unsigned rs8_glide_mode(unsigned token)
{
    unsigned mode = (token - RS8_GLIDE_TAG) >> 16;
    return mode && mode <= 4 ? RS8_GLIDE_Z | mode : 0;
}

// The second escape enables two 2-bit mip selectors alongside Z/W.
// 0 keeps ordinary filtering, 1 truncates, 2 dithers before truncating.
// Keep the original tag when no selector is active, including depth-off.
static inline unsigned rs8_glide_mip_tag(unsigned mode, int bias, unsigned selectors)
{
    if (!selectors) return rs8_glide_tag(mode, bias);
    return RS8_GLIDE_MIP_TAG | (selectors << 19) | (mode << 16) | ((unsigned)bias & 65535);
}

static inline unsigned rs8_glide_selectors(unsigned token)
{
    if ((token & 0xff800000u) != RS8_GLIDE_MIP_TAG || ((token >> 16) & 7) > 4) return 0;
    unsigned s = (token >> 19) & 15;
    return (s & 3) == 3 || (s >> 2) == 3 ? 0 : s;
}
