// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// One outstanding clear + opaque RGB/Z submission, owned by the core thread.
// No guest memory is shared. Results expire on the next submission.
#ifndef RS_V2_METAL_H
#define RS_V2_METAL_H
#include <stdint.h>
#include <stdbool.h>

enum { RS_V2_TRIANGLES = 2048, RS_V2_TEXELS = 256 * 256 };
typedef struct {
    int32_t x0, y0, x1, y1, x2, y2; // 12.4; positive edge orientation
    int32_t start[4], dx[4], dy[4]; // RGB or S,T,1/W and Z in native fixed-point units
} RSv2Triangle;
// Only a modulated texture needs a second set of interpolators.
typedef struct {
    int32_t start[3], dx[3], dy[3];
} RSv2Color;
typedef struct {
    uint32_t width, height, stride, step, rgb, z, texture_mode; // zero selects RGB
    uint32_t z_mask; // fbzMode bits 5..7, in LT, EQ, GT order
    uint32_t combine; // 0 replace, 1 multiply by RGB, 2 multiply by texture
    uint32_t masked; // bits to skip after coverage but before depth testing
} RSv2Surface;
typedef struct {
    const uint16_t *color, *depth;
    uint32_t drawn[2], rejected[2], masked[2], written[2];
} RSv2Result;

bool rs_v2_metal_available(void);
bool rs_v2_metal_submit(const RSv2Surface *, const RSv2Triangle *, unsigned count,
                        const uint16_t *texels, const RSv2Color *colors);
bool rs_v2_metal_finish(unsigned cards, unsigned count, RSv2Result *);
void rs_v2_metal_close(void);
#endif
