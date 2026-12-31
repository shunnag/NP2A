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

__declspec(dllimport) void __stdcall ExitProcess(unsigned long);

/* This is a single preallocated frame. There is no ring wrap here. */
void GR_CDECL _FifoMakeRoom(FxI32 size, const char *name, int line)
{
    (void)size;
    (void)name;
    (void)line;
    ExitProcess(37);
}

#ifdef GLIDE3
/* The CVG dispatcher also links points, lines, AA and lazy state
 * validation. Our only supported state is a fixed RGB+Z strip. */
void _grValidateState(void) { ExitProcess(38); }
#define UNUSED_POINTS(name) void FX_CSTYLE name(FxI32 a, FxI32 b, void *p) { ExitProcess(39); }
#define UNUSED_PRIM(name) void FX_CSTYLE name(FxI32 a, FxI32 b, FxI32 c, void *p) { ExitProcess(39); }
UNUSED_POINTS(_grDrawPoints)
UNUSED_POINTS(_grAADrawPoints)
UNUSED_PRIM(_grDrawLineStrip)
UNUSED_PRIM(_grAADrawLineStrip)
UNUSED_PRIM(_grAADrawTriangles)
UNUSED_PRIM(_grAAVpDrawTriangles)

extern void FX_CSTYLE _grDrawVertexList(FxU32, FxU32, FxI32, FxI32, void *);
typedef struct { float x, y; FxU32 rgb; float z; } Vertex;
static GrTriSetupProcVector triangle_setup;
static Vertex strip[2*(TUBE+1)];

int glide_frame(const Projection *p, unsigned *words)
{
    _Static_assert(sizeof(Vertex) == 16 && sizeof(FxU32) == 4, "Win32 strip");
    _GlideRoot.curGC = &context;
    context.curArchProcs.coorTriSetupVector = &triangle_setup;
    context.curArchProcs.drawVertexList = _grDrawVertexList;
    context.cmdTransportInfo.fifoPtr = (FxU32 *)words;
    context.cmdTransportInfo.fifoRoom = ORBIT_WORDS * 4;
    context.state.grCoordinateSpaceArgs.coordinate_space_mode = GR_WINDOW_COORDS;
    context.state.cull_mode = GR_CULL_DISABLE;
    context.state.paramIndex = STATE_REQUIRES_IT_DRGB | STATE_REQUIRES_OOZ;
    grVertexLayout(GR_PARAM_XY, 0, GR_PARAM_ENABLE);
    grVertexLayout(GR_PARAM_PARGB, 8, GR_PARAM_ENABLE);
    grVertexLayout(GR_PARAM_Z, 12, GR_PARAM_ENABLE);
    if (context.state.invalid != vtxlayoutBIT) return 0;
    _grRebuildDataList();
    context.state.invalid = 0;
    if (context.state.vData.vSize != 16 || context.cmdTransportInfo.cullStripHdr != 0x12001403u) return 0;
    FxU32 initial = _GlideRoot.stats.trisProcessed;
    for (unsigned r = 0; r < 2; ++r, p += RIM*TUBE) {
        for (unsigned u = 0; u < RIM; ++u) {
            for (unsigned i = 0; i < 2*(TUBE+1); ++i) {
                const Projection *v = p + TUBE*((u+(i&1))%RIM) + i/2%TUBE;
                strip[i].x = v->x * (1.0f/16);
                strip[i].y = v->y * (1.0f/16);
                strip[i].rgb = ((FxU32)v->r << 16) | v->bg;
                strip[i].z = v->z;
            }
            grDrawVertexArrayContiguous(GR_TRIANGLE_STRIP, 2*(TUBE+1), strip, sizeof(Vertex));
        }
    }
    return _GlideRoot.stats.trisProcessed - initial == TRI_LIST_COUNT &&
           context.cmdTransportInfo.fifoRoom == 0 &&
           context.cmdTransportInfo.fifoPtr == (FxU32 *)words + ORBIT_WORDS;
}
#else
static GrVertex vertices[ORBIT_POINTS];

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
#endif
