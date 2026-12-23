/* Original geometry for the dynamic scanout test. The WDM driver contains
 * packed projections, not rendered pictures. A second implementation uses
 * the coordinates to calculate register planes without a command FIFO.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_ORBIT_H
#define RS_V2_ORBIT_H
#include "transport.h"
#include "motion.h"

static V2Vector orbit_rotate(V2Vector v, double tilt, double turn, double roll)
{
    double a = v.y * cos(tilt) - v.z * sin(tilt);
    double b = v.y * sin(tilt) + v.z * cos(tilt);
    double x = v.x * cos(turn) + b * sin(turn);
    double z = b * cos(turn) - v.x * sin(turn);
    return (V2Vector){x * cos(roll) - a * sin(roll), a * cos(roll) + x * sin(roll), z};
}

static void orbit_project(Projection *out, unsigned frame)
{
    const double tau = 6.283185307179586;
    double angle = tau * frame / ORBIT_FRAMES;
    for (int ring = 0; ring < 2; ++ring) {
        double tilt = (ring ? -1 : 1) * tau/8 + .38*sin(angle);
        double roll = -.26 + .25*sin(2*angle);
        for (int i = 0; i < RIM; ++i) {
            double u = tau * i / RIM;
            for (int j = 0; j < TUBE; ++j) {
                double v = tau * j / TUBE;
                V2Vector n = {cos(u)*cos(v), sin(u)*cos(v), sin(v)};
                V2Vector p = {.228*cos(u)+.060*n.x+(ring ? .145 : -.145),
                              .228*sin(u)+.060*n.y, .060*n.z};
                n = orbit_rotate(n, tilt, angle, roll);
                p = orbit_rotate(p, tilt, angle, roll);
                double scale = 1040 / (1 - p.z * .42);
                long x = lround(16 * (512 + p.x * scale));
                long y = lround(16 * (384 + p.y * scale));
                /* At 16 depth units per projected unit two nearly edge-on
                   faces overflow a signed Z derivative. Eight fits all 72
                   views without changing the chip's rejection threshold. */
                long z = lround(32768 - p.z * scale * 8);
                if (x < 0 || x >= 16384 || y < 0 || y >= 12288 || z < 0 || z > 65535) abort();
                double key = fmax(0, -.46*n.x - .78*n.y + .42*n.z);
                double bounce = fmax(0, .66*n.x + .72*n.y + .2*n.z);
                double specular = fmax(0, -.28*n.x - .46*n.y + .842*n.z);
                double rim = 1 - fabs(n.z);
                unsigned rgb = v2_tint(ring ? 0xff782d : 0x1fc8ef,
                                       .23 + .95*key + .38*bounce + .31*rim*rim,
                                       255*pow(specular, 25) + 20*rim*rim);
                *out++ = (Projection){(uint16_t)x, (uint16_t)y, (uint16_t)z, (uint16_t)rgb, rgb >> 16};
            }
        }
    }
}

static void orbit_background(V2Stream *out)
{
    v2_backdrop(out, 1024, 768);
    v2_push(out, V2_FBZ, V2_BACK | V2_WRITE_Z | 1);
    v2_push(out, V2_ZA, 0xffff);
    v2_push(out, V2_FILL, 0);
    v2_push(out, V2_FBZ, V2_BACK | V2_WRITE_Z | V2_TEST_Z | V2_LT | V2_RGB | 1);
    v2_push(out, V2_COLOR_PATH, V2_CLAMP);
}

static unsigned orbit_prefix(V2Stream *fifo, V2Stream *scratch, unsigned ring, unsigned words)
{
    orbit_background(scratch);
    unsigned index = (v2_pack_at(fifo, scratch, true, ring) - ring) / 4;
    if (fifo->n < 2 || fifo->words[fifo->n-2].offset != V2_CMD_BUMP ||
        fifo->words[fifo->n-2].value != index || index + words + 2 >= (0x400000 - ring)/4) abort();
    fifo->n -= 2; /* publish the background and vertices together */
    return index;
}
#endif
