/* Wide linear framebuffer mappings. Depth has no colour alias.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "rgba.h"

static void map_rgba(BOOL commit)
{
    unsigned format = g.lock_format, layout = g.lock_layout;
    unsigned flip = format < 4 ? lfb_pair_swap(layout) : 0;
    for (unsigned y = 0; y < g.state.height; ++y) {
        DWORD *video = (DWORD *)((BYTE *)g.rect.pBits + y * g.rect.Pitch);
        unsigned row = mapped_offset(y);
        for (unsigned x = 0; x < g.state.width; ++x) {
            unsigned i = row + (x ^ flip);
            DWORD before = lfb_rgba_encode(video[x], layout, format);
            if (!commit) {
                if (format >= 4) linear.wide[i] = before;
                else linear.narrow[i] = (WORD)before;
            } else {
                DWORD now = format >= 4 ? linear.wide[i] : linear.narrow[i];
                if (now != before) video[x] = lfb_rgba_decode(now, layout, format, g.state.lfb_alpha);
            }
        }
    }
}

// H5 32 bpp auxiliary access. D3D8 never locks the D24S8 surface.
// Pair it with a lockable XRGB staging target, then restore the
// previous binding before returning control to the caller.
static BOOL aux_transfer(IDirect3DSurface8 *stage, DWORD action, const D3DRECT *area)
{
    unsigned serial = display_query(RS8_GLIDE_AUX_QUERY);
    if ((serial & 0xffff0000u) != RS8_GLIDE_AUX_REPLY) return FALSE;
    IDirect3DSurface8 *saved = NULL, *depth = NULL;
    BOOL ok = success(IDirect3DDevice8_GetRenderTarget(g.dev, &saved)) && saved &&
              success(IDirect3DDevice8_GetDepthStencilSurface(g.dev, &depth)) && depth &&
              success(IDirect3DDevice8_SetRenderTarget(g.dev, stage, depth));
    if (ok) {
        ok = success(IDirect3DDevice8_SetRenderState(g.dev, D3DRS_ZBIAS, action)) &&
             success(IDirect3DDevice8_Clear(g.dev, area ? 1 : 0, area, D3DCLEAR_TARGET, action, 1.f, 0));
        // A previous ZBIAS can be a consumed page-rotation request.
        // The next draw reinstalls the Glide bias with the other state.
        if (!success(IDirect3DDevice8_SetRenderState(g.dev, D3DRS_ZBIAS, 0))) ok = FALSE;
        if (!success(IDirect3DDevice8_SetRenderTarget(g.dev, saved, depth))) {
            g.aux_detached = TRUE;
            ok = FALSE;
        }
        g.dirty = TRUE;
    }
    if (depth) IDirect3DSurface8_Release(depth);
    if (saved) IDirect3DSurface8_Release(saved);
    // Flush any DP2 records retained by the runtime. A successful
    // Clear alone does not prove the transfer reached the driver.
    D3DLOCKED_RECT view;
    if (!ok || !success(IDirect3DSurface8_LockRect(stage, &view, NULL, D3DLOCK_READONLY)) ||
        !success(IDirect3DSurface8_UnlockRect(stage))) return FALSE;
    return display_query(RS8_GLIDE_AUX_QUERY) == (RS8_GLIDE_AUX_REPLY | ((serial + 1) & 0xffff));
}

static BOOL aux_linear(IDirect3DSurface8 *stage, BOOL read)
{
    if (g.aux_area.x2)
        return aux_transfer(stage, read ? RS8_GLIDE_AUX_RECT_READ : RS8_GLIDE_AUX_RECT_WRITE, &g.aux_area);
    return aux_transfer(stage, read ? RS8_GLIDE_AUX_READ : RS8_GLIDE_AUX_WRITE, NULL);
}

static IDirect3DSurface8 *aux_snapshot(void)
{
    IDirect3DSurface8 *stage = NULL;
    // The default auxiliary surface can be larger than a texture
    // colour target. Allocate a matching surface even for a small read.
    unsigned w = g.tb.depth_on ? g.tb.aux.width : g.pp.BackBufferWidth;
    unsigned h = g.tb.depth_on ? g.tb.aux.height : g.pp.BackBufferHeight;
    if (!g.wide_pixel || g.pp.AutoDepthStencilFormat != D3DFMT_D24S8 ||
        (display_query(RS8_GLIDE_AUX_QUERY) & 0xffff0000u) != RS8_GLIDE_AUX_REPLY ||
        !success(IDirect3DDevice8_CreateRenderTarget(g.dev, w, h,
                 D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, TRUE, &stage)) || !stage) return NULL;
    if (aux_linear(stage, TRUE)) return stage;
    IDirect3DSurface8_Release(stage);
    return NULL;
}

static void map_pair32(BOOL commit)
{
    unsigned layout = g.lock_layout, format = g.lock_format;
    for (unsigned y = 0; y < g.state.height; ++y) {
        DWORD *color = (DWORD *)((BYTE *)g.rect.pBits + y * g.rect.Pitch);
        DWORD *depth = (DWORD *)((BYTE *)g.rect_z.pBits + y * g.rect_z.Pitch);
        uint32_t *row = linear.wide + mapped_offset(y);
        for (unsigned x = 0; x < g.state.width; ++x) {
            LfbPair32 p = {color[x], depth[x]};
            if (commit) {
                LfbPair32 v = lfb_pair32_decode(p, row[x], layout, format, g.state.lfb_alpha, TRUE);
                if (v.color != p.color) color[x] = v.color;
                if (v.depth != p.depth) depth[x] = v.depth;
            } else row[x] = lfb_pair32_encode(p, layout, format);
        }
    }
}

static void map_aux(BOOL commit)
{
    unsigned layout = g.lock_layout;
    unsigned flip = lfb_pair_swap(layout);
    for (unsigned y = 0; y < g.state.height; ++y) {
        DWORD *video = (DWORD *)((BYTE *)g.rect.pBits + y * g.rect.Pitch);
        unsigned offset = mapped_offset(y);
        if (g.lock_type == READ_BUFFER) {
            lfb_aux32_read(linear.wide + offset, video, g.state.width);
            continue;
        }
        for (unsigned x = 0; x < g.state.width; ++x) {
            if (g.lock_format == LFB_ZA16) {
                WORD *out = linear.narrow + offset + (x ^ flip);
                WORD v = commit ? *out : (WORD)(video[x] >> 16);
                if (layout & LFB_BYTES) v = __builtin_bswap16(v);
                if (!commit) *out = v;
                else if (v != video[x] >> 16) video[x] = lfb_depth24(v);
            } else {
                uint32_t *out = linear.wide + offset + x;
                if (!commit) *out = lfb_shuffle32(video[x], layout);
                else video[x] = lfb_shuffle32(*out, layout);
            }
        }
    }
}
