/* Direct3D 8 DP2 render targets on RS-GPU. Keep descriptors, never
 * pointers into DirectDraw. Surfaces are valid only in the local owner.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL exchange8(Frame *, DWORD, const XpdmTarget *);

static Surface8 *surface8(Frame *f, DWORD key)
{
    if (key) for (DWORD i = 0; i < f->surfaces; ++i)
        if (f->surface[i].key == key) return &f->surface[i];
    return NULL;
}

static void release_surface8(Frame *f, DWORD key, DWORD base)
{
    for (DWORD i = 0; i < f->surfaces;) {
        Surface8 *p = f->surface + i;
        if ((key && p->key == key && (!base || p->base == base)) ||
            (!key && p->base == base)) *p = f->surface[--f->surfaces];
        else ++i;
    }
}

static BOOL keep_surface8(Frame *f, DWORD key, DWORD base, DWORD pitch,
                          DWORD width, DWORD height, BOOL depth)
{
    if (!key) return FALSE;
    Surface8 *p = surface8(f, key);
    if (depth ? !heap_valid(base, width, height, pitch, 2) :
                !targets_valid(base, width, height, pitch, 0, 0, f->target.rgb565)) {
        release_surface8(f, key, 0);
        return FALSE;
    }
    if (!p) {
        if (f->surfaces == RS8_TARGETS) return FALSE;
        p = f->surface + f->surfaces++;
    }
    *p = (Surface8){key, base, pitch, width, height, depth};
    return TRUE;
}

static void attach_initial8(Frame *f)
{
    const Render *r = &f->target;
    keep_surface8(f, f->handle, r->base, r->pitch, r->draw.width, r->draw.height, FALSE);
    if (r->depth) keep_surface8(f, f->zHandle, r->depth, r->zPitch, r->draw.width, r->draw.height, TRUE);
}

static void flip_surface8(Frame *f, DWORD oldFront, DWORD newFront)
{
    for (DWORD i = 0; i < f->surfaces; ++i) {
        Surface8 *p = f->surface + i;
        if (p->depth) continue;
        if (p->base == newFront) p->base = oldFront;
        else if (p->base == oldFront) p->base = newFront;
    }
}

// Store and restore with distinct bus commands. Switching a full-size
// texture is not a DirectDraw flip, nor the end of a rendered frame.
static BOOL select_target8(Frame *f, DWORD handle, DWORD zHandle)
{
    Render *r = &f->target;
    if (!handle) return FALSE;
    Surface8 *color = surface8(f, handle), *z = surface8(f, zHandle);
    if (!color || color->depth || (zHandle && (!z || !z->depth ||
        z->width < color->width || z->height < color->height))) return FALSE;
    DWORD depth = z ? z->base : 0, pitch = z ? z->pitch : 0;
    if (!targets_valid(color->base, color->width, color->height, color->pitch, depth, pitch, r->rgb565))
        return FALSE;
    if (r->base == color->base && r->pitch == color->pitch && r->depth == depth && r->zPitch == pitch &&
        r->draw.width == color->width && r->draw.height == color->height) {
        f->handle = handle;
        f->zHandle = zHandle;
        return TRUE;
    }
    XpdmTarget t = {XPDM_VERSION, sizeof t, XPDM_STORE, r->rgb565 ? XPDM_565 : XPDM_XRGB,
                    r->base, r->pitch, r->depth, r->zPitch, r->draw.width, r->draw.height};
    if (f->dirty && !exchange8(f, XPDM_STORE, &t)) return FALSE;
    t = (XpdmTarget){XPDM_VERSION, sizeof t, XPDM_BIND, t.format, color->base, color->pitch,
                     depth, pitch, color->width, color->height};
    if (!exchange8(f, XPDM_BIND, &t)) return FALSE;
    f->handle = handle;
    f->zHandle = zHandle;
    f->dirty = f->cleared = FALSE;
    r->base = color->base;
    r->pitch = color->pitch;
    r->depth = depth;
    r->zPitch = pitch;
    f->packet.left = f->packet.top = f->tl.x = f->tl.y = 0;
    f->tl.width = f->packet.right = f->packet.width = r->draw.width = color->width;
    f->tl.height = f->packet.bottom = f->packet.height = r->draw.height = color->height;
    return TRUE;
}
