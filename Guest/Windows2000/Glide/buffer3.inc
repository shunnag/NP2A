/* Glide 3 TEXTUREBUFFER. A selected surface lives in the same TMU
 * storage as downloaded textures. Lockable D3D surfaces only hold the
 * working copy while the application is rendering into it.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

static BOOL has_texture_buffers3(void)
{
    return display_query(RS8_GLIDE_BUFFER_QUERY) == RS8_GLIDE_BUFFER_REPLY;
}

static BOOL copy_buffer3(IDirect3DSurface8 *surface, TextureBuffer3 b, BOOL aux, BOOL store)
{
    D3DLOCKED_RECT map;
    if (!success(IDirect3DSurface8_LockRect(surface, &map, NULL, store ? D3DLOCK_READONLY : 0)))
        return FALSE;
    BOOL ok = map.pBits && map.Pitch >= (INT)b.pitch && (unsigned)map.Pitch <= 0x7fffffffu / b.height &&
              !(g.rgba && (((uintptr_t)map.pBits | map.Pitch) & 3));
    if (ok) {
        if (store) changed_texels(0, b.base, texture_buffer_end3(b));
        for (unsigned i = 0; i < b.height; ++i) {
            BYTE *ram = texture_ram + b.base + b.pitch * i;
            BYTE *video = (BYTE *)map.pBits + map.Pitch * i;
            // Match the packed S8Z24 words returned by Glide reads.
            // The D3D surface instead keeps the stencil in the low byte.
            if (aux && g.rgba) {
                if (store) lfb_aux32_read(ram, video, b.width);
                else for (unsigned x = 0; x < b.width; ++x) {
                    DWORD cell;
                    __builtin_memcpy(&cell, ram + x*4, 4);
                    ((DWORD *)video)[x] = (cell << 8) | (cell >> 24);
                }
            } else if (store) memcpy(ram, video, b.pitch);
            else memcpy(video, ram, b.pitch);
        }
    }
    return success(IDirect3DSurface8_UnlockRect(surface)) && ok;
}

// D24S8 is not lockable. The ordinary linear write keeps stencil;
// texture backing must instead restore all four bytes of each texel.
static BOOL copy_aux3(BOOL store)
{
    TextureBuffer3 b = g.tb.aux;
    if (!g.rgba) return copy_buffer3(g.tb.z, b, TRUE, store);
    IDirect3DSurface8 *stage = NULL;
    if (!success(IDirect3DDevice8_CreateRenderTarget(g.dev, b.width, b.height, D3DFMT_X8R8G8B8,
                                                    D3DMULTISAMPLE_NONE, TRUE, &stage)) || !stage)
        return FALSE;
    BOOL ok = store ? aux_transfer(stage, RS8_GLIDE_AUX_READ, NULL) && copy_buffer3(stage, b, TRUE, TRUE) :
                      copy_buffer3(stage, b, TRUE, FALSE) && aux_transfer(stage, RS8_GLIDE_AUX_LOAD, NULL);
    IDirect3DSurface8_Release(stage);
    return ok;
}

static void release_buffers3(void)
{
    if (g.tb.color) IDirect3DSurface8_Release(g.tb.color);
    if (g.tb.z) IDirect3DSurface8_Release(g.tb.z);
    if (g.tb.saved) IDirect3DSurface8_Release(g.tb.saved);
    if (g.tb.saved_z) IDirect3DSurface8_Release(g.tb.saved_z);
    g.tb.color = g.tb.z = g.tb.saved = g.tb.saved_z = NULL;
}

static BOOL detach_buffers3(void)
{
    BOOL ok = success(IDirect3DDevice8_SetRenderTarget(g.dev, g.tb.saved, g.tb.saved_z));
    if (!ok) g.aux_detached = TRUE;
    release_buffers3();
    g.dirty = g.texture_dirty = TRUE;
    return ok;
}

// Set the colour and depth selectors independently, as on the H5.
// Bind the pair only at a draw/clear/lock. The pair can temporarily
// have incompatible dimensions between two calls changing selectors.
static BOOL bind_buffers3(void)
{
    if (g.tb.saved) return TRUE;
    if (g.locked || g.scene || g.lost || g.aux_detached) return FALSE;
    TextureBuffer3 c = g.tb.image, z = g.tb.aux;
    if (g.tb.depth_on) {
        if (!g.pp.EnableAutoDepthStencil ||
            (g.tb.color_on ? !texture_buffer_pair3(c, z) :
             z.width < g.state.width || z.height < g.state.height)) return FALSE;
    } else if (g.pp.EnableAutoDepthStencil &&
               (c.width > g.pp.BackBufferWidth || c.height > g.pp.BackBufferHeight)) return FALSE;
    if (!success(IDirect3DDevice8_GetRenderTarget(g.dev, &g.tb.saved)) || !g.tb.saved) goto fail;
    if (g.pp.EnableAutoDepthStencil &&
        (!success(IDirect3DDevice8_GetDepthStencilSurface(g.dev, &g.tb.saved_z)) || !g.tb.saved_z)) goto fail;

    if (g.tb.color_on &&
        (!success(IDirect3DDevice8_CreateRenderTarget(g.dev, c.width, c.height, g.pp.BackBufferFormat,
                 D3DMULTISAMPLE_NONE, TRUE, &g.tb.color)) || !g.tb.color ||
         !copy_buffer3(g.tb.color, c, FALSE, FALSE))) goto fail;
    if (g.tb.depth_on &&
        (!success(IDirect3DDevice8_CreateDepthStencilSurface(g.dev, z.width, z.height,
                  g.pp.AutoDepthStencilFormat, D3DMULTISAMPLE_NONE, &g.tb.z)) || !g.tb.z)) goto fail;
    if (!success(IDirect3DDevice8_SetRenderTarget(g.dev, g.tb.color_on ? g.tb.color : g.tb.saved,
                                                   g.tb.depth_on ? g.tb.z : g.tb.saved_z))) goto fail;
    if (g.tb.depth_on && !copy_aux3(FALSE)) {
        detach_buffers3();
        return FALSE;
    }
    g.dirty = g.texture_dirty = TRUE;
    return TRUE;
fail:
    release_buffers3();
    return FALSE;
}

static BOOL store_buffers3(void)
{
    if (!g.tb.saved) return TRUE;
    if (g.scene || g.used || g.locked || g.lost || g.aux_detached) return FALSE;
    BOOL ok = !g.tb.z || copy_aux3(TRUE);
    if (g.tb.color && !copy_buffer3(g.tb.color, g.tb.image, FALSE, TRUE)) ok = FALSE;
    return detach_buffers3() && ok;
}

static BOOL buffer_write3(unsigned addr, unsigned end)
{
    if ((!g.tb.color_on || !texture_buffer_hit3(g.tb.image, addr, end)) &&
        (!g.tb.depth_on || !texture_buffer_hit3(g.tb.aux, addr, end))) return TRUE;
    // Finish the old pixels first. The next draw reloads both the
    // changed rows and any untouched texels from the same TMU span.
    return !g.locked && end_scene() && store_buffers3();
}

static void buffer_clip3(void)
{
    State *s = &g.state;
    s->width = s->right = g.tb.image.width;
    s->height = s->bottom = g.tb.image.height;
    s->left = s->top = 0;
    g.dirty = TRUE;
}

static void display_clip3(void)
{
    State *s = &g.state;
    s->width = g.pp.BackBufferWidth;
    s->height = g.pp.BackBufferHeight;
    s->left = g.tb.clip.x1;
    s->top = g.tb.clip.y1;
    s->right = g.tb.clip.x2;
    s->bottom = g.tb.clip.y2;
    if (s->origin != g.tb.origin) flip_clip_y(s->height, &s->top, &s->bottom);
}

// An LFB request names the display or texture independently of the
// draw target. A display lock can span the full desktop even while a
// small texture is selected. Keep both selectors and the clip intact.
static BOOL select_lfb3(unsigned *buffer)
{
    if (!g.dev || g.locked || g.tb.paused) return FALSE;
    if (g.tb.supported && *buffer == TEXTURE_BUFFER3) {
        *buffer = BACK;
        if (g.tb.color_on) return TRUE;
    } else if (g.tb.supported && *buffer == TEXTURE_AUX3) {
        *buffer = AUX_BUFFER;
        if (g.tb.depth_on) return TRUE;
    }
    if (*buffer > AUX_BUFFER) return FALSE;
    if (!g.tb.color_on && !g.tb.depth_on) return TRUE;
    if (!end_scene() || !store_buffers3()) return FALSE;
    g.tb.paused = (g.tb.color_on ? 1 : 0) | (g.tb.depth_on ? 2 : 0);
    if (g.tb.color_on) {
        State *s = &g.state;
        g.tb.texture_clip = (D3DRECT){s->left, s->top, s->right, s->bottom};
        g.tb.texture_origin = s->origin;
        display_clip3();
    }
    g.tb.color_on = g.tb.depth_on = FALSE;
    return TRUE;
}

static void restore_lfb3(void)
{
    if (!g.tb.paused) return;
    g.tb.color_on = !!(g.tb.paused & 1);
    g.tb.depth_on = !!(g.tb.paused & 2);
    g.tb.paused = 0;
    if (g.tb.color_on) {
        State *s = &g.state;
        s->width = g.tb.image.width;
        s->height = g.tb.image.height;
        s->left = g.tb.texture_clip.x1;
        s->top = g.tb.texture_clip.y1;
        s->right = g.tb.texture_clip.x2;
        s->bottom = g.tb.texture_clip.y2;
        if (s->origin != g.tb.texture_origin) flip_clip_y(s->height, &s->top, &s->bottom);
    }
    g.dirty = g.texture_dirty = TRUE;
}

static void configure_buffer3(BOOL aux, unsigned unit, unsigned address, int lod, int large,
                              int aspect, unsigned format, unsigned mask)
{
    Texture2 info = {lod, large, aspect, (int)format, NULL};
    TextureBuffer3 b;
    if (!g.dev || g.locked || !valid_unit(unit) || !g.tb.supported ||
        (large > 8 && !g.big_textures) ||
        !texture_buffer3(&b, tmu_window(&g.state, unit), address, &info, mask, g.rgba) ||
        (b.height > 768 && display_query(RS8_GLIDE_TALL_QUERY) != RS8_GLIDE_TALL_REPLY)) {
        glide_error("Invalid Glide texture buffer", FALSE);
        return;
    }
    BOOL active = aux ? g.tb.depth_on : g.tb.color_on;
    if (active && (!end_scene() || !store_buffers3())) return;
    if (aux) g.tb.aux = b;
    else {
        g.tb.image = b;
        if (active) buffer_clip3();
    }
}

void WINAPI grTextureBufferExt(unsigned unit, unsigned address, int lod, int large,
                               int aspect, unsigned format, unsigned mask)
{
    configure_buffer3(FALSE, unit, address, lod, large, aspect, format, mask);
}

void WINAPI grTextureAuxBufferExt(unsigned unit, unsigned address, int lod, int large,
                                  int aspect, unsigned format, unsigned mask)
{
    configure_buffer3(TRUE, unit, address, lod, large, aspect, format, mask);
}

void WINAPI grAuxBufferExt(unsigned buffer)
{
    BOOL use = buffer == TEXTURE_AUX3;
    if (!g.dev || g.locked || !g.tb.supported || (buffer != AUX_BUFFER && !use) ||
        (use && (!g.pp.EnableAutoDepthStencil || !g.tb.aux.width ||
                 (!g.rgba && g.pp.AutoDepthStencilFormat != D3DFMT_D16_LOCKABLE))) ||
        use == g.tb.depth_on || !end_scene() || !store_buffers3()) return;
    g.tb.depth_on = use;
    g.dirty = TRUE;
}

static void render_buffer3(unsigned buffer)
{
    BOOL use = buffer == TEXTURE_BUFFER3;
    State *s = &g.state;
    if (!g.dev || g.locked || (buffer != BACK && buffer != FRONT && !use) ||
        (use && (!g.tb.image.width || g.tb.color_on)) || (buffer == FRONT && !g.pages) ||
        !end_scene() || !store_buffers3()) return;
    if (use) {
        g.tb.clip = (D3DRECT){s->left, s->top, s->right, s->bottom};
        g.tb.origin = s->origin;
        buffer_clip3();
    } else if (g.tb.color_on) {
        display_clip3();
    }
    s->front = buffer == FRONT;
    g.tb.color_on = use;
    g.dirty = TRUE;
}
