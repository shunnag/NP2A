/* Direct3D 7 DDI for the isolated display driver. One live render target
 * and one opaque command stream. No user-selected address reaches RS3D.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "dp2.h"

static Frame *owner;
static PDD_DIRECTDRAW_LOCAL local;
static DWORD next_id;

// All context operations share the same lock as the display mapping.
static void clear_context(void)
{
    if (owner) EngFreeMem(owner);
    owner = NULL;
    local = NULL;
}
static DWORD APIENTRY rs_new(D3DNTHAL_CONTEXTCREATEDATA *d)
{
    d->ddrval = DDERR_UNSUPPORTED;
    if (!d->lpDDS || !d->lpDDS->lpGbl) return DDHAL_DRIVER_HANDLED;
    DD_SURFACE_GLOBAL *s = d->lpDDS->lpGbl;
    DWORD caps = d->lpDDS->ddsCaps.dwCaps;
    PDD_SURFACE_LOCAL zs = d->lpDDSZLcl;
    DD_SURFACE_GLOBAL *zg = zs ? zs->lpGbl : NULL;
    if (zs && (!zg ||
               (zs->ddsCaps.dwCaps & (DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY | DDSCAPS_SYSTEMMEMORY)) !=
                   (DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY) ||
               !(zs->dwFlags & DDRAWISURF_HASPIXELFORMAT) || !is_z16(&zg->ddpfSurface) ||
               zg->wWidth != s->wWidth || zg->wHeight != s->wHeight))
        return DDHAL_DRIVER_HANDLED;
    if (!(caps & DDSCAPS_VIDEOMEMORY) || (caps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_ZBUFFER)) ||
        !targets_valid(s->fpVidMem, s->wWidth, s->wHeight, s->lPitch, zg ? zg->fpVidMem : 0,
                       zg ? zg->lPitch : 0))
        return DDHAL_DRIVER_HANDLED;

    EngAcquireSemaphore(lock);
    if (!owner && primary && (owner = EngAllocMem(FL_ZERO_MEMORY, sizeof(Frame), 0x44443352))) {
        local = d->lpDDLcl;
        owner->target.base = s->fpVidMem;
        owner->target.pitch = s->lPitch;
        owner->target.draw.width = s->wWidth;
        owner->target.draw.height = s->wHeight;
        if (d->lpDDS->lpSurfMore) owner->handle = d->lpDDS->lpSurfMore->dwSurfaceHandle;
        if (zg) {
            owner->target.depth = zg->fpVidMem;
            owner->target.zPitch = zg->lPitch;
            if (zs->lpSurfMore) owner->zHandle = zs->lpSurfMore->dwSurfaceHandle;
            owner->z = 1;
            owner->zWrite = 1;
            owner->zFunc = 4; // D3D default LESSEQUAL
            xpdm_report(XP_DEPTH, zg->fpVidMem);
            xpdm_report(XP_ZPITCH, zg->lPitch);
        }
        if (!++next_id) ++next_id;
        owner->id = next_id;
        owner->fill = 3;
        owner->shade = 2;
        owner->cull = 3;
        d->dwhContext = owner->id;
        d->ddrval = DD_OK;
        xpdm_report(XP_PITCH, s->lPitch);
        xpdm_report(XP_SHAPE, (s->wHeight << 16) | s->wWidth);
    }
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_end(D3DNTHAL_CONTEXTDESTROYDATA *d)
{
    EngAcquireSemaphore(lock);
    if (owner && d->dwhContext == owner->id) clear_context();
    EngReleaseSemaphore(lock);
    d->ddrval = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_extra(PDD_CREATESURFACEEXDATA d)
{
    // No texture handles. Invalidate the target if DirectDraw releases it.
    PDD_SURFACE_LOCAL s = d->lpDDSLcl;
    if (s && s->lpGbl && !s->lpGbl->fpVidMem && s->lpSurfMore) {
        EngAcquireSemaphore(lock);
        if (owner && local == d->lpDDLcl && s->lpSurfMore->dwSurfaceHandle &&
            (owner->handle == s->lpSurfMore->dwSurfaceHandle ||
             owner->zHandle == s->lpSurfMore->dwSurfaceHandle))
            clear_context();
        EngReleaseSemaphore(lock);
    }
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_free_local(PDD_DESTROYDDLOCALDATA d)
{
    EngAcquireSemaphore(lock);
    if (local == d->pDDLcl) clear_context();
    EngReleaseSemaphore(lock);
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_set(D3DNTHAL_SETRENDERTARGETDATA *d)
{
    d->ddrval = DDERR_UNSUPPORTED;
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_vfy(D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA *d)
{
    EngAcquireSemaphore(lock);
    d->dwNumPasses = 1;
    d->ddrval = owner && owner->id == d->dwhContext && !owner->tex ? DD_OK : DDERR_UNSUPPORTED;
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_state(PDD_GETDRIVERSTATEDATA d)
{
    d->ddRVal = DDERR_UNSUPPORTED;
    return DDHAL_DRIVER_HANDLED;
}

// Windows 2000 SP4 on this PC-98 has a 2 GiB process address space.
// Validate the full byte range before pinning. An application never
// supplies the buffer that receives the generated command stream.
static const BYTE *block(DWORD base, DWORD offset, DWORD size)
{
    if (!process_range(base, offset, size)) return NULL;
    return (const BYTE *)(base + offset);
}
static const BYTE *surface_block(PDD_SURFACE_LOCAL s, DWORD offset, DWORD size)
{
    if (!s || !(s->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) || !s->lpGbl ||
        !allow(offset, size, s->lpGbl->dwLinearSize))
        return NULL;
    return block(s->lpGbl->fpVidMem, offset, size);
}
static DWORD APIENTRY rs_dp2(D3DNTHAL_DRAWPRIMITIVES2DATA *d)
{
    // dwVertexSize and ddrval share storage.
    DWORD size = d->dwVertexSize;
    d->dwErrorOffset = 0;
    d->ddrval = DDERR_UNSUPPORTED;
    DWORD supported =
        D3DNTHALDP2_USERMEMVERTICES | D3DNTHALDP2_SWAPVERTEXBUFFER | D3DNTHALDP2_SWAPCOMMANDBUFFER;
    if (d->dwFlags & ~supported || size > 128 || d->dwVertexLength > 32768 || d->dwCommandLength > 65536 ||
        !d->dwCommandLength)
        return DDHAL_DRIVER_HANDLED;
    Vertices vp = {0};
    if (d->dwVertexLength) {
        vp.bytes = d->dwVertexLength * size;
        vp.stride = size;
        vp.type = d->dwVertexType;
        if (d->dwFlags & D3DNTHALDP2_USERMEMVERTICES)
            vp.v = block((DWORD)d->lpVertices, d->dwVertexOffset, vp.bytes);
        else
            vp.v = surface_block(d->lpDDVertex, d->dwVertexOffset, vp.bytes);
        if (!size || !vp.v) return DDHAL_DRIVER_HANDLED;
    }
    const BYTE *data = surface_block(d->lpDDCommands, d->dwCommandOffset, d->dwCommandLength);
    if (!data) return DDHAL_DRIVER_HANDLED;
    HANDLE ch = EngSecureMem((PVOID)data, d->dwCommandLength), vh = NULL;
    if (!ch) return DDHAL_DRIVER_HANDLED;
    if (vp.bytes && !(vh = EngSecureMem((PVOID)vp.v, vp.bytes))) {
        EngUnsecureMem(ch);
        return DDHAL_DRIVER_HANDLED;
    }
    EngAcquireSemaphore(lock);
    Frame *f = owner;
    if (f && f->id == d->dwhContext && primary) {
        DWORD off = 0;
        BOOL ok = commands(f, data, d->dwCommandLength, &vp, &off);
        if (ok && f->dirty && !f->inside) {
            Render *r = &f->target;
            if (r->depth) xpdm_report(XP_INDEXED, f->indexed);
            ok = request(primary->port, TEST_SCENE, r, RENDER_BYTES(r->draw.scene.triangles), NULL, 0);
            f->dirty = FALSE;
        }
        if (ok)
            d->ddrval = DD_OK;
        else {
            f->failed = TRUE;
            d->dwErrorOffset = off;
            xpdm_report(XP_REJECTED, off);
        }
    }
    EngReleaseSemaphore(lock);
    if (vh) EngUnsecureMem(vh);
    EngUnsecureMem(ch);
    return DDHAL_DRIVER_HANDLED;
}
static BOOL same(const GUID *left, const GUID *right)
{
    for (unsigned i = 0; i < sizeof(GUID); i++)
        if (((const BYTE *)left)[i] != ((const BYTE *)right)[i]) return FALSE;
    return TRUE;
}
static DWORD APIENTRY rs_info(PDD_GETDRIVERINFODATA d)
{
    static DD_MISCELLANEOUS2CALLBACKS ext = {.dwSize = sizeof(ext),
                                             .dwFlags = DDHAL_MISC2CB32_CREATESURFACEEX |
                                                        DDHAL_MISC2CB32_DESTROYDDLOCAL |
                                                        DDHAL_MISC2CB32_GETDRIVERSTATE,
                                             .GetDriverState = rs_state,
                                             .CreateSurfaceEx = rs_extra,
                                             .DestroyDDLocal = rs_free_local};
    static D3DNTHAL_CALLBACKS2 b = {
        .dwSize = sizeof(b), .dwFlags = D3DNTHAL2_CB32_SETRENDERTARGET, .SetRenderTarget = rs_set};
    static D3DNTHAL_CALLBACKS3 c = {
        sizeof(c), D3DNTHAL3_CB32_VALIDATETEXTURESTAGESTATE | D3DNTHAL3_CB32_DRAWPRIMITIVES2,
        NULL,      NULL,
        rs_vfy,    rs_dp2};
    const void *p = NULL;
    DWORD size = 0;
    static D3DNTHAL_D3DEXTENDEDCAPS x = {.dwSize = sizeof(x),
                                         .dwMaxAnisotropy = 1,
                                         .dwMaxTextureAspectRatio = 1,
                                         .dwMaxTextureRepeat = 1,
                                         .dwFVFCaps = 1,
                                         .dwTextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 |
                                                            D3DTEXOPCAPS_SELECTARG2,
                                         .wMaxTextureBlendStages = 1,
                                         .wMaxSimultaneousTextures = 1};
    const GUID *id = &d->guidInfo;
    // NT5 can enumerate our single 16-bit, stencil-free format from
    // DDBD_16 alone. Leave the optional extended format query to the
    // runtime. Inspect the actual Z surface again at context creation.
    if (same(id, &GUID_D3DExtendedCaps)) {
        p = &x;
        size = sizeof(x);
    } else if (same(id, &GUID_Miscellaneous2Callbacks)) {
        p = &ext;
        size = sizeof(ext);
    } else if (same(id, &GUID_D3DCallbacks2)) {
        p = &b;
        size = sizeof(b);
    } else if (same(id, &GUID_D3DCallbacks3)) {
        p = &c;
        size = sizeof(c);
    } else if (same(id, &GUID_D3DParseUnknownCommandCallback)) {
        // This query supplies a pointer to a system helper. We never
        // dispatch unknown commands or call back through that pointer.
        d->ddRVal = DD_OK;
        d->dwActualSize = 0;
        return DDHAL_DRIVER_HANDLED;
    } else {
        d->ddRVal = DDERR_CURRENTLYNOTAVAIL;
        d->dwActualSize = 0;
        return DDHAL_DRIVER_HANDLED;
    }
    if (!d->lpvData || !d->dwExpectedSize) {
        d->ddRVal = DDERR_INVALIDPARAMS;
        d->dwActualSize = 0;
        return DDHAL_DRIVER_HANDLED;
    }
    for (unsigned i = 0; i < min(size, d->dwExpectedSize); ++i)
        ((BYTE *)d->lpvData)[i] = ((const BYTE *)p)[i];
    d->dwActualSize = size;
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
static void init_d3d(DD_HALINFO *info)
{
    static D3DNTHAL_GLOBALDRIVERDATA g;
    static D3DNTHAL_CALLBACKS b;
    g.dwSize = sizeof(g);
    g.dwNumVertices = 1024;
    g.dwNumClipVertices = 20;
    D3DNTHALDEVICEDESC_V1 *h = &g.hwCaps;
    h->dwSize = sizeof(*h);
    h->dwFlags = D3DDD_COLORMODEL | D3DDD_DEVCAPS | D3DDD_TRICAPS | D3DDD_DEVICERENDERBITDEPTH |
                 D3DDD_DEVICEZBUFFERBITDEPTH | D3DDD_MAXVERTEXCOUNT;
    h->dcmColorModel = D3DCOLOR_RGB;
    h->dwDevCaps = D3DDEVCAPS_FLOATTLVERTEX | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                   D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_CANRENDERAFTERFLIP |
                   D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_DRAWPRIMITIVES2 |
                   D3DDEVCAPS_HWRASTERIZATION;
    h->dwDeviceRenderBitDepth = DDBD_32;
    h->dwDeviceZBufferBitDepth = DDBD_16;
    h->dpcTriCaps.dwZCmpCaps = D3DPCMPCAPS_LESS;
    h->dwMaxVertexCount = 65535;
    h->dpcLineCaps.dwSize = h->dpcTriCaps.dwSize = sizeof(D3DPRIMCAPS);
    h->dpcTriCaps.dwMiscCaps = D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW;
    h->dpcTriCaps.dwShadeCaps = D3DPSHADECAPS_COLORFLATRGB | D3DPSHADECAPS_COLORGOURAUDRGB;
    h->dpcTriCaps.dwRasterCaps = D3DPRASTERCAPS_SUBPIXEL | D3DPRASTERCAPS_ZTEST;
    h->dpcTriCaps.dwSrcBlendCaps = D3DPBLENDCAPS_ONE;
    h->dpcTriCaps.dwDestBlendCaps = D3DPBLENDCAPS_ZERO;
    b.dwSize = sizeof(b);
    b.ContextCreate = rs_new;
    b.ContextDestroy = rs_end;
    info->lpD3DGlobalDriverData = &g;
    info->lpD3DHALCallbacks = &b;
    info->dwFlags = DDHALINFO_GETDRIVERINFOSET;
    info->GetDriverInfo = rs_info;
}
