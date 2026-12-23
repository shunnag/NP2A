/* The optional Win32 producer may submit one fixed pose. Verify every
 * word against driver-owned points BEFORE the first device access.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_LIST_H
#define RS_V2_LIST_H

static int v2_point_matches(const Projection *p, const unsigned *w)
{
    return w[0] == orbit_float(p->x, 4) && w[1] == orbit_float(p->y, 4) &&
           w[2] == ((unsigned)p->r << 16 | p->bg) && w[3] == orbit_float(p->z, 0);
}

static int v2_expected_list(const Projection *pose, const unsigned *w, unsigned bytes, int strips)
{
    _Static_assert(TUBE == 12, "recalculate the 15 + 11 CVG packet headers");
    if (!w || bytes != (strips ? ORBIT_WORDS : TRI_LIST_WORDS) * sizeof(*w)) return 0;
    for (unsigned ring = 0; ring < 2; ++ring) {
        for (unsigned i = 0; i < RIM; ++i) {
            if (strips) {
                /* CVG splits 26 vertices at the first packet's limit.
                   This is a 15 + 11 split, unlike the driver's 14 + 12. */
                for (unsigned k = 0; k < 2*(TUBE+1); ++k, w += 4) {
                    if (k == 0 && *w++ != 0x120017cbu) return 0;
                    if (k == 15 && *w++ != 0x120016d3u) return 0;
                    unsigned row = (i + (k & 1)) % RIM;
                    if (!v2_point_matches(pose + row*TUBE + k/2%TUBE, w)) return 0;
                }
                continue;
            }
            /* One packet per triangle. The hardware strip would have
               emitted vertices j, j+1 and j+2 at each step. */
            for (unsigned j = 0; j < 2*TUBE; ++j) {
                if (*w++ != 0x120014c3u) return 0; /* packed RGB + Z, cull off, independent */
                for (unsigned k = j; k < j+3; ++k, w += 4) {
                    unsigned row = (i + (k & 1)) % RIM;
                    if (!v2_point_matches(pose + row*TUBE + k/2%TUBE, w)) return 0;
                }
            }
        }
        pose += RIM*TUBE;
    }
    return 1;
}
#endif
