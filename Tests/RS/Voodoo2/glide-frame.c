/* Build only in a temporary 32-bit Win32 test with a caller-supplied
 * Glide source tree. All FIFO storage is private RAM in user space.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <3dfx.h>
#include <glidesys.h>
#include <fxdll.h>
#include <glide.h>
#include "fxglide.h"
#include "motion.h"

struct _GlideRoot_s GR_CDECL _GlideRoot;
static GrGC context;
static GrVertex vertices[ORBIT_POINTS];

__declspec(dllimport) void __stdcall ExitProcess(unsigned long);

/* This is a single preallocated frame. There is no ring wrap here. */
void GR_CDECL _FifoMakeRoom(FxI32 size, const char *name, int line)
{
    (void)size;
    (void)name;
    (void)line;
    ExitProcess(37);
}

int glide_frame(const Projection *p, unsigned *words)
{
    _Static_assert(sizeof(FxU32) == 4 && sizeof(unsigned long) == 4, "Win32 producer");
    _GlideRoot.curGC = &context;
    /* Same component biases as gpci.c. No board initialization. */
    _GlideRoot.pool.fBiasHi = 32768.0f;
    _GlideRoot.pool.fBiasLo = 8388608.0f;
    context.state.cull_mode = GR_CULL_DISABLE;
    context.state.paramIndex = STATE_REQUIRES_IT_DRGB | STATE_REQUIRES_OOZ;
    context.cmdTransportInfo.fifoPtr = (FxU32 *)words;
    context.cmdTransportInfo.fifoRoom = TRI_LIST_WORDS * 4;
    _grRebuildDataList();
    if (_GlideRoot.curTriSize != 48 || _GlideRoot.curVertexSize != 16) return 0;
    for (unsigned i = 0; i < ORBIT_POINTS; ++i) {
        GrVertex *v = vertices+i;
        v->x = p[i].x * (1.0f/16);
        v->y = p[i].y * (1.0f/16);
        v->r = p[i].r;
        v->g = p[i].bg >> 8;
        v->b = p[i].bg & 255;
        v->ooz = p[i].z;
    }
    for (unsigned r = 0; r < 2; ++r) {
        GrVertex *base = vertices + r*RIM*TUBE;
        for (unsigned u = 0; u < RIM; ++u) {
            const GrVertex *a = base + TUBE*u, *b = base + TUBE*((u+1)%RIM);
            for (unsigned v = 0; v < TUBE; ++v) {
                unsigned next = (v+1)%TUBE;
                grDrawTriangle(a+v, b+v, a+next);
                grDrawTriangle(b+v, a+next, b+next);
            }
        }
    }
    return context.cmdTransportInfo.fifoRoom == 0 &&
           context.cmdTransportInfo.fifoPtr == (FxU32 *)words + TRI_LIST_WORDS;
}
