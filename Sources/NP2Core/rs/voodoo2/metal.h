// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Optional, synchronous accelerator for complete opaque RGB + Z batches.
// No guest pointers cross into Metal. Results expire on the next call.
#ifndef RS_V2_METAL_H
#define RS_V2_METAL_H
#include <stdint.h>
#include <stdbool.h>

enum { RS_V2_TRIANGLES = 2048 };
typedef struct {
    int32_t x0, y0, x1, y1, x2, y2; // 12.4; positive edge orientation
    int32_t start[4], dx[4], dy[4]; // RGBA slot 3 holds Z, 12 fractional bits
} RSv2Triangle;
typedef struct {
    uint32_t width, height, stride, step, rgb, z;
} RSv2Surface;
typedef struct {
    const uint16_t *color, *depth;
    uint32_t drawn[2], rejected[2], written[2];
} RSv2Result;

bool rs_v2_metal_draw(const RSv2Surface *, const RSv2Triangle *, unsigned count, RSv2Result *);
void rs_v2_metal_close(void);
#endif
