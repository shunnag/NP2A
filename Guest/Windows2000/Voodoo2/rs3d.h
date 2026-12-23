/* NP2A-RS Windows 2000 3D interface. Public data shared by the test
 * application and WDM driver. All requests are copied by the I/O manager.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS3D_H
#define RS3D_H

static const GUID rs3dInterface =
    {0x7428070c,0xde91,0x4cb4,{0x80,0x3f,0x86,0xcb,0x89,0xb2,0x1f,0x8c}};
#define RS3D_HARDWARE_ID "PCI\\VEN_121A&DEV_0002&SUBSYS_5253121A"
#define RS3D_REQUEST(id) CTL_CODE(FILE_DEVICE_UNKNOWN, id, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define RS3D_INFO   RS3D_REQUEST(0x860)
#define RS3D_MODE   RS3D_REQUEST(0x861)
#define RS3D_DRAW   RS3D_REQUEST(0x862)
#define RS3D_READY  RS3D_REQUEST(0x863)
#define RS3D_PIXEL  RS3D_REQUEST(0x864)
#define RS3D_LEAVE  RS3D_REQUEST(0x865)
#define RS3D_MAX_TRIANGLES 512

typedef struct { ULONG role, count; } RS3DInfo;
typedef struct { ULONG width, height; } RS3DMode;
typedef struct { ULONG x, y; } RS3DPoint;
/* X/Y are screen coordinates, Z in [0,65535]. All three are IEEE binary32
 * bit patterns. Diffuse colour is packed ARGB. Alpha is currently ignored. */
typedef struct { ULONG x, y, color, z; } RS3DVertex;
typedef struct {
    ULONG background, triangles;
    RS3DVertex v[3 * RS3D_MAX_TRIANGLES];
} RS3DScene;
#define RS3D_BYTES(n) (2 * sizeof(ULONG) + 3 * (n) * sizeof(RS3DVertex))
#endif
