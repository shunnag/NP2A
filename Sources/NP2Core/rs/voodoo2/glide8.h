// Optional Glide adapter extension. No public D3D capability depends on it.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

// The display driver answers a private ExtEscape with no payload. Only
// after this handshake may the DLL put a mode and 16-bit grDepthBiasLevel
// into a ZBIAS token. D3D8 applications normally use levels 0 through 16.
enum {
    RS8_GLIDE_QUERY = 0x52534744, RS8_GLIDE_REPLY = 0x475a0001,
    RS8_GLIDE_TAG = 0x47500000, RS8_GLIDE_Z = 0x5800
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
