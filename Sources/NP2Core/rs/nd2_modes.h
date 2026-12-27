// Extra full-screen modes for RS-GPU. Append only: the first column is
// used in both saved scanout indices and Windows miniport mode numbers.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

// Slot, Glide ID, active pixels/lines, total clocks/lines. These are
// virtual 60 Hz scan timings, not a table of physical DAC settings.
// Half-size modes use the corresponding 640/800/1024 raster divided
// by two (rounded up for odd line counts).
#define ND2_EXTRA_MODES(M) \
    M( 0,  0, 320, 200,  400, 225) \
    M( 1,  1, 320, 240,  400, 263) \
    M( 2,  2, 400, 256,  528, 270) \
    M( 3,  3, 512, 384,  672, 403) \
    M( 4,  4, 640, 200,  800, 225) \
    M( 5,  5, 640, 350,  800, 449) \
    M( 6,  6, 640, 400,  800, 449) \
    M( 7,  9, 960, 720, 1248, 748) \
    M( 8, 10, 856, 480, 1088, 497) \
    M( 9, 11, 512, 256,  672, 269) \
    M(10, 15, 400, 300,  528, 314)

#define ND2_COUNT_MODE(i,id,w,h,ht,vt) + 1
enum { ND2_EXTRA_COUNT = 0 ND2_EXTRA_MODES(ND2_COUNT_MODE) };
#undef ND2_COUNT_MODE
