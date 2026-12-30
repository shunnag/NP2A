/* One complete orbit, two interlocked rings. Float packets use exact
 * 1/16-pixel coordinates. The producer also runs in the Windows 2000
 * driver, so expansion uses only integer instructions and small locals.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_MOTION_H
#define RS_V2_MOTION_H

enum {
    ORBIT_FRAMES = 72, RIM = 32, TUBE = 12, ORBIT_POINTS = 2*RIM*TUBE,
    ORBIT_PACKETS = 4*RIM, ORBIT_WORDS = ORBIT_PACKETS + 2*RIM*(TUBE+1)*2*4,
    TRI_LIST_COUNT = 4*RIM*TUBE, TRI_LIST_WORDS = TRI_LIST_COUNT*(1+3*4)
};
typedef struct { unsigned short x, y, z, bg, r; } Projection;
#ifdef V2_GLIDE
enum { SUBMIT_WORDS = V2_GLIDE == 3 ? ORBIT_WORDS : TRI_LIST_WORDS };
#endif

#if defined(ORBIT_EMIT) || defined(ORBIT_VERIFY)
static unsigned orbit_float(unsigned value, unsigned frac)
{
    if (!value) return 0;
    unsigned bit = 31u - (unsigned)__builtin_clz(value);
    return ((127 + bit - frac) << 23) | ((value << (23 - bit)) & 0x7fffff);
}
#endif

#ifdef ORBIT_EMIT
/* Each strip traverses one tube cross-section. Two commands cover the
   seam as well as the 24 interior vertices. Packet 3, packed RGB and Z. */
static unsigned orbit_emit(void *context, const Projection *points, unsigned index)
{
    for (unsigned ring = 0; ring < 2; ++ring) {
        for (unsigned u = 0; u < RIM; ++u) {
            for (unsigned i = 0; i < 2*(TUBE+1); ++i) {
                if (!i || i == 14) {
                    unsigned n = i ? 2*(TUBE+1)-14 : 14;
                    ORBIT_EMIT(context, index++, 0x10001403u | (n << 6) | (i ? 16 : 8));
                }
                unsigned row = (u + (i & 1)) % RIM;
                const Projection *v = points + row*TUBE + i/2%TUBE;
                ORBIT_EMIT(context, index++, orbit_float(v->x, 4));
                ORBIT_EMIT(context, index++, orbit_float(v->y, 4));
                ORBIT_EMIT(context, index++, (v->r << 16) | v->bg);
                ORBIT_EMIT(context, index++, orbit_float(v->z, 0));
            }
        }
        points += RIM*TUBE;
    }
    return index;
}
#endif
#endif
