// Raster settings shared by drawing and multisample resolves.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include <stdbool.h>
#include <string.h>

// Chosen by the owner at reset, before any workers can receive draws.
// The optional grid is only used for filled RS-GPU triangles.
static bool rs8_four_bit_grid;
static bool rs8_legacy_mips, rs8_legacy_filter, rs8_legacy_profile;

static inline bool rs8_legacy_option(const char *option)
{
    return option && !strcmp(option, "legacy");
}

static inline bool rs8_use_four_bits(const char *option)
{
    return option && option[0] == '4' && !option[1];
}

// Explicit choices override the profile, including a request for the
// standard behaviour. Re-evaluate on every reset, even without RS-GPU.
static inline void rs8_configure_raster(const char *profile, const char *bits,
                                         const char *lod, const char *filter)
{
    bool legacy = rs8_legacy_option(profile);
    rs8_legacy_profile = legacy;
    rs8_four_bit_grid = bits && *bits ? rs8_use_four_bits(bits) : legacy;
    rs8_legacy_mips = lod && *lod ? rs8_legacy_option(lod) : legacy;
    rs8_legacy_filter = filter && *filter ? rs8_legacy_option(filter) : legacy;
}
