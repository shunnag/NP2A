/* Direct3D 8 DP2 render targets on RS-GPU. Keep descriptors, never
 * pointers into DirectDraw. Surfaces are valid only in the local owner.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL exchange8(Frame *, DWORD, const XpdmTarget *);

#ifdef RS_XPDM_TALL_TARGETS
static unsigned target_rows9(const Frame *f)
{
    if (f->tall_targets) return f->large_targets ? 2048 : XRES;
    return YRES;
}
#else
#define target_rows9(f) YRES
#endif

// Ordinary textures can be sampled on hosts predating the matching
// render targets. A frame must have negotiated write access separately.
#ifdef RS_XPDM_UNORM_TARGETS
static unsigned target_bytes9(const Frame *f, unsigned format)
{
    if (format == RS8_565) return !f->target.rgb565 && f->offscreen565 ? 2u : 0u;
    return f->unorm_targets ? rs8_target_bytes(format) : rs8_float_bytes(format);
}
static BOOL invalid_samples9(const Frame *f, const Surface8 *p)
{
    return p->sample_type && !(p->fp == RS8_565 && f->samples565 && target_bytes9(f, p->fp));
}
#define target_alpha9 rs8_target_alpha
#else
#define invalid_samples9(f, p) ((p)->sample_type)
#define target_bytes9(f, format) rs8_float_bytes(format)
#define target_alpha9 rs8_float_alpha
#endif

static unsigned sample_flags8(const Frame *f, BOOL clear)
{
#ifdef RS_XPDM_GLIDE_8888
    if (f->glide_samples == 4 || f->glide_samples == 8)
        return RS8_AA4 | ((f->sample_mask & 15u) << RS8_AA_SHIFT);
    if (f->glide_samples == 2) return RS8_AA2 | (clear ? 0 : 3u << RS8_AA_SHIFT);
#endif
    DWORD type = f->sampling.type, n = xpdm_sample_count(type);
    if (!n) return 0;
    if (n == 9) return RS8_AA9 | (!clear && !f->antialias ? RS8_AA_CENTER : 0);
    unsigned flags = n == 2 ? RS8_AA2 : RS8_AA4;
    if (clear) return flags;
    DWORD mask = (type & 31) == 1 ? 15 : f->sample_mask;
    if (!f->antialias) flags |= RS8_AA_CENTER;
    return flags | ((mask & ((1u << n) - 1)) << RS8_AA_SHIFT);
}

static BOOL exchange_target8(Frame *f, const XpdmTarget *t, Samples8 s, BOOL present)
{
#ifdef RS_XPDM_GLIDE_8888
    if (f->glide_samples) {
        BOOL quad = f->glide_samples == 4, eight = f->glide_samples == 8;
        if (s.type || (!quad && !eight && f->glide_samples != 2)) return FALSE;
        XpdmTarget pair = *t;
        if (f->glide_rgba) {
            DWORD back = t->depth ? XPDM_VERSION_D24S8 : XPDM_VERSION;
            DWORD front = t->depth ? XPDM_VERSION_FRONT8888_D24S8 : XPDM_VERSION_FRONT8888;
            if (t->format != XPDM_XRGB || (t->version != back && t->version != front)) return FALSE;
            pair.version = eight ? XPDM_VERSION_SS8A8 : quad ? XPDM_VERSION_SS4A8 : XPDM_VERSION_SS2A8;
            if (t->version == front) pair.version |= XPDM_SS2_FRONT;
        } else {
            if (t->format != XPDM_565 ||
                (t->version != XPDM_VERSION && t->version != XPDM_VERSION_FRONT565)) return FALSE;
            pair.version = eight ? (f->glide_1555 ? XPDM_VERSION_SS8A1 : XPDM_VERSION_SS8) :
                           quad  ? (f->glide_1555 ? XPDM_VERSION_SS4A1 : XPDM_VERSION_SS4) :
                                   (f->glide_1555 ? XPDM_VERSION_SS2A1 : XPDM_VERSION_SS2);
            if (t->version == XPDM_VERSION_FRONT565) pair.version |= XPDM_SS2_FRONT;
        }
        // Page roles rotate. Track the physical byte addresses and
        // never trust side planes left by a previous device or Reset.
        DWORD key = t->base + 1, i = 0;
        while (i < 3 && f->glide_color_pages[i] && f->glide_color_pages[i] != key) ++i;
        if (t->code == XPDM_BIND) {
            if (i < 3 && f->glide_color_pages[i] == key) pair.version |= XPDM_SS2_COLOR;
            if (t->depth && f->glide_depth_page == t->depth) pair.version |= XPDM_SS2_AUX;
        }
        if (!exchange8(f, t->code, &pair)) return FALSE;
        if (t->code == XPDM_STORE) {
            if (i < 3) f->glide_color_pages[i] = key;
            if (t->depth) f->glide_depth_page = t->depth;
        }
        return TRUE;
    }
#endif
    if (!s.type) return exchange8(f, t->code, t);
    XpdmSamples m = {*t, xpdm_sample_count(s.type), s.color, s.z_rows, (unsigned)!!present};
    if (!m.samples || !s.color || (t->version != XPDM_VERSION && t->version != XPDM_VERSION_D24S8))
        return FALSE;
    m.target.version = t->version == XPDM_VERSION_D24S8 ? XPDM_VERSION_AA_D24S8 : XPDM_VERSION_AA;
    m.target.size = sizeof m;
    return exchange8(f, t->code, &m.target);
}

static Surface8 *surface8(Frame *f, DWORD key)
{
    if (key) for (DWORD i = 0; i < f->surfaces; ++i)
        if (f->surface[i].key == key) return &f->surface[i];
    return NULL;
}

static void release_surface8(Frame *f, DWORD key, DWORD base)
{
#ifdef RS_XPDM_CONTEXT9
    if (key ? key == f->front_key7 && (!base || base == f->front_base7) : base == f->front_base7)
        f->front_key7 = 0;
#endif
    for (DWORD i = 0; i < f->surfaces;) {
        Surface8 *p = f->surface + i;
        if ((key && p->key == key && (!base || p->base == base)) ||
#ifdef RS_XPDM_RT_LEVELS
            (p->mip_root && (key ? p->mip_root == key && (!base || p->mip_base == base) :
                                 p->mip_base == base)) ||
#endif
            (!key && p->base == base)) *p = f->surface[--f->surfaces];
        else ++i;
    }
}

static BOOL keep_format9(Frame *f, DWORD key, DWORD base, DWORD pitch,
                         DWORD width, DWORD height, DWORD depth, DWORD fp)
{
    if (!key) return FALSE;
    Surface8 *p = surface8(f, key);
    BOOL supported = depth <= SURFACE_D24X8;
#ifdef RS_XPDM_STENCIL4
    if (depth == SURFACE_D24X4S4) supported = f->d24x4s4;
    if (depth == SURFACE_D15S1) supported = f->d15s1;
    if (depth == SURFACE_D32F) supported = f->d32f;
    if (depth == SURFACE_D32) supported = f->d32;
    if (depth == SURFACE_D24FS8) supported = f->d24fs8;
#endif
#ifdef RS_XPDM_TALL_TARGETS
    unsigned rows = target_rows9(f);
#endif
    if (fp ? !f->fp_targets || depth || !xpdm_float_rows(base, pitch, width, height, target_bytes9(f, fp), rows) :
        depth ? (!supported || (depth != SURFACE_D16 && !f->d24s8) ||
                 !heap_rows_valid(base, width, height, pitch, depth_bytes8(depth), rows)) :
                !targets_rows_valid(base, width, height, pitch, 0, 0, f->target.rgb565, rows)) {
        release_surface8(f, key, 0);
        return FALSE;
    }
#ifdef RS_XPDM_RT_LEVELS
    if (p && p->mip_root == key) {
        release_surface8(f, key, 0);
        p = NULL;
    }
#endif
    if (!p) {
        if (f->surfaces == RS8_TARGETS) return FALSE;
        p = f->surface + f->surfaces++;
    }
#ifdef RS_XPDM_CONTEXT9
    if (key == f->front_key7 && (base != f->front_base7 || depth || fp))
        f->front_key7 = 0;
#endif
    *p = (Surface8){.key=key, .base=base, .pitch=pitch, .width=width, .height=height,
                    .depth=depth, .alpha=target_alpha9(fp), .fp=fp};
    return TRUE;
}

static BOOL keep_surface8(Frame *f, DWORD key, DWORD base, DWORD pitch,
                          DWORD width, DWORD height, DWORD depth)
{
    return keep_format9(f, key, base, pitch, width, height, depth, 0);
}

static BOOL valid_target9(const Frame *f, const Surface8 *p, DWORD depth, DWORD pitch)
{
#ifdef RS_XPDM_TALL_TARGETS
    unsigned rows = p->sample_type ? YRES : target_rows9(f);
#endif
    if (!p->fp)
        return targets_rows_valid(p->base, p->width, p->height, p->pitch, depth, pitch, f->target.rgb565, rows);
    if (!f->fp_targets || invalid_samples9(f, p) ||
        !xpdm_float_rows(p->base, p->pitch, p->width, p->height, target_bytes9(f, p->fp), rows)) return FALSE;
    if (!depth) return !pitch;
    return heap_rows_valid(depth, p->width, p->height, pitch, 2, rows) &&
           (depth >= p->base + p->pitch*p->height || p->base >= depth + pitch*p->height);
}

static DWORD target_format9(const Frame *f, DWORD fp)
{
    return fp ? fp : f->target.rgb565 ? XPDM_565 : XPDM_XRGB;
}

// The same four-byte backing store serves X8R8G8B8 and A8R8G8B8.
// Alpha belongs to a particular offscreen surface, never to a handle
// reused after a release, a mode switch or a flip.
static BOOL keep_color9(Frame *f, DWORD key, DWORD base, DWORD pitch, DWORD width, DWORD height,
                        DWORD format, BOOL plain)
{
    if (nd2_rect_yuv(format)) {
        if (!key) return FALSE;
        // These are input-only 16 bpp surfaces, independent of the
        // display depth. Do not let a reused handle retain its old role.
        release_surface8(f, key, 0);
        if (!plain || !f->yuv_blit || (width & 1) || f->surfaces == RS8_TARGETS ||
            !heap_valid(base, width, height, pitch, 2)) return FALSE;
        f->surface[f->surfaces++] = (Surface8){.key=key, .base=base, .pitch=pitch, .width=width,
                                               .height=height, .plain=TRUE, .yuv=format};
        return TRUE;
    }
    if (target_bytes9(f, format)) {
        if (!keep_format9(f, key, base, pitch, width, height, FALSE, format)) return FALSE;
        surface8(f, key)->plain = plain;
        return TRUE;
    }
    BOOL alpha = format == RS8_8888;
    if (alpha ? !f->argb || f->target.rgb565 || base < XPDM_HEAP :
                format != (f->target.rgb565 ? RS8_565 : RS8_X8888)) {
        if (key) release_surface8(f, key, 0);
        return FALSE;
    }
    if (!keep_surface8(f, key, base, pitch, width, height, FALSE)) return FALSE;
    Surface8 *p = surface8(f, key);
    p->plain = plain;
    p->alpha = alpha;
    return TRUE;
}

#ifdef RS_XPDM_RT_LEVELS
// A renderable chain has two naming conventions. BLT supplies a root
// and a mip number. ColorFill and SetRenderTarget use the sublevel's
// own handle. Publish only complete groups of matching local surfaces.
static BOOL keep_mip_targets9(Frame *f, DWORD key, const RS8Image *im, const DWORD *handles)
{
    Surface8 *root = surface8(f, key);
    if (!root || root->mip_root || handles[0] != key || root->plain || root->depth || root->yuv || root->sample_type ||
        im->levels < 2 || im->levels > RS8_WIDE_LODS || !rs8_image_valid(im, FB_SIZE, VRAM) ||
        im->levels-1u > RS8_TARGETS-f->surfaces || root->base != rs8_offset_at(im,0) ||
        root->pitch != rs8_pitch_at(im,0) || root->width != im->width || root->height != im->height ||
        im->format != (root->fp ? root->fp : root->alpha ? RS8_8888 : f->target.rgb565 ? RS8_565 : RS8_X8888))
        return FALSE;
    unsigned mark = f->surfaces;
    for (unsigned i = 1; i < im->levels; ++i) {
        unsigned w = im->width >> i, h = im->height >> i;
        DWORD base = rs8_offset_at(im,i), pitch = rs8_pitch_at(im,i);
        if (!w) w = 1;
        if (!h) h = 1;
        if (!handles[i] || surface8(f, handles[i])) goto fail;
        for (unsigned j = 0; j < i; ++j) {
            DWORD prev = rs8_offset_at(im,j);
            if (base < prev + rs8_level_bytes(im,j) && prev < base + pitch*h) goto fail;
        }
        if (!keep_color9(f,handles[i],base,pitch,w,h,im->format,FALSE)) goto fail;
        Surface8 *sub = &f->surface[f->surfaces-1];
        sub->mip_root = key;
        sub->mip_base = root->base;
        sub->mip_level = i;
    }
    // Mark the root as well, so an in-place replacement retires the children.
    root->mip_root = key;
    root->mip_base = root->base;
    return TRUE;
fail:
    f->surfaces = mark;
    return FALSE;
}

static Surface8 *mip_target9(Frame *f, DWORD root, DWORD level)
{
    if (!root || !level || level >= RS8_WIDE_LODS) return NULL;
    for (unsigned i = 0; i < f->surfaces; ++i)
        if (f->surface[i].mip_root == root && f->surface[i].mip_level == level) return &f->surface[i];
    return NULL;
}
#endif

static void attach_initial8(Frame *f)
{
    const Render *r = &f->target;
    f->reload_target = TRUE;
    keep_surface8(f, f->handle, r->base, r->pitch, r->draw.width, r->draw.height, FALSE);
    if (r->depth) keep_surface8(f, f->zHandle, r->depth, r->zPitch, r->draw.width, r->draw.height,
                                f->packed_depth ? f->packed_depth : SURFACE_D16);
    Surface8 *color = surface8(f, f->handle), *z = surface8(f, f->zHandle);
    if (color) {
        color->alpha = f->alpha_target;
        color->sample_type = f->sampling.type;
        color->sample_base = f->sampling.color;
    }
    if (z) z->sample_type = f->sampling.type;
}

static inline BOOL alpha_target8(const Frame *f)
{
#ifdef RS_XPDM_GLIDE_8888
    if (f->glide_rgba && !f->fp_target && !f->sampling.type && !f->target.rgb565) return TRUE;
#endif
    return f->alpha_target;
}

#ifdef RS_XPDM_GLIDE_8888
// A private page rotation can leave the displayed page selected
// across a temporary render-target switch. Only that address may
// use the front-page packet. The host rechecks it against scanout.
static DWORD glide_version9(const Frame *f, DWORD base, DWORD packed)
{
    if (f->glide_front && f->glide_rgba && base == f->glide_front_base)
        return packed ? XPDM_VERSION_FRONT8888_D24S8 : XPDM_VERSION_FRONT8888;
    return packed ? XPDM_VERSION_D24S8 : XPDM_VERSION;
}
#endif

#ifdef RS_XPDM_CONTEXT9
// DirectDraw can flip before NT5 submits the corresponding DP2 clears.
// Only the current physical page may use a front transfer. The host
// rechecks scanout, dimensions, pitch, outstanding flips and fences.
static DWORD front_version7(const Frame *f, DWORD key, DWORD base, DWORD packed)
{
    if (!key || key != f->front_key7 || base != f->front_base7 || f->glide_front ||
        f->glide_rgba || f->glide_samples) return 0;
    if (f->target.rgb565) return packed ? 0 : XPDM_VERSION_FRONT565;
    if (!packed) return XPDM_VERSION_FRONT8888;
    return depth_op8(packed) == RS8_D24S8 ? XPDM_VERSION_FRONT8888_D24S8 : 0;
}

static DWORD current_front7(const Frame *f)
{
    if (!f->front_key7 || f->fp_target || f->sampling.type) return 0;
    return front_version7(f, f->handle, f->target.base, f->packed_depth);
}
#endif

static DWORD target_version8(const Frame *f)
{
#ifdef RS_XPDM_GLIDE_8888
    if (f->glide_rgba) return glide_version9(f, f->target.base, f->packed_depth);
#endif
    if (f->glide_front) return XPDM_VERSION_FRONT565;
#ifdef RS_XPDM_CONTEXT9
    DWORD front = current_front7(f);
    if (front) return front;
#endif
    return depth_op8(f->packed_depth) == RS8_D24S8 ? XPDM_VERSION_D24S8 : XPDM_VERSION;
}

// DirectDraw may have filled, blitted or locked the back buffer since
// the last scene. Its local heap, not the previous GPU plane, now holds
// the image. Defer the read until the first draw or partial clear so
// that a full colour + Z clear needs no extra transfer or GPU wait.
static BOOL prepare_target8(Frame *f, BOOL clearing)
{
    if (!f->reload_target) return TRUE;
    const Render *r = &f->target;
    const RS8Packet *q = &f->packet;
    DWORD all = f->packed_depth ? 7 : r->depth ? 3 : 1;
#ifdef RS_XPDM_GLIDE_8888
    // Either a channel mask or a T-buffer mask retains values from
    // this page, even when a full rectangle covers all attachments.
    if (q->clear > 7 || (f->glide_samples >= 4 && (f->sample_mask & 15u) != 15u)) clearing = FALSE;
#endif
    if (!clearing || (q->clear & all) != all || q->left || q->top ||
        q->right != r->draw.width || q->bottom != r->draw.height) {
        XpdmTarget t = {target_version8(f), sizeof t, XPDM_BIND, target_format9(f, f->fp_target),
                        r->base, r->pitch, r->depth, r->zPitch, r->draw.width, r->draw.height};
        if (!exchange_target8(f, &t, f->sampling, FALSE)) return FALSE;
    }
    f->reload_target = FALSE;
    return TRUE;
}

static void flip_surface8(Frame *f, DWORD nextBack, DWORD newFront)
{
    for (DWORD i = 0; i < f->surfaces; ++i) {
        Surface8 *p = f->surface + i;
        if (p->depth) continue;
        if (p->base == newFront) p->base = nextBack;
        else if (p->base == nextBack) p->base = newFront;
    }
}

// The runtime can present while an offscreen target is still bound.
// Back-buffer handles are first announced at a flip in that case,
// and the next SETRENDERTARGET2 can precede any CreateSurfaceEx.
static BOOL flip_registered8(Frame *f, DWORD nextBack, DWORD newFront, DWORD backKey, DWORD frontKey,
                        DWORD pitch, DWORD width, DWORD height)
{
    // NT5 changes both the role and the handle of the writable page.
    // After moving aliases, restore the physical keys of both pages.
    // The hidden sample allocation belongs to the logical back buffer.
    Surface8 *rendered = surface8(f, frontKey);
    DWORD type = rendered ? rendered->sample_type : 0, base = rendered ? rendered->sample_base : 0;
    flip_surface8(f, nextBack, newFront);
#ifdef RS_XPDM_CONTEXT9
    f->front_key7 = 0;
#endif
    if (frontKey && frontKey != backKey &&
        !keep_surface8(f, frontKey, newFront, pitch, width, height, FALSE)) return FALSE;
    if (!backKey) return TRUE;
    if (!keep_surface8(f, backKey, nextBack, pitch, width, height, FALSE)) return FALSE;
    Surface8 *p = surface8(f, backKey);
    p->sample_type = type;
    p->sample_base = base;
#ifdef RS_XPDM_CONTEXT9
    if (f->display7 && !type && frontKey != backKey && !f->glide_swap) {
        f->front_key7 = frontKey;
        f->front_base7 = newFront;
    }
#endif
    return TRUE;
}

// Store and restore with distinct bus commands. Switching a full-size
// texture is not a DirectDraw flip, nor the end of a rendered frame.
static BOOL select_target8(Frame *f, DWORD handle, DWORD zHandle)
{
    Render *r = &f->target;
    if (!handle) return FALSE;
    Surface8 *color = surface8(f, handle), *z = surface8(f, zHandle);
    if (!color || color->depth || color->plain || (zHandle && (!z || !z->depth ||
        z->width < color->width || z->height < color->height))) return FALSE;
    DWORD depth = z ? z->base : 0, pitch = z ? z->pitch : 0;
    if (z && z->sample_type != color->sample_type) return FALSE;
#ifdef RS_XPDM_STENCIL4
    if (z && z->sample_type && (z->depth == SURFACE_D32F || (z->depth == SURFACE_D24FS8 && !f->d24fs8_ms))) return FALSE;
#else
    // DDI 8 has no floating-point depth negotiation.
    if (z && z->sample_type && (z->depth == SURFACE_D32F || z->depth == SURFACE_D24FS8)) return FALSE;
#endif
#ifdef RS_XPDM_TALL_TARGETS
    if (z) {
        unsigned rows = color->sample_type ? YRES : target_rows9(f);
        if (z->width > xpdm_columns(rows) || z->height > rows) return FALSE;
    }
#endif
    Samples8 s = {color->sample_type, color->sample_base, color->sample_type && z ? z->height : 0};
    DWORD packed = z && z->depth != SURFACE_D16 ? z->depth : 0;
    if (packed && (!f->d24s8 ||
                   !heap_rows_valid(depth, z->width, z->height, pitch, depth_bytes8(packed), target_rows9(f))))
        return FALSE;
    if (!valid_target9(f, color, depth, pitch)) return FALSE;
    if (r->base == color->base && r->pitch == color->pitch && r->depth == depth && r->zPitch == pitch &&
        f->packed_depth == packed && f->alpha_target == color->alpha && f->fp_target == color->fp &&
        f->sampling.type == s.type && f->sampling.color == s.color && f->sampling.z_rows == s.z_rows &&
        r->draw.width == color->width && r->draw.height == color->height) {
        f->handle = handle;
        f->zHandle = zHandle;
        return TRUE;
    }
    XpdmTarget t = {target_version8(f), sizeof t, XPDM_STORE, target_format9(f, f->fp_target),
                    r->base, r->pitch, r->depth, r->zPitch, r->draw.width, r->draw.height};
    if (f->dirty && !exchange_target8(f, &t, f->sampling, FALSE)) return FALSE;
    t = (XpdmTarget){depth_op8(packed) == RS8_D24S8 ? XPDM_VERSION_D24S8 : XPDM_VERSION, sizeof t, XPDM_BIND,
                     target_format9(f, color->fp), color->base, color->pitch,
                     depth, pitch, color->width, color->height};
#ifdef RS_XPDM_GLIDE_8888
    if (f->glide_rgba) t.version = glide_version9(f, color->base, packed);
#endif
#ifdef RS_XPDM_CONTEXT9
    if (f->front_key7 && !s.type && !color->fp) {
        DWORD front = front_version7(f, handle, color->base, packed);
        if (front) t.version = front;
    }
#endif
    if (!exchange_target8(f, &t, s, FALSE)) return FALSE;
    f->sampling = s;
    f->handle = handle;
    f->zHandle = zHandle;
    f->packed_depth = packed;
    f->alpha_target = color->alpha;
    f->fp_target = color->fp;
    f->reload_target = FALSE;
    f->dirty = f->cleared = FALSE;
    r->base = color->base;
    r->pitch = color->pitch;
    r->depth = depth;
    r->zPitch = pitch;
    r->draw.width = color->width;
    r->draw.height = color->height;
    if (!f->pending_target) {
        f->packet.left = f->packet.top = f->tl.x = f->tl.y = 0;
        f->tl.width = f->packet.right = f->packet.width = color->width;
        f->tl.height = f->packet.bottom = f->packet.height = color->height;
        f->rect = (RS8Rect){0, 0, color->width, color->height};
    }
    return TRUE;
}

// DDI 9 changes each surface independently. The intermediate pair may
// have incompatible sizes, or a NULL colour surface during teardown.
// Validate the pair at its first use and keep the previous GPU planes
// intact until then. A viewport set after SETRENDERTARGET2 must survive.
enum { SET_TARGET9 = 85, SET_DEPTH9 };
static BOOL target9(Frame *f, DWORD op, DWORD index, DWORD key)
{
    if (index >= RS8_TARGET_COUNT || (index && (op != SET_TARGET9 || (key && !f->mrt)))) return FALSE;
    Surface8 *p = surface8(f, key);
    if (key && (!p || p->plain || !!p->depth != (op == SET_DEPTH9))) return FALSE;
    if (index) {
        f->extra_handle[index - 1] = key;
        f->extra_bound = FALSE;
        for (unsigned i = 0; i < RS8_TARGET_COUNT - 1; ++i)
            if (f->extra_handle[i]) f->extra_bound = TRUE;
        return TRUE;
    }
    if (!f->pending_target) {
        f->pending_color = f->handle;
        f->pending_depth = f->zHandle;
        f->pending_target = TRUE;
    }
    if (op == SET_DEPTH9) f->pending_depth = key;
    else {
        // NT5 repeats SETRENDERTARGET2 after a flip. flip_target has
        // already advanced the logical back buffer. An explicit API
        // SetRenderTarget also sends VIEWPORTINFO, ZRANGE and SCISSOR,
        // even if the application reselects that same surface.
        BOOL changed = key != f->pending_color;
        f->pending_color = key;
        if (p && (changed || p->width != f->packet.width || p->height != f->packet.height)) {
            f->tl.x = f->tl.y = 0;
            f->tl.width = f->packet.width = p->width;
            f->tl.height = f->packet.height = p->height;
            f->rect = (RS8Rect){0, 0, p->width, p->height};
        }
    }
    return TRUE;
}

// Resolve every handle at point of use. SETRENDERTARGET2 may send a
// transient mixture of sizes or a disabled slot between active ones.
static BOOL extra_targets9(Frame *f, const Surface8 *color, DWORD zKey)
{
    Surface8 *z = surface8(f, zKey);
    if (!color || color->depth || color->plain || invalid_samples9(f, color) ||
        (zKey && (!z || !z->depth))) return FALSE;
#ifdef RS_XPDM_UNORM_TARGETS
    // A packed MSAA target uses the native narrow sample planes, never
    // the single-sample typed attachment array or a second render target.
    if (color->sample_type) return !f->extra_bound;
#endif
    RS8Targets9 *set = &f->targets;
    for (unsigned i = 1; i < RS8_TARGET_COUNT; ++i) f->formats[i] = 0;
    f->formats[0] = color->fp;
    f->fp_bound = !!color->fp;
    unsigned bytes = f->target.rgb565 ? 2 : 4;
    unsigned size = color->fp ? target_bytes9(f, color->fp) : bytes;
#ifdef RS_XPDM_UNORM_TARGETS
    if (!size) return FALSE;
#endif
    *set = (RS8Targets9){.base=color->base, .pitch=color->pitch,
                         .z=z ? z->base : 0, .z_pitch=z ? z->pitch : 0};
    for (unsigned i = 0; i < RS8_TARGET_COUNT - 1; ++i) {
        if (!f->extra_handle[i]) continue;
        Surface8 *p = surface8(f, f->extra_handle[i]);
        if (!p || p->depth || p->plain || p->sample_type || p->width != color->width || p->height != color->height ||
            !valid_target9(f, p, set->z, set->z_pitch) ||
            (!f->independent_bits && (p->fp ? target_bytes9(f, p->fp) : bytes) != size))
            return FALSE;
        f->formats[i + 1] = p->fp;
        if (p->fp) f->fp_bound = TRUE;
        DWORD end = p->base + p->pitch * p->height;
        if (p->base < set->base + set->pitch * p->height && end > set->base) return FALSE;
        for (unsigned j = 0; j < i; ++j) {
            RS8ColorTarget9 *other = &set->extra[j];
            if (other->pitch && p->base < other->base + other->pitch * p->height && end > other->base)
                return FALSE;
        }
        set->extra[i] = (RS8ColorTarget9){p->base, p->pitch, f->extra_write[i] | (p->alpha ? 16u : 0u)};
    }
    return TRUE;
}

static BOOL resolve_target9(Frame *f)
{
    f->fp_bound = FALSE;
    if (!f->pending_target)
        return (!f->extra_bound && !f->fp_target) || extra_targets9(f, surface8(f, f->handle), f->zHandle);
    Surface8 *p = surface8(f, f->pending_color);
    if (!p || p->width != f->packet.width || p->height != f->packet.height ||
        ((f->extra_bound || p->fp) && !extra_targets9(f, p, f->pending_depth)) ||
        !select_target8(f, f->pending_color, f->pending_depth)) return FALSE;
    f->pending_target = FALSE;
    return TRUE;
}
