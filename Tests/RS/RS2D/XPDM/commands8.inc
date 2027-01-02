/* D3D8 software vertex processing emits DX7-era transformed primitives.
 * Keep each draw's state and image binding with that draw. Submit while
 * the runtime's command/vertex pages are secured. No floating point in
 * kernel mode and no writable pointers from the FIFO.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL send8(Frame *, unsigned);
#ifdef RS_XPDM_GPU
#include "glide8.h"
#include "autogen9.h"
enum { BLOCK_FIELD, BLOCK_VERTEX, BLOCK_PIXEL, BLOCK_LIGHT, BLOCK_ENABLE, BLOCK_DECL, BLOCK_FUNCTION };
enum { SET_SCISSOR = 79, SCISSOR_TEST_ENABLE = 174 };
static BOOL remember8(Frame *, unsigned, DWORD, const void *, unsigned);
static BOOL block_field8(Frame *, const void *, const void *, unsigned);
static void vertex_copy8(void *, const void *, unsigned);
static const void *constants9(Frame *);

// Keep this distinct from the viewport. In particular, changing the
// scissor must not change projection or the derivatives used for LOD.
static BOOL scissor8(Frame *f, const BYTE *src)
{
    RS8Rect rect;
    vertex_copy8(&rect, src, sizeof rect);
    if (rect.left > rect.right || rect.top > rect.bottom ||
        rect.right > f->packet.width || rect.bottom > f->packet.height) return FALSE;
    if (f->recording) return block_field8(f, &f->rect, &rect, sizeof rect);
    f->rect = rect;
    return TRUE;
}

static BOOL intersect8(RS8Packet *q, const RS8Rect *r)
{
    if (q->left < r->left) q->left = r->left;
    if (q->top < r->top) q->top = r->top;
    if (q->right > r->right) q->right = r->right;
    if (q->bottom > r->bottom) q->bottom = r->bottom;
    return q->left < q->right && q->top < q->bottom;
}
#endif

// Use the same destination and normalization on the live and recorded
// paths. DWORD and the wire format's unsigned are both four bytes.
static BOOL scalar_state8(Frame *f, void *field, DWORD value)
{
#ifdef RS_XPDM_GPU
    if (f->recording) return block_field8(f, field, &value, 4);
#else
    (void)f;
#endif
    __builtin_memcpy(field, &value, 4);
    return TRUE;
}

#ifdef RS_XPDM_TL
#include "vertex8.inc"
#ifdef RS_XPDM_GPU
#include "targets8.inc"
#endif

// A surface handle is a DWORD assigned by the runtime. Bound the number
// of *live* images, not the numeric value of the handle. Bucket and free
// list links are one-based so a zero-initialized context is ready to use.
_Static_assert(RS8_HANDLES < 65536 && !(RS8_HANDLES & (RS8_HANDLES - 1)), "image links");

static unsigned short *image_link8(Frame *f, DWORD key)
{
    unsigned hash = key ^ (key >> 12) ^ (key >> 24);
    unsigned short *link = &f->heads[hash & (RS8_HANDLES - 1)];
    while (*link && f->keys[*link - 1] != key) link = &f->next[*link - 1];
    return link;
}

#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_PALETTE9
#include "palette9.inc"
#endif

// NT 5 registers a complete cube at its root but TEXBLT, ColorFill and
// GENERATEMIPSUBLEVELS use each top surface's own handle. Aliases live
// only as long as the validated cube. The ordinary 2D lookup stays O(1).
static unsigned image_face9(Frame *f, DWORD key, unsigned *face)
{
    if (!key) return 0;
    unsigned slot = *image_link8(f, key);
    if (slot && !f->cube[slot-1]) return slot;
    unsigned found = 0;
    for (unsigned i = slot ? slot-1 : 0, left = slot ? 1 : f->cubes; left && i < f->used; ++i) {
        const Cube8 *c = f->cube[i];
        if (!c) continue;
        --left;
        for (unsigned j = 0; j < 6; ++j) if (c->handle[j] == key) {
            if (found) return 0;
            if (face) *face = j;
            found = i + 1;
        }
    }
    return found;
}
#endif

static void invalidate8(Frame *f, DWORD key)
{
    for (unsigned i = 0; i < 3; ++i)
        if (f->copied[i] == key) f->copied[i] = 0;
}

#ifdef RS_XPDM_PS
static void drop_shape8(Frame *f, unsigned slot)
{
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_DEPTH_TEXTURES
    if (rs8_shadow_format(f->images[slot].format)) {
        // Shutdown also walks unlinked slots on the free list.
        f->images[slot].format = f->images[slot].levels = 0;
        --f->shadow_count;
    }
#endif
    if (f->mip_filter[slot]) {
        f->mip_filter[slot] = 0;
        --f->automatic;
    }
    if (f->volume_depth[slot]) {
        f->volume_depth[slot] = 0;
        --f->volume_count;
    }
#endif
    if (f->cube[slot]) {
#ifdef RS_XPDM_GPU
        const Cube8 *cube = f->cube[slot];
        for (unsigned j = 0; j < 6; ++j)
            if (cube->handle[j])
                release_surface8(f, cube->handle[j], cube->map.face[j].offset[0]);
#endif
        EngFreeMem(f->cube[slot]);
        f->cube[slot] = NULL;
        --f->cubes;
    }
}
#endif

static RS8Image *replace8(Frame *f, DWORD key)
{
    if (!key) return NULL;
    unsigned short *link = image_link8(f, key);
    if (*link) {
        invalidate8(f, key);
#ifdef RS_XPDM_PS
        drop_shape8(f, *link - 1);
#endif
    } else {
        unsigned slot = f->spare;
        if (slot) f->spare = f->next[slot - 1];
        else if (f->used < RS8_HANDLES) slot = ++f->used;
        else return NULL;
        f->next[slot - 1] = 0;
        f->keys[slot - 1] = key;
        *link = slot;
    }
#ifdef RS_XPDM_DDI8
    f->buffers[*link - 1] = (Buffer8){0};
#endif
    f->checked[*link - 1] = 0;
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_PALETTE9
    if (f->palettes) f->palettes->bound[*link - 1] = NULL;
#endif
    f->mip_bytes[*link - 1] = 0;
#endif
    RS8Image *s = &f->images[*link - 1];
    // Unused LOD fields also travel over the FIFO. Do not retain the
    // tail of a longer mip chain when reusing an image slot.
    static const RS8Image empty;
    vertex_copy8(s, &empty, sizeof(*s));
    return s;
}

// Releasing the old allocation after a managed texture has moved must
// leave the replacement intact. A failed registration drops it outright.
static void forget8(Frame *f, DWORD key, DWORD base)
{
    if (!key) return;
    unsigned short *link = image_link8(f, key);
#ifdef RS_XPDM_GPU
    if (!*link && f->cubes) {
        unsigned slot = image_face9(f, key, NULL);
        if (!slot) return;
        key = f->keys[slot-1];
        link = image_link8(f, key);
    }
#endif
    if (!*link) return;
    unsigned i = *link - 1;
#ifdef RS_XPDM_PS
    if (f->cube[i]) {
        BOOL owns = !base;
        for (unsigned j = 0; !owns && j < 6; ++j) {
            const RS8Image *face = &f->cube[i]->map.face[j];
            for (unsigned k = 0; k < face->levels; ++k)
                if (base == rs8_offset_at(face, k)) owns = TRUE;
        }
        if (!owns) return;
        drop_shape8(f, i);
    } else
#endif
    {
        if (base && f->images[i].offset[0] != base) return;
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_DEPTH_TEXTURES
        drop_shape8(f, i);
#else
        if (f->volume_depth[i] || f->mip_filter[i]) drop_shape8(f, i);
#endif
#endif
    }
#ifdef RS_XPDM_DDI8
    if (f->buffers[i].size) {
        if (key == f->stream.vb) f->stream.vb = f->stream.offset = 0;
#ifdef RS_XPDM_GPU
        for (unsigned j = 0; j < RS8_STREAMS - 1; ++j)
            if (key == f->additional[j].vb) f->additional[j] = (Stream9){0};
#endif
        if (key == f->stream.ib) f->stream.ib = 0;
        f->buffers[i] = (Buffer8){0};
    }
#endif
#ifdef RS_XPDM_PALETTE9
    if (f->palettes) f->palettes->bound[i] = NULL;
#endif
    invalidate8(f, key);
    *link = f->next[i];
    f->next[i] = f->spare;
    f->spare = i + 1;
}

#ifdef RS_XPDM_GPU
enum { AUTO_DIRTY9 = 4, AUTO_WRITE9 = 8 };
static BOOL generate9(Frame *f, unsigned slot);
static void dirty_mips9(Frame *f, unsigned slot)
{
    if (!f->mip_filter[slot]) return;
    f->mip_filter[slot] |= AUTO_DIRTY9;
    invalidate8(f, f->keys[slot]);
}

// A render pass or a blit can modify a texture without binding it as
// an input. A later draw must see that write even without another hint.
static void dirty_image9(Frame *f, DWORD key, DWORD base)
{
    if (!f->automatic || !key) return;
    unsigned face = 0, slot = image_face9(f, key, &face);
    if (!slot || !f->mip_filter[slot-1]) return;
    const Cube8 *cube = f->cube[slot-1];
    const RS8Image *s = cube ? &cube->map.face[face] : &f->images[slot-1];
    if (s->offset[0] == base) dirty_mips9(f, slot-1);
}

static void dirty_targets9(Frame *f)
{
    if (!f->automatic) return;
    if (!f->dirty) dirty_image9(f, f->handle, f->target.base);
    if (f->extra_bound) for (unsigned i = 0; i < RS8_TARGET_COUNT-1; ++i) {
        const Surface8 *s = surface8(f, f->extra_handle[i]);
        if (s) dirty_image9(f, s->key, s->base);
    }
}
#endif

// Only the 88-byte description is stable. Never cache guest pointers
// or assume the texels are unchanged. The host still validates every
// wire message and checks for writes to the underlying memory.
static BOOL binding8(Frame *f, unsigned stage, DWORD key, unsigned op, RS8Image *out)
{
    if (!key) return FALSE;
    if (f->copied[stage] != key) {
        unsigned slot = *image_link8(f, key);
        if (!slot) return FALSE;
#ifdef RS_XPDM_GPU
        if ((f->mip_filter[slot-1] & AUTO_DIRTY9) && !generate9(f, slot-1)) return FALSE;
#endif
        // A registration cannot change between replace8 and forget8.
        // Changing samplers alone never changes its layout.
        if (!f->checked[slot - 1]) {
            if (!rs8_image_valid(&f->images[slot - 1], FB_SIZE, texture_end9())) return FALSE;
            f->checked[slot - 1] = 1;
        }
        vertex_copy8(out, &f->images[slot - 1], sizeof(*out));
        f->copied[stage] = key;
    }
    return rs8_matches_image(op, out->format);
}
#endif

static DWORD address8(const void *p)
{
    return (DWORD)(ULONG_PTR)p;
}

#ifdef RS_XPDM_GLIDE_8888
#include "nd2_lfb.h"

// Both mappings must refer to the live discard texture, even if an
// older surface of the same size has been released and reused.
static BOOL glide_lfb_texture9(Frame *f, const ND2Lfb *p, DWORD bytes)
{
    DWORD format = bytes == 4 ? RS8_8888 : RS8_565;
    for (unsigned i = 0; i < f->used; ++i) {
        const RS8Image *image = f->images + i;
        if (f->keys[i] && !f->cube[i] && !f->volume_depth[i] && image->levels == 1 &&
            image->format == format && image->width >= p->width && image->height >= p->height &&
            image->offset[0] == p->window && rs8_pitch_at(image, 0) == p->stride &&
            *image_link8(f, f->keys[i]) == i + 1) return TRUE;
    }
    return FALSE;
}

// RGB565 and D16 are both lockable. A client can pass either
// mapping alone or the pair, but never a desktop or texture target.
static BOOL glide_lfb565(Frame *f, const ND2Lfb *p)
{
    const Render *r = &f->target;
    Surface8 *c = surface8(f, f->handle);
    if (p->version != ND2_LFB_WINDOW565 || f->failed || f->inside || f->dirty || f->recording ||
        f->pending_target || f->sampling.type || f->extra_bound || f->fp_bound || f->fp_target ||
        f->alpha_target || f->packed_depth || f->glide_front || f->glide_aux ||
        f->glide_1555 || f->glide_rgba || !r->rgb565 || !f->glide_window565 ||
        f->glide_window565 != r->base || f->glide_window_z16 != r->depth ||
        r->draw.width != p->width || r->draw.height != p->height ||
        !c || c->depth || c->alpha || c->offscreen || c->plain || c->sample_type || c->fp ||
        c->base != r->base || c->pitch != r->pitch || c->width != p->width || c->height != p->height ||
        (p->format != 15 && (p->color != r->base || p->pitch != r->pitch))) return FALSE;
    if (p->z) {
        Surface8 *z = surface8(f, f->zHandle);
        if (!z || z->depth != SURFACE_D16 || z->sample_type || z->base != r->depth ||
            z->pitch != r->zPitch || z->width != p->width || z->height != p->height ||
            p->z != r->depth || p->z_pitch != r->zPitch) return FALSE;
    }
    return glide_lfb_texture9(f, p, nd2_lfb_size(p->format));
}

// A 32-bit lock binds either a flip-chain page or the original window
// back buffer. D24S8 is not lockable, so the driver supplies its address.
static BOOL glide_lfb9(Frame *f, ND2Lfb *request, DWORD width, DWORD height, DWORD scan)
{
    const Render *r = &f->target;
    Surface8 *c = surface8(f, f->handle);
    BOOL window = request->version == ND2_LFB_WINDOW32;
    DWORD desktop_width = width, desktop_height = height;
    if (window) {
        if (f->glide_chain32 || f->glide_front || f->glide_pages || f->glide_timing ||
            !f->glide_window_base || f->glide_window_base != r->base ||
            f->glide_window_depth != r->depth) return FALSE;
        width = request->width;
        height = request->height;
    } else if (!f->glide_chain32 || f->glide_window_base) return FALSE;
    if (!f->glide_rgba || !f->glide_z24 || !f->glide_prefog || f->glide_aux ||
        f->failed || f->inside || f->dirty || f->recording || f->pending_target ||
        f->sampling.type || f->extra_bound || f->fp_bound || f->fp_target || f->alpha_target || r->rgb565 ||
        r->draw.width != width || r->draw.height != height ||
        !c || c->depth || c->alpha || c->offscreen || c->plain || c->sample_type || c->fp ||
        c->base != r->base || c->pitch != r->pitch || c->width != width || c->height != height ||
        request->color != r->base || request->pitch != r->pitch || request->z || request->z_pitch)
        return FALSE;
    ND2Lfb p;
    vertex_copy8(&p, request, sizeof p);
    if (r->depth) {
        Surface8 *z = surface8(f, f->zHandle);
        if (!z || z->depth != SURFACE_D24S8 || f->packed_depth != SURFACE_D24S8 ||
            z->sample_type || z->base != r->depth || z->pitch != r->zPitch ||
            z->width != width || z->height != height) return FALSE;
        p.z = r->depth;
        p.z_pitch = r->zPitch;
    } else if (f->packed_depth || f->zHandle || r->zPitch) return FALSE;
    if (!nd2_lfb_valid32(&p, desktop_width, desktop_height, scan, texture_end9())) return FALSE;
    if (!glide_lfb_texture9(f, &p, nd2_lfb_size32(p.format))) return FALSE;
    request->z = p.z;
    request->z_pitch = p.z_pitch;
    return TRUE;
}

static BYTE *glide_heap9(void);
static BOOL activate_1555(void);

static BOOL glide_aux_rect(DWORD action)
{
    return action == RS8_GLIDE_AUX_RECT_READ || action == RS8_GLIDE_AUX_RECT_WRITE;
}

static BOOL glide_aux_action(DWORD action)
{
    return action == RS8_GLIDE_AUX_READ || action == RS8_GLIDE_AUX_WRITE ||
           action == RS8_GLIDE_AUX_LOAD || glide_aux_rect(action);
}

// D24S8 itself is not lockable. The active device pairs its depth
// surface with a temporary lockable XRGB target, outside a scene.
// Neither the desktop escape nor the command supplies an address.
static BOOL glide_aux9(Frame *f, const BYTE *p, DWORD n)
{
    const Render *r = &f->target;
    DWORD w = r->draw.width, h = r->draw.height;
    Surface8 *c = surface8(f, f->handle), *z = surface8(f, f->zHandle);
    DWORD action = f->glide_aux;
    f->glide_aux = 0;
    // A window uses the same D24S8 staging operation but has no flip
    // chain. Neither the application back buffer nor the desktop can
    // serve as scratch. Packed restores are only for an independent
    // texture depth surface, never the original window depth.
    BOOL window = f->glide_window_base && !f->glide_front && !f->glide_pages &&
                  r->base != f->glide_window_base &&
                  (action != RS8_GLIDE_AUX_LOAD ||
                   (f->glide_window_depth && r->depth != f->glide_window_depth));
    if (!f->glide_rgba || !f->glide_z24 || !(f->glide_chain32 || window) || f->alpha_target ||
        f->inside || f->dirty || f->failed || f->recording || f->pending_target ||
        f->sampling.type || f->extra_bound || f->fp_bound || f->fp_target || r->rgb565 ||
        f->packed_depth != SURFACE_D24S8 || !c || c->alpha || !c->offscreen || c->depth || c->plain ||
        c->sample_type || c->fp || c->base != r->base || c->pitch != r->pitch ||
        c->width != w || c->height != h || !z || z->depth != SURFACE_D24S8 ||
        z->sample_type || z->base != r->depth || z->pitch != r->zPitch ||
        z->width != w || z->height != h || !heap_rows_valid(r->depth, w, h, r->zPitch, 4, target_rows9(f)) ||
        !r->base || !targets_rows_valid(r->base, w, h, r->pitch, r->depth, r->zPitch, 0, target_rows9(f)) ||
        !glide_aux_action(action) || wide(p) != 1 || wide(p + 4) != action || n > 1)
        return FALSE;
    // A missing rectangle must never turn a partial upload into a
    // whole-plane write. Older operations keep their full-size check.
    DWORD left = 0, top = 0, right = w, bottom = h;
    if (glide_aux_rect(action)) {
        if (n != 1) return FALSE;
        left = wide(p + 16);
        top = wide(p + 20);
        right = wide(p + 24);
        bottom = wide(p + 28);
        if (left >= right || top >= bottom || right > w || bottom > h) return FALSE;
    } else if (n && (wide(p + 16) || wide(p + 20) || wide(p + 24) != w || wide(p + 28) != h)) {
        return FALSE;
    }
    BYTE *heap = glide_heap9();
    if (!heap) return FALSE;
    BOOL read = action == RS8_GLIDE_AUX_READ || action == RS8_GLIDE_AUX_RECT_READ;
    DWORD bytes = (right - left) * 4;
    for (DWORD y = top; y < bottom; ++y) {
        DWORD *row = (DWORD *)(heap + r->base + y * r->pitch);
        DWORD *depth = (DWORD *)(heap + r->depth + y * r->zPitch);
        if (read) vertex_copy8(row + left, depth + left, bytes);
        else if (action == RS8_GLIDE_AUX_LOAD) vertex_copy8(depth, row, bytes);
        // Raw LFB writes carry 24 depth bits, not a stencil mask.
        else for (DWORD x = left; x < right; ++x)
            depth[x] = (row[x] & 0xffffff00u) | (depth[x] & 255);
    }
    if (read) dirty_image9(f, f->handle, r->base);
    f->reload_target = TRUE;
    f->glide_aux_count = (f->glide_aux_count + 1) & 0xffff;
    return TRUE;
}
#endif

static BOOL state8(Frame *f, DWORD id, DWORD value)
{
    RS8Style *s = &f->packet.style;
    switch (id) {
    case 7: return scalar_state8(f, &s->z, value);
    case 8: return scalar_state8(f, &f->fill, value);
    case 9: return value != RS8_SHADE_PERSPECTIVE && scalar_state8(f, &s->shade, value);
    case 14: return scalar_state8(f, &s->write_z, value);
    case 15: return scalar_state8(f, &s->test, value);
#ifdef RS_XPDM_GPU
    case 16: return scalar_state8(f, &f->last_pixel, !!value);
#endif
    case 19: return scalar_state8(f, &s->source, value);
    case 20: return scalar_state8(f, &s->destination, value);
    case 22: return scalar_state8(f, &s->cull, value);
    case 23: return scalar_state8(f, &s->compare_z, value);
    case 24: return scalar_state8(f, &s->reference, value & 255);
    case 25: return scalar_state8(f, &s->compare, value);
    case 26: return scalar_state8(f, &s->dither, value);
    case 27: return scalar_state8(f, &s->blend, value);
    case 28: return scalar_state8(f, &s->fog, value);
    case 29: return scalar_state8(f, &s->specular, value);
    case 34: return scalar_state8(f, &s->fog_color, value);
    case 47:
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_GLIDE_8888
        if (f->glide_rgba && f->glide_z24) {
            // Like a flip, an auxiliary transfer is never state-block data.
            if (glide_aux_action(value)) {
                if (!f->recording) f->glide_aux = value;
                return TRUE;
            }
            if (!f->recording) f->glide_aux = 0;
        }
        if (value == RS8_GLIDE_WINDOW_TAG && f->glide_window_base &&
            f->target.base == f->glide_window_base && !f->target.rgb565 && f->argb &&
            !f->sampling.type && !f->fp_target && !f->alpha_target && !f->glide_chain32 &&
            !f->glide_front && !f->glide_pages && !f->glide_timing &&
            (!f->target.depth || f->packed_depth == SURFACE_D24S8)) {
            if (!f->recording && !f->glide_rgba && !f->glide_samples && !f->glide_1555) {
                f->glide_window_depth = f->target.depth;
                f->glide_rgba = f->glide_z24 = f->glide_prefog = TRUE;
            }
            return TRUE;
        }
        // Sampling is a property of the owning display chain. Do not
        // capture the opt-in as a state block or enable it on a texture.
        BOOL quad = value == RS8_GLIDE_SS4_TAG || value == RS8_GLIDE_SS4A1_TAG ||
                    value == RS8_GLIDE_SS4A8_TAG;
        BOOL eight = value == RS8_GLIDE_SS8_TAG || value == RS8_GLIDE_SS8A1_TAG ||
                     value == RS8_GLIDE_SS8A8_TAG;
        if ((quad && !f->glide_chain4) || (eight && !f->glide_chain8)) return TRUE;
        unsigned samples = eight ? 8 : quad ? 4 : 2;
        if ((value == RS8_GLIDE_SS2_TAG || value == RS8_GLIDE_SS4_TAG || value == RS8_GLIDE_SS8_TAG) &&
            f->glide_chain2 && f->target.rgb565 && !f->sampling.type && !f->fp_target && !f->packed_depth) {
            if (!f->recording && !f->glide_1555 && !f->glide_samples) {
                f->glide_samples = samples;
                f->reload_target = TRUE;
            }
            return TRUE;
        }
        if (((value == RS8_GLIDE_1555_TAG && f->glide_chain15) ||
             ((value == RS8_GLIDE_SS2A1_TAG || value == RS8_GLIDE_SS4A1_TAG ||
               value == RS8_GLIDE_SS8A1_TAG) && f->glide_chain2a1)) &&
            f->target.rgb565 && !f->sampling.type && !f->fp_target && !f->packed_depth) {
            if (!f->recording && !f->glide_samples && !f->glide_1555 && activate_1555()) {
                f->glide_1555 = TRUE;
                f->glide_alpha = FALSE;
                f->glide_control = RS8_GLIDE_1555 | (4 << 2);
                if (value != RS8_GLIDE_1555_TAG) {
                    f->glide_samples = samples;
                    f->reload_target = TRUE;
                }
            }
            return TRUE;
        }
        if (((value == RS8_GLIDE_8888_TAG && f->glide_chain32) ||
             ((value == RS8_GLIDE_SS2A8_TAG || value == RS8_GLIDE_SS4A8_TAG ||
               value == RS8_GLIDE_SS8A8_TAG) && f->glide_chain2a8)) &&
            !f->target.rgb565 && !f->sampling.type && !f->fp_target && f->argb) {
            if (!f->recording && !f->glide_rgba && !f->glide_samples && !f->glide_1555) {
                f->glide_rgba = f->glide_timing = f->glide_pages = TRUE;
                if (value != RS8_GLIDE_8888_TAG) {
                    f->glide_samples = samples;
                    f->reload_target = TRUE;
                }
            }
            return TRUE;
        }
#endif
        if ((f->glide_timing && rs8_glide_swap_valid(value)) ||
            (f->glide_pages && rs8_glide_page_valid(value))) {
            if (!f->recording) f->glide_swap = value;
            return TRUE;
        }
#endif
        return scalar_state8(f, &s->bias, value);
    case 52: return scalar_state8(f, &f->stencil, value);
    case 60: return scalar_state8(f, &s->factor, value);
#ifdef RS_XPDM_GPU
    case 53: case 54: case 55: case 56: {
        if (!f->d24s8) return TRUE;
        RS8Depth9 *ds = &f->stencil_state;
        unsigned *field = id == 53 ? &ds->fail : id == 54 ? &ds->zfail : id == 55 ? &ds->pass : &ds->func;
        return value && value <= 8 && scalar_state8(f, field, value);
    }
    case 57: case 58: case 59: {
#ifdef RS_XPDM_GLIDE_8888
        // Only a 16-bit display chain can opt into H5 blend equations.
        // Dither is always supplied separately by the ZBIAS decoder.
        if (id == 57 && f->glide_eq) {
            DWORD tag = f->glide_1555 ? RS8_GLIDE_1555 : RS8_GLIDE_EQ565;
            BOOL valid = (value & 0xffff0c00u) == tag && rs8_glide_eq_valid(value);
            if (f->glide_1555) {
                if (valid) return scalar_state8(f, &f->glide_control, value);
            } else if (!scalar_state8(f, &f->glide_control, valid ? value : 0)) return FALSE;
        } else if (id == 57 && f->glide_1555 && (value & ~1023u) == RS8_GLIDE_1555 &&
                   rs8_glide_alpha_valid(value & 1023u))
            return scalar_state8(f, &f->glide_control, value);
        if (id == 57 && f->glide_rgba && f->glide_z24) {
            DWORD base = f->glide_prefog ? value & ~RS8_GLIDE_PREFOG_BIT : value;
            if (!scalar_state8(f, &f->glide_control, rs8_glide_control_valid(base) ? value : 0)) return FALSE;
        }
#endif
        RS8Depth9 *ds = &f->stencil_state;
        unsigned *field = id == 57 ? &ds->reference : id == 58 ? &ds->read_mask : &ds->write_mask;
        return !f->d24s8 || scalar_state8(f, field, value & 255);
    }
    case SCISSOR_TEST_ENABLE: return scalar_state8(f, &f->scissor, !!value);
    case 161: return scalar_state8(f, &f->antialias, !!value); // MULTISAMPLEANTIALIAS
    case 162: return scalar_state8(f, &f->sample_mask, value); // MULTISAMPLEMASK
    case 168: // D3DRS_COLORWRITEENABLE
        return !f->output_ops || scalar_state8(f, &f->color_write, value & 15);
    case 190: case 191: case 192: // D3DRS_COLORWRITEENABLE1..3
        return !f->mrt || scalar_state8(f, &f->extra_write[id - 190], value & 15);
    case 171: // D3DRS_BLENDOP
        return !f->output_ops || (value >= 1 && value <= 5 && scalar_state8(f, &f->blend_op, value));
    case 176: // D3DRS_ANTIALIASEDLINEENABLE
        return !f->smooth_lines || scalar_state8(f, &f->line_aa, !!value);
    case 175: // D3DRS_SLOPESCALEDEPTHBIAS
    case 195: // D3DRS_DEPTHBIAS
        if (!f->output9) return TRUE;
        if ((value & 0x7f800000u) == 0x7f800000u) return FALSE;
        return scalar_state8(f, id == 175 ? &f->output_state.slope : &f->output_state.bias, value);
    case 185: // D3DRS_TWOSIDEDSTENCILMODE
        return !f->two_sided || scalar_state8(f, &f->two_sided_enabled, !!value);
    case 186: case 187: case 188: case 189: { // D3DRS_CCW_STENCIL*
        if (!f->two_sided) return TRUE;
        DWORD *field = id == 186 ? &f->ccw_fail : id == 187 ? &f->ccw_zfail :
                       id == 188 ? &f->ccw_pass : &f->ccw_func;
        return value && value <= 8 && scalar_state8(f, field, value);
    }
    case 193: // D3DRS_BLENDFACTOR
        return !f->output9 || scalar_state8(f, &f->output_state.factor, value);
    case 194: // D3DRS_SRGBWRITEENABLE
        return !f->srgb || scalar_state8(f, &f->srgb_write, !!value);
    case 206: // D3DRS_SEPARATEALPHABLENDENABLE
        return !f->alpha_blend || scalar_state8(f, &f->separate_alpha, !!value);
    case 207: // D3DRS_SRCBLENDALPHA
    case 208: // D3DRS_DESTBLENDALPHA
        return !f->alpha_blend || (rs8_blend_factor(value) &&
            scalar_state8(f, id == 207 ? &f->alpha_source : &f->alpha_dest, value));
    case 209: // D3DRS_BLENDOPALPHA
        return !f->alpha_blend || (value >= 1 && value <= 5 && scalar_state8(f, &f->alpha_op, value));
#endif
    case 62:
        // SCENECAPTURE delimits command submission, not a drawable state.
#ifdef RS_XPDM_GPU
        if (f->recording) return FALSE;
#endif
        f->inside = !!value;
        return TRUE;
#ifdef RS_XPDM_TL
    default: return vertex_state8(f, id, value);
#endif
    }
    return TRUE;
}

static BOOL stage8(Frame *f, const BYTE *p)
{
    DWORD stage = word(p), state = word(p + 2), v = wide(p + 4);
    RS8Stage *s = &f->packet.style.stage;
#ifdef RS_XPDM_GPU
    // A lockable default-pool surface can be rewritten without
    // another GENERATEMIPSUBLEVELS command. Recheck it on a new bind.
    if (!state && v && f->automatic && !f->recording) {
        unsigned slot = *image_link8(f, v);
        if (slot && (f->mip_filter[slot-1] & AUTO_WRITE9)) dirty_mips9(f, slot-1);
    }
#endif
#ifdef RS_XPDM_TL
#ifdef RS_XPDM_PS
    if (stage >= 2 && stage < 6 && ((state >= 7 && state <= 10) || state == 22 || state == 23)) {
        unsigned *matrix = stage == 2 ? f->pixel.bump2 :
                           stage == 3 ? f->pixel.bump3 : f->high.bump[stage-4];
        return scalar_state8(f, &matrix[state <= 10 ? state - 7 : state - 18], v);
    }
#ifdef RS_XPDM_GPU
    // NT5 retains the public vertex sampler numbers after the displacement
    // sampler. Keep those four bindings distinct from the pixel registers.
    BOOL vertex = f->sm3 && stage >= 257 && stage < 257 + RS8_VS30_SAMPLERS;
    if (vertex) {
        stage = RS8_PS20_SAMPLERS + stage - 257;
        if (state == 24 || state == 21) return TRUE;
        if ((state == 16 || state == 17) && v > 2) return FALSE;
    }
    if (vertex || (f->ps20 && stage >= RS8_PS14_SAMPLERS && stage < RS8_PS20_SAMPLERS)) {
        unsigned index = stage - RS8_PS14_SAMPLERS;
        if (!state) return scalar_state8(f, &f->tex20[index], v);
#ifdef RS_XPDM_FIXED8
        if (f->fixed8 && index < 2 && ((state >= 7 && state <= 10) || state == 22 || state == 23))
            return scalar_state8(f, &f->fixed.pair[1].bump[index][state <= 10 ? state-7 : state-18], v);
#endif
        if (state == 24) return index >= 2 || scalar_state8(f, &f->transform20[index], v);
        s = &f->sampler20[index];
    } else
#endif
    if (stage == 4 || stage == 5) {
        unsigned index = stage - 4;
        if (!state) {
#ifdef RS_XPDM_GPU
            if (f->ps14) return scalar_state8(f, &f->tex_upper[index], v);
#endif
            return !v;
        }
        if (state == 24) return scalar_state8(f, &f->high.extra[index].transform, v);
        s = &f->high.extra[index].layer.stage;
    } else if (stage == 3) {
        if (!state) return scalar_state8(f, &f->tex3, v);
        if (state == 24) return scalar_state8(f, &f->pixel.fourth.transform, v);
        s = &f->pixel.fourth.layer.stage;
    } else
#endif
    if (stage < 2 && ((state >= 7 && state <= 10) || state == 22 || state == 23)) {
        unsigned *matrix = stage ? f->middle_bump : f->bump;
        return scalar_state8(f, &matrix[state <= 10 ? state - 7 : state - 18], v);
    } else if (stage == 1 || stage == 2) {
        RS8Second *extra = stage == 1 ? &f->second : &f->third;
        if (!state) return scalar_state8(f, stage == 1 ? &f->tex1 : &f->tex2, v);
        if (state == 24) return scalar_state8(f, &extra->transform, v);
        s = &extra->layer.stage;
    } else
#endif
    if (stage) return state != 0 || !v;
    // The upper halves of legal U/V values are reserved for the
    // driver. Do not let a state value inject part of a border colour.
    if (state >= 12 && state <= 14 && v > 5) return FALSE;
#ifdef RS_XPDM_GPU
    // Validate the entire incoming argument before using spare bits
    // in the snapshot. State blocks record ARG0 and RESULTARG separately.
    if ((state == 2 || state == 3 || state == 5 || state == 6) && !rs8_argument(v)) return FALSE;
    if (f->texture_inputs && stage < RS_XPDM_FIXED_COUNT) {
        switch (state) {
        case 26: case 27: // COLORARG0, ALPHAARG0
            if (!rs8_argument(v)) return FALSE;
            f->has_operands = TRUE;
            return scalar_state8(f, state == 26 ? &f->operand[stage].color0 : &f->operand[stage].alpha0, v);
        case 28: // RESULTARG
            if (v != 1 && v != 5) return FALSE;
            f->has_operands = TRUE;
            return scalar_state8(f, &f->operand[stage].result, v);
        case 32: // CONSTANT
            f->has_operands = TRUE;
            return scalar_state8(f, &f->operand[stage].argb, v);
        case 1: case 4:
            if (rs8_ternary(v)) f->has_operands = TRUE;
            break;
        case 2: case 3: case 5: case 6:
            if ((v & 15) == 6) f->has_operands = TRUE;
            break;
        }
    }
#endif
    switch (state) {
    case 0: return scalar_state8(f, &f->tex, v);
    case 1: return scalar_state8(f, &s->color, v);
    case 2: return scalar_state8(f, &s->color1, v);
    case 3: return scalar_state8(f, &s->color2, v);
    case 4: return scalar_state8(f, &s->alpha, v);
    case 5: return scalar_state8(f, &s->alpha1, v);
    case 6: return scalar_state8(f, &s->alpha2, v);
    case 11: return v == rs8_coord_index(v) && scalar_state8(f, &s->coord, v);
    case 12: return scalar_state8(f, &s->u, v) && scalar_state8(f, &s->v, v);
    case 13: return scalar_state8(f, &s->u, v);
    case 14: return scalar_state8(f, &s->v, v);
#ifdef RS_XPDM_GPU
    case 15:
        if (!f->address_modes) return TRUE;
        if (v) f->has_border = TRUE;
        return scalar_state8(f, &f->border[stage], v);
    case 25: // D3DTSS_ADDRESSW
        if (!f->volume) return TRUE;
        return v >= 1 && v <= 5 && scalar_state8(f, &f->address_w[stage], v);
    case 19: // D3DTSS_MIPMAPLODBIAS. Never use the FPU in the display driver.
        if (!f->sampler_lod) return TRUE;
        if ((v & 0x7f800000u) == 0x7f800000u) return FALSE;
        if (v & 0x7fffffffu) f->has_lod = TRUE;
        return scalar_state8(f, &f->lod_bias[stage], v);
    case 20: // D3DTSS_MAXMIPLEVEL
        if (!f->sampler_lod) return TRUE;
        if (v) f->has_lod = TRUE;
        if (!f->texture4k && v >= RS8_LARGE_LODS) v = RS8_LARGE_LODS - 1;
        return scalar_state8(f, &f->max_level[stage], v);
    case 21: // D3DTSS_MAXANISOTROPY
        if (!f->anisotropy) return TRUE;
        if (v > f->anisotropy) v = f->anisotropy;
        if (v > 1) f->has_lod = TRUE;
        return scalar_state8(f, &f->max_aniso[stage], v);
    case 29: // D3DTSS_SRGBTEXTURE (D3DSAMP_SRGBTEXTURE at the API)
        if (!f->srgb) return TRUE;
        if (v) f->has_srgb = TRUE;
#ifdef RS_XPDM_SRGB_CHANNELS
        if (f->srgb_channels && v) return scalar_state8(f, &f->linearize[stage], 2);
#endif
        return scalar_state8(f, &f->linearize[stage], !!v);
#endif
    case 16: return scalar_state8(f, &s->mag, v);
    case 17:
#ifdef RS_XPDM_GPU
        if (v > 3) return FALSE;
        if (v == 3 && !f->anisotropy) v = 2;
#endif
        return scalar_state8(f, &s->min, v);
    case 18:
#ifdef RS_XPDM_DDI8
        // NT5 passes the caller's enum even to a newer driver. Convert
        // to wire values (D3DTFP, 1..3) once, before recording a block.
#ifdef RS_XPDM_CONTEXT9
        if (f->legacy_dp2)
            return v >= 1 && v <= 3 && scalar_state8(f, &s->mip, v);
#endif
        // D3DTEXF_NONE/POINT/LINEAR are 0/1/2 for D3D8 and D3D9.
        if (v > 2) return FALSE;
        return scalar_state8(f, &s->mip, v + 1);
#else
        return scalar_state8(f, &s->mip, v);
#endif
    case 24: return scalar_state8(f, &f->transform, v);
    }
    return TRUE;
}

#ifdef RS_XPDM_TL
static BOOL layer8(Frame *f, unsigned stage, DWORD key, DWORD transform, const RS8Stage *t, RS8Image *image)
{
    if (key) return (!transform || transform == 2) && binding8(f, stage, key, t->color, image);
    if (!rs8_untextured(t)) return FALSE;
    f->copied[stage] = 0;
    image->format = RS8_COLOR_ONLY;
    image->levels = 0;
    return TRUE;
}
#endif

#ifdef RS_XPDM_PS
#include "pixels8.inc"
#endif

static BOOL texture_ok(Frame *f)
{
    // For XYZRHW the software vertex pipeline has already applied the
    // texture matrix. For XYZ the RS model-space path applies it.
    // Projected stages need the full vector through interpolation.
#ifdef RS_XPDM_TL
#ifdef RS_XPDM_PS
    f->extended = 0;
#ifdef RS_XPDM_GPU
    // State blocks restore axes, border, sRGB and mip states independently.
    // Repack before copying any stage into the live draw descriptor.
    if (f->has_border || f->has_srgb || f->has_lod || f->has_operands || f->has_wrap) {
        RS8Stage *stage[] = {&f->packet.style.stage, &f->second.layer.stage,
                             &f->third.layer.stage, &f->pixel.fourth.layer.stage,
                             &f->high.extra[0].layer.stage, &f->high.extra[1].layer.stage
#ifdef RS_XPDM_FIXED8
                             , &f->sampler20[0], &f->sampler20[1]
#endif
        };
        for (unsigned j = 0; j < RS_XPDM_FIXED_COUNT; ++j) {
            if (f->has_wrap) rs8_set_wrap(stage[j], f->wrap[j]);
            if (f->has_operands)
                rs8_set_operands(stage[j], f->operand[j].color0, f->operand[j].alpha0,
                                  f->operand[j].result, f->operand[j].argb);
            rs8_set_sampler(stage[j], f->border[j], f->linearize[j]);
            if (f->has_lod) {
                rs8_set_levels(stage[j], f->lod_bias[j], f->max_level[j]);
                rs8_set_anisotropy(stage[j], f->max_aniso[j]);
            }
        }
#ifndef RS_XPDM_FIXED8
        if (f->has_wrap)
            for (unsigned j = RS8_PS14_SAMPLERS; j < RS8_PS20_COORDS; ++j)
                rs8_set_wrap(&f->sampler20[j-RS8_PS14_SAMPLERS], f->wrap[j]);
#endif
    }
#endif
    if (f->active_ps || f->cubes || f->pixel.fourth.layer.stage.color > 1
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_DEPTH_TEXTURES
        || f->shadow_count
#endif
        || f->volume_count || projection8(f)
#endif
    ) {
        if (!pixel_images8(f)) return FALSE;
        if (f->extended) return TRUE;
    }
#endif
    const RS8Stage *first = &f->packet.style.stage;
    const RS8Stage *second = &f->second.layer.stage;
    const RS8Stage *third = &f->third.layer.stage;
    f->layers = 0;
    // D3DTOP_DISABLE ends the fixed cascade. Do not resolve a stale
    // handle or regenerate mip levels for a stage that cannot sample.
    // Active pixel programs have already selected their own bindings.
    BOOL unused = !f->tex && !rs8_untextured(first);
#ifdef RS_XPDM_FIXED8
    unused = unused || first->color == 1;
#endif
    if (unused) {
        f->copied[0] = 0;
        f->packet.image.levels = f->packet.image.format = 0;
        return TRUE;
    }
    BOOL dual = first->color > 1 && second->color > 1 && (f->tex1 || rs8_untextured(second));
    BOOL triple = dual && third->color > 1 && (f->tex2 || rs8_untextured(third));
    // Bump mapping perturbs a real sample in the following stage.
    if (rs8_bump(first->color) && (!dual || !f->tex1 || rs8_bump(second->color))) return FALSE;
    if (dual && rs8_bump(second->color) && (!triple || !f->tex2)) return FALSE;
    if (triple && (rs8_bump(third->color) ||
        !layer8(f, 2, f->tex2, f->third.transform, third, &f->third.layer.image))) return FALSE;
    if (dual && !layer8(f, 1, f->tex1, f->second.transform, second, &f->second.layer.image)) return FALSE;
    if (!layer8(f, 0, f->tex, f->transform, first, &f->packet.image)) return FALSE;
    f->layers = triple ? 3 : dual ? 2 : 1;
    return TRUE;
#else
    return f->tex < RS8_HANDLES && (f->transform == 0 || f->transform == 2) &&
           rs8_matches_image(f->packet.style.stage.color, f->images[f->tex].format) &&
           rs8_image_valid(&f->images[f->tex], FB_SIZE, texture_end9());
#endif
}

#ifdef RS_XPDM_MRT_SRGB
// D3DRS_SRGBWRITEENABLE is one render state, but only X8/A8 targets
// can consume it. Older hosts reject the bit with an extended RT0.
static BOOL write_srgb8(const Frame *f, BOOL multi)
{
    if (!f->srgb_write || f->target.rgb565) return FALSE;
    if (!f->fp_target) return TRUE;
    if (multi && f->mrt_srgb) {
        for (unsigned i = 0; i < RS8_TARGET_COUNT - 1; ++i)
            if (f->targets.extra[i].pitch && !f->formats[i+1]) return TRUE;
    }
    return FALSE;
}
#elif defined(RS_XPDM_GPU)
// Preserve the DDI 8 path, including its packet layout and state tests.
#define write_srgb8(f, multi) ((f)->srgb_write && !(f)->target.rgb565 && !(f)->fp_target)
#endif

static BOOL submit8(Frame *f, const Vertices *vp, DWORD n, DWORD kind, DWORD start, DWORD indices, DWORD step)
{
    if (!vp || !vp->v || !vp->stride) return FALSE;
#ifdef RS_XPDM_GPU
    if (rs8_is_line(kind)) {
        if (!f->lines || kind > RS8_LINE_STRIP) return FALSE;
        if (f->last_pixel) kind += RS8_LINES_LAST - RS8_LINES;
    } else if (kind == RS8_WIRE_FAN) {
        if (f->fill != 2 || !f->polygon_fill || n > 30) return FALSE;
    } else if (kind != RS8_POINTS && f->fill != 3) {
        if (!f->polygon_fill || kind < RS8_SINGLE || kind > RS8_FAN ||
            (f->fill != 1 && f->fill != 2)) return FALSE;
        kind |= f->fill == 1 ? RS8_FILL_POINT : RS8_FILL_WIRE;
    }
    if (!resolve_target9(f) || (f->stencil && !stencil_bits8(f->packed_depth))) return FALSE;
#else
    if (f->fill != 3 || f->stencil) return FALSE;
#endif
    RS8Packet *q = &f->packet;
#ifdef RS_XPDM_TL
    if (!texture_ok(f)) {
        xpdm_report(187, f->tex);
        return FALSE;
    }
#else
    if (f->tex) {
        if (!texture_ok(f)) {
            xpdm_report(187, f->tex);
            return FALSE;
        }
        const RS8Image *tex = &f->images[f->tex];
        for (unsigned i = 0; i < sizeof(*tex); ++i) ((BYTE *)&q->image)[i] = ((const BYTE *)tex)[i];
    } else q->image.levels = 0;
#endif
    q->vertices = address8(vp->v);
#ifdef RS_XPDM_TL
    q->bytes = draw_bytes8(vp, start);
    if (!q->bytes) return FALSE;
#else
    q->bytes = vp->bytes;
#endif
    q->stride = vp->stride;
    q->fvf = vp->type;
#ifdef RS_XPDM_GPU
    unsigned tween = 0;
    // NT5 D3D8 SETVERTEXSHADER sends XYZBn without LASTBETA_UBYTE4
    // even for an indexed blend. Only the inline DDI 8 FVF has this
    // ambiguity. The extra beta must be exactly one packed DWORD.
    // Do not change the binding when a render state toggles.
    if (f->matrix_palette && f->indexed_blend && f->vertex_blend &&
        !f->active_vs && !f->declaration && q->fvf == f->stream.fvf) {
        unsigned count = f->vertex_blend == 256 ? 0 : f->vertex_blend;
        if (count <= 3 && (q->fvf & 0xf00f) == 6 + 2*count) q->fvf |= RS8_BETA_BYTES;
    }
    if (!f->active_vs && (q->fvf & 14) == 4 && vp->v != (const BYTE *)&f->gather &&
        !post_vertex30(f, q)) return FALSE;
#endif
    q->start = start;
    q->count = n;
    q->primitive = kind;
    q->indices = indices;
    q->index_stride = step;
    unsigned op = RS8_DRAW;
#ifdef RS_XPDM_TL
#ifdef RS_XPDM_VS
    if (f->active_vs && !f->active_vs->fvf && q->fvf == f->active_vs->handle) {
        const void *constants = &f->constants;
#ifdef RS_XPDM_GPU
        if (f->function && !(constants = constants9(f))) return FALSE;
#endif
        f->binding = (RS8VSBinding){f->layers ? f->layers : 1, address8(&f->active_vs->code),
                                    address8(constants)};
        op = RS8_VS_DRAW;
    } else
#endif
    if ((q->fvf & 14) == 2 || rs8_beta_slots(q->fvf)) {
#ifdef RS_XPDM_GPU
        unsigned slots = rs8_beta_slots(q->fvf), format = rs8_index_format(q->fvf);
        unsigned weights = f->vertex_blend;
        if (weights == 255) { // D3DVBF_TWEENING
            if (!f->vertex_tween || !f->tween_layout || slots || vp->v != (const BYTE *)&f->gather ||
                (f->tween_factor & 0x7fffffffu) >= 0x7f800000u) return FALSE;
            tween = f->tween_layout;
            q->tween_factor = f->tween_factor;
            q->weights = weights = 0;
        }
        BOOL indexed = f->indexed_blend && weights;
        if ((format && !f->matrix_palette) || (indexed && !format)) return FALSE;
        // D3DVBF_0WEIGHTS selects one matrix, unlike D3DVBF_DISABLE.
        if (indexed && weights == 256) weights = 0;
        // Indices must immediately follow the active weights. A
        // second possible index offset is ambiguous on NT5 SWVP.
        if (weights > 3 || weights > slots - !!format ||
            (indexed && weights + 1 != slots)) return FALSE;
        if (slots) {
            q->weights = weights | (indexed ? RS8_INDEXED_WEIGHTS : 0);
            q->extra_world = address8(f->extra_world);
        } else if (!tween) {
            // D3DRS_CLIPPING changes D3D software transform rounding.
            // Older hosts ignore this word for plain XYZ.
            q->viewport_order = f->clipping ? 0 : RS8_SCALE_MATRIX;
        }
#else
        if (rs8_beta_slots(q->fvf) || f->vertex_blend || f->clip_mask) return FALSE;
#endif
        op = RS8_MODEL;
        f->tl.transform = f->transform;
    }
#ifdef RS_XPDM_GPU
    // An unrecognised XYZBn layout (including a plain B4) is not
    // pre-transformed. Never pass it to the XYZRHW path.
    if (op == RS8_DRAW && (q->fvf & 14) >= 6) return FALSE;
    // Record the actual vertex path before a pixel shader replaces
    // the opcode. Software VP can leave XYZRHW inside the guard band
    // but outside the viewport. Preserve subpixel positions and clip
    // writes, even for a draw without an explicit scissor.
    BOOL viewport = op == RS8_DRAW && f->tl.width && f->tl.height &&
                    (f->tl.x || f->tl.y || f->tl.width != q->width || f->tl.height != q->height);
    BOOL user = f->clipping && f->clip_mask && op != RS8_DRAW;
    BOOL clip_tl = f->sm3 && f->split_constants && f->clipping && op == RS8_DRAW;
    if (user && (!f->user_clip || !f->output9 || (f->clip_mask >> RS8_USER_PLANES))) return FALSE;
#endif
#ifdef RS_XPDM_PS
    if (f->extended) {
        if (op != RS8_VS_DRAW) f->binding = (RS8VSBinding){f->layers, 0, 0};
        if (f->active_ps) op = f->active_ps->ps20 ? RS8_PS20_DRAW :
                               f->active_ps->ps14 ? RS8_PS14_DRAW : RS8_PS_DRAW;
#ifdef RS_XPDM_FIXED8
        else if (f->layers > RS8_PS14_SAMPLERS) op = RS8_CASCADE8;
#endif
        else op = f->layers > 4 ? RS8_CASCADE6 : RS8_PS_CASCADE;
    } else
#endif
    if (f->layers >= 2 && (op == RS8_DRAW || op == RS8_MODEL)) {
        if (f->layers == 3) {
            op = op == RS8_MODEL ? RS8_TRIPLE_MODEL : RS8_TRIPLE;
        } else if (rs8_bump(q->style.stage.color)) op = op == RS8_MODEL ? RS8_ENV_MODEL : RS8_ENV;
        else op = op == RS8_MODEL ? RS8_DUAL_MODEL : RS8_DUAL;
    }
#endif
#ifdef RS_XPDM_GPU
    BOOL multi = f->extra_bound && op == RS8_PS20_DRAW;
    BOOL fp = f->fp_target || (multi && f->fp_bound);
#ifdef RS_XPDM_UNORM_TARGETS
    if (f->sampling.type && f->fp_target == RS8_565) fp = FALSE;
#endif
    if (fp && !multi && f->extra_bound) {
        // A fixed-function draw has no secondary outputs. The next
        // command reconstructs the active set from its surface handles.
        for (unsigned i = 1; i < RS8_TARGET_COUNT; ++i) {
            f->targets.extra[i-1] = (RS8ColorTarget9){0};
            f->formats[i] = 0;
        }
    }
    if (f->scissor || viewport) {
        q->left = q->top = 0;
        q->right = q->width;
        q->bottom = q->height;
        if (viewport) {
            const RS8Transform *t = &f->tl;
            if (t->x >= q->width || t->y >= q->height ||
                t->width > q->width - t->x || t->height > q->height - t->y) return FALSE;
            q->left = t->x;
            q->top = t->y;
            q->right = t->x + t->width;
            q->bottom = t->y + t->height;
        }
        if (f->scissor && !intersect8(q, &f->rect)) return TRUE;
        if (q->left || q->top || q->right != q->width || q->bottom != q->height) op |= RS8_SCISSOR;
    }
    if (vp->v == (const BYTE *)&f->gather) op |= RS8_GATHER;
    BOOL pixel_fog = f->table_fog && q->style.fog && f->fog_mode;
    if (!pixel_fog && f->vs20 && q->style.fog && ((f->function && f->active_vs) ||
        (!f->active_vs && (q->fvf & RS8_FVF_FOG)) ||
        (f->split_constants && !f->active_vs && (q->fvf & 14) != 4 && f->tl.fog_mode)))
        op |= RS8_SEPARATE_FOG;
    if (!prepare_target8(f, FALSE)) return FALSE;
    if (alpha_target8(f)) op |= RS8_ARGB;
    if (fp) op |= RS8_FLOAT_TARGETS;
    if (write_srgb8(f, multi)) op |= RS8_SRGB_WRITE;
    DWORD channels = f->color_write | (f->blend_op << 4);
    if (alpha_target8(f) && f->separate_alpha && q->style.blend && (f->color_write & 8))
        channels |= rs8_alpha_channels(f->alpha_op, f->alpha_source, f->alpha_dest);
#ifdef RS_XPDM_GLIDE_8888
    DWORD control = f->glide_rgba && f->glide_z24 && !f->target.rgb565 && !user && !multi && !fp &&
                    !f->sampling.type && !f->srgb_write ? f->glide_control : 0;
    // The pre-fog factor also needs OUTPUT9 when alpha writes are masked.
    BOOL prefog = (control & RS8_GLIDE_PREFOG_BIT) && q->style.blend &&
                  q->style.destination == 3 && q->style.source <= 11;
    if (control && q->style.blend && ((f->color_write & 8) || prefog))
        channels = (channels & 255) | rs8_alpha_channels(1 + ((control >> 14) & 3),
                                                        1 + ((control >> 11) & 7), 1 + ((control >> 8) & 7));
#endif
    if (f->packed_depth || user || multi || fp) {
        f->packed_output.output = f->output_state;
        f->packed_output.output.channels = channels;
        f->packed_output.depth = f->packed_depth && f->stencil ? f->stencil_state :
                                 (RS8Depth9){.d24s8 = !!f->packed_depth};
        if (f->packed_depth && f->stencil && f->two_sided_enabled && q->primitive != RS8_POINTS && !rs8_is_line(kind))
            f->packed_output.depth.d24s8 = rs8_two_sided(f->ccw_func, f->ccw_fail, f->ccw_zfail, f->ccw_pass);
#ifdef RS_XPDM_STENCIL4
        // Mask a copy. Switching targets must recover the full S8 state.
        if (f->stencil && f->packed_depth == SURFACE_D24X4S4)
            f->packed_output.depth = rs8_stencil4(f->packed_output.depth);
        if (f->packed_depth == SURFACE_D15S1) {
            f->packed_output.depth.reference &= 1;
            f->packed_output.depth.read_mask &= 1;
            f->packed_output.depth.write_mask &= 1;
        }
#endif
        q->output = address8(&f->packed_output);
        op |= RS8_OUTPUT9;
        op |= depth_op8(f->packed_depth);
        if (user) {
            f->planes.mask = f->clip_mask;
            op |= RS8_USER_CLIP;
        }
        if (multi) {
            op |= RS8_MRT;
            if (f->separate_alpha && q->style.blend)
                for (unsigned i = 0; i < RS8_TARGET_COUNT - 1; ++i) {
                    unsigned *flags = &f->targets.extra[i].flags;
                    if ((*flags & 24) == 24)
                        *flags |= rs8_alpha_channels(f->alpha_op, f->alpha_source, f->alpha_dest);
                }
        }
    } else if (f->output9 && ((channels >> 8) || ((f->output_state.bias | f->output_state.slope) & 0x7fffffffu) ||
                       (q->style.blend && (q->style.source >= 14 || q->style.destination >= 14)))) {
        f->output_state.channels = channels;
        q->output = address8(&f->output_state);
        op |= RS8_OUTPUT9;
    } else if (f->output_ops && ((f->color_write & 7) != 7 || (alpha_target8(f) && !(f->color_write & 8)) ||
                                 (q->style.blend && f->blend_op != 1))) {
        q->output = channels;
        op |= RS8_OUTPUT;
    }
    // Preserve the DP2 state for subsequent draws and state blocks. The
    // private mode only travels with this transformed draw.
    DWORD bias = q->style.bias, token = bias, dither = q->style.dither;
    BOOL glide = !f->sampling.type && f->glide_depth && (q->fvf & 14) == 4 && kind <= RS8_FAN &&
                 !(op & RS8_OUTPUT9);
#ifdef RS_XPDM_GLIDE_8888
    if (control && f->glide_depth && (q->fvf & 14) == 4 && kind <= RS8_FAN)
        glide = TRUE;
#endif
    unsigned aux = glide && f->glide_alpha && f->target.rgb565 && q->style.z == 1 &&
                   q->style.compare_z == 8 ? rs8_glide_alpha_base(token) : 0;
    if (aux) token = aux;
    unsigned matrix = glide && f->glide_dither && f->target.rgb565 && dither == 1 ?
                      rs8_glide_dither_mode(token) : 0;
    if (matrix) token &= ~(RS8_GLIDE_DITHER_TAG | RS8_GLIDE_SMALL);
    // Keep arbitrary nonzero application BOOLs out of the private range.
    q->style.dither = matrix ? matrix : !!dither;
#ifdef RS_XPDM_GLIDE_8888
    BOOL eq565 = f->glide_eq && (f->glide_control & 0xffff0000u) == RS8_GLIDE_EQ565;
    if (glide && (f->glide_1555 || eq565) && f->target.rgb565 && !f->packed_depth) {
        unsigned pattern = matrix == RS8_GLIDE_2X2 ? 1 : matrix ? 2 : 0;
        q->style.dither = f->glide_control | (pattern << 10);
    }
#endif
    unsigned fog = glide && !pixel_fog && f->glide_fog && q->style.fog && (q->fvf & 255) == 0xe4 &&
                   !(op & RS8_SEPARATE_FOG) ? rs8_glide_fog_mode(token) : 0;
    BOOL tmu = glide && f->glide_tmu && f->active_ps && f->active_ps->ps14 &&
               (fog ? !!(token & RS8_GLIDE_FOG_TMU) : rs8_glide_tmu_valid(token));
    unsigned selectors = (fog || tmu) ? (token >> 19) & 15 :
                         glide && f->glide_mips ? rs8_glide_selectors(token) : 0;
    unsigned z = (selectors || tmu || fog) ? rs8_glide_tag((token >> 16) & 7, 0) : token;
    unsigned mode = glide && q->style.z == 1 ? rs8_glide_mode(z) : 0;
    RS8Stage *a = &q->style.stage, *b = &f->second.layer.stage;
    unsigned color0 = a->color, color1 = b->color;
    if (tmu) {
        // Fixed-function colour ops are unused by a pixel shader.
        // Preserve both the DP2 combiner and the border state on return.
        if (rs8_tmu_valid(f->border[0])) a->color = f->border[0];
        if (rs8_tmu_valid(f->border[1])) b->color = f->border[1];
    }
    if (selectors) {
        if ((a->mip & 3) == 2) a->v |= (selectors & 3) * RS8_MIP_FLOOR;
        if ((b->mip & 3) == 2) b->v |= (selectors >> 2) * RS8_MIP_FLOOR;
    }
    if (mode) q->style.z = aux ? RS8_GLIDE_ALPHA : mode;
    if (mode || selectors || tmu || fog || matrix)
        q->style.bias = !mode ? 0 : aux ? bias & 1023 : token & 65535;
#ifdef RS_XPDM_GLIDE_8888
    if (mode && f->packed_depth) q->style.bias |= control & 0xff0000;
#endif
    unsigned old_fog = q->style.fog, old_table = q->fog_table;
    unsigned short table[32];
    RS8PixelFog parameters;
    if (pixel_fog) {
        // D3D selects Z for an affine projection, even with a depth
        // buffer disabled. The same rule applies to XYZRHW inputs.
        const unsigned *p = f->tl.projection;
        BOOL eye = f->w_fog || ((p[3] | p[7] | p[11]) & 0x7fffffffu) || p[15] != 0x3f800000u;
        parameters = (RS8PixelFog){f->fog_mode | (eye ? RS8_FOG_W : 0),
                                   f->tl.fog_start, f->tl.fog_end, f->tl.density};
        q->style.fog = address8(&parameters);
        op |= RS8_TABLE_FOG;
    } else if (fog) {
        // Keep the synchronous payload in the calling context. Neither
        // display escape nor application memory contains a driver pointer.
        op |= RS8_GLIDE_FOG;
        q->style.fog = fog;
#ifdef RS_XPDM_GLIDE_8888
        if (prefog && (op & RS8_OUTPUT9) && (op & RS8_ARGB)) q->style.fog |= RS8_FOG_PREFOG;
#endif
        q->fog_table = 0;
        if ((fog & 3) == 2) {
            for (unsigned j = 0; j < 32; ++j)
                table[j] = (unsigned short)f->constants.bits[RS8_GLIDE_FOG_REG + j / 4][j % 4];
            q->fog_table = address8(table);
        }
    }
    // Keep the running total in the guest. Overlapping intervals share
    // one counted draw. Clears, target exchanges and presents are excluded.
    if (f->counting) op |= RS8_COUNT_SAMPLES;
    if (clip_tl) op |= RS8_CLIP_TL;
    op |= sample_flags8(f, FALSE);
    if (f->line_aa && f->smooth_lines && q->style.blend && !(op & RS8_AA) &&
        (rs8_is_line(kind) || rs8_polygon_fill(kind) == RS8_FILL_WIRE))
        q->primitive |= RS8_LINE_AA;
    // The two legacy source factors also select the destination.
    // Keep the independent render states intact across draws, including
    // failed submissions and subsequent state-block capture.
    unsigned src_blend = q->style.source, dst_blend = q->style.destination;
    if (q->style.blend && (src_blend == 12 || src_blend == 13)) {
        q->style.source = src_blend == 12 ? 5 : 6;
        q->style.destination = src_blend == 12 ? 6 : 5;
    }
    // COLORPERSPECTIVE is advertised only to DDI 9. Keep the original
    // Gouraud selector for state blocks, D3D8 and legacy Glide draws.
    unsigned shade = q->style.shade;
    if (f->sm3 && f->split_constants && shade == 2 && !(mode || selectors || tmu || fog))
        q->style.shade = RS8_SHADE_PERSPECTIVE;
    unsigned scale = f->point.scale;
    if (user && kind == RS8_POINTS && f->sm3 && f->split_constants)
        f->point.scale |= RS8_POINT_PLANES;
    // The base layout stays bound when a state block turns tweening
    // off. Only this submission references the extra fields.
    f->gather.count |= tween;
#ifdef RS_XPDM_VOLUME_ANISO9
    unsigned saved_min[RS_XPDM_FIXED_COUNT];
    BOOL linear_volume = f->extended && !f->volume_anisotropy && (f->pixel.cubes & 0xff0000u) &&
                         (!f->active_ps || !f->active_ps->ps20);
    if (linear_volume) volume_stages9(f,saved_min,FALSE);
#endif
    BOOL sent = send8(f, op);
#ifdef RS_XPDM_VOLUME_ANISO9
    if (linear_volume) volume_stages9(f,saved_min,TRUE);
#endif
    f->gather.count &= ~tween;
    f->point.scale = scale;
    q->style.shade = shade;
    q->style.source = src_blend;
    q->style.destination = dst_blend;
    q->style.fog = old_fog;
    q->fog_table = old_table;
    if (tmu) {
        a->color = color0;
        b->color = color1;
    }
    if (selectors) {
        a->v &= ~RS8_GLIDE_MIP_BITS;
        b->v &= ~RS8_GLIDE_MIP_BITS;
    }
    if (mode) q->style.z = 1;
    q->style.bias = bias;
    q->style.dither = dither;
    if (!sent) return FALSE;
#else
    if (!send8(f, op)) return FALSE;
#endif
    if (indices) f->indexed += n;
#ifdef RS_XPDM_GPU
    dirty_targets9(f);
#endif
    f->dirty = TRUE;
    return TRUE;
}

#ifdef RS_XPDM_DDI8
#ifdef RS_XPDM_VS
#include "programs8.inc"
#endif
#include "streams8.inc"
#ifdef RS_XPDM_GPU
#include "declarations9.inc"
#include "functions9.inc"
#include "blits9.inc"
#include "autogen9.inc"
#include "states8.inc"
#include "queries9.inc"
#endif
#endif

static BOOL commands(Frame *f, const BYTE *data, DWORD length, const Vertices *vp, DWORD *error)
{
    if (!data || !length || length > DP2_COMMAND_BYTES || f->failed) return FALSE;
    RS8Packet *q = &f->packet;
    DWORD off = 0;
    while (off < length) {
        *error = off;
        if (!allow(off, 4, length)) return FALSE;
        DWORD code = data[off], n = word(data + off + 2);
        off += 4;
        const BYTE *p = data + off;
#ifdef RS_XPDM_GPU
        // DDI negotiation is adapter-wide, but older runtimes can
        // coexist. Switch constant semantics only for a DX9 stream.
        if (!f->split_constants && !f->recording && ((code >= CREATE_DECL9 && code <= SET_FUNC9) ||
            code == SET_STREAM2 || code == SET_FREQUENCY9 || code == SET_TARGET9 || code == SET_DEPTH9 ||
            code == CONSTANTS_VSI || code == CONSTANTS_VSB ||
            code == CONSTANTS_PSI || code == CONSTANTS_PSB)) {
            vertex_copy8(f->global_ps, f->pixel.constants, sizeof f->pixel.constants);
            f->split_constants = TRUE;
        }
        if (code == 39) { // D3DHAL_DP2STATESET
            if (!n || !allow(off, n * 12, length)) return FALSE;
            for (unsigned i = 0; i < n; ++i, p += 12)
                if (!block_operation8(f, wide(p), wide(p + 4))) return FALSE;
            off += n * 12;
            continue;
        }
        if (code == SET_SCISSOR) {
            if (!n || !allow(off, n * 16, length)) return FALSE;
            for (unsigned i = 0; i < n; ++i, off += 16)
                if (!scissor8(f, data + off)) return FALSE;
            continue;
        }
        if (f->recording) {
            switch (code) {
            case SET_VERTEX_SHADER:
            case SET_DECL9:
            case SET_FUNC9:
            case SET_PIXEL_SHADER: {
                if (!n || !allow(off, n * 4, length)) return FALSE;
                unsigned kind = code == SET_VERTEX_SHADER ? BLOCK_VERTEX : code == SET_DECL9 ? BLOCK_DECL :
                                code == SET_FUNC9 ? BLOCK_FUNCTION : BLOCK_PIXEL;
                for (unsigned i = 0; i < n; ++i, p += 4)
                    if (!remember8(f, kind, 0, p, 4)) return FALSE;
                off += n * 4;
                continue;
            }
            case SET_FREQUENCY9:
            case CONSTANTS_VS: case CONSTANTS_VSI: case CONSTANTS_VSB:
            case CONSTANTS_PS: case CONSTANTS_PSI: case CONSTANTS_PSB:
            case 8: case 25: case 28: case 29: case 32: case 33: case 34: case 35: case 36: case 44:
                break; // The ordinary parsers below also validate recorded state.
            default: return FALSE; // Never draw, change targets or own resources here.
            }
        }
#endif
        switch (code) {
#ifdef RS_XPDM_DDI8
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_PALETTE9
        case 30: // D3DDP2OP_SETPALETTE
            if (!f->indexed_textures || !n || !allow(off, n * 12, length)) return FALSE;
            for (unsigned i = 0; i < n; ++i, off += 12)
                if (!set_palette9(f, data + off)) return FALSE;
            break;
        case 31: { // D3DDP2OP_UPDATEPALETTE
            DWORD bytes;
            if (!f->indexed_textures || !update_palette9(f, p, length - off, &bytes)) return FALSE;
            off += bytes;
            break;
        }
#endif
        case 89: // D3DNTHAL_DP2GENERATEMIPSUBLEVELS
            if (!n || !allow(off, n * 8, length) || !autogen9(f, data + off, n)) return FALSE;
            off += n * 8;
            break;
        case 38: // D3DNTHAL_DP2TEXBLT
            if (!n || !allow(off, n * 36, length)) return FALSE;
            for (DWORD i = 0; i < n; ++i, off += 36)
                if (!texblt9(f, data + off)) return FALSE;
            break;
        case 63: // D3DNTHAL_DP2VOLUMEBLT
            if (!f->volume || !n || !allow(off, n * 48, length)) return FALSE;
            for (DWORD i = 0; i < n; ++i, off += 48)
                if (!volumeblt9(f, data + off)) return FALSE;
            break;
        case BLT9: case FILL9: case SURFACE_BLT9: {
            unsigned size = code == FILL9 ? 24 : 52;
            if (!n || !allow(off, n * size, length)) return FALSE;
            for (DWORD i = 0; i < n; ++i, off += size)
                if (!blit9(f, code, data + off)) return FALSE;
            break;
        }
        case SET_TARGET9: case SET_DEPTH9: {
            unsigned size = code == SET_TARGET9 ? 8 : 4;
            if (!n || !allow(off, n * size, length)) return FALSE;
            for (DWORD i = 0; i < n; ++i, p += size)
                if (!target9(f, code, size == 8 ? wide(p) : 0, wide(p + size - 4))) return FALSE;
            off += n * size;
            break;
        }
        case CREATE_DECL9: case DELETE_DECL9: case SET_DECL9:
            if (!declaration9(f, code, n, data, &off, length)) return FALSE;
            break;
        case CREATE_FUNC9: case DELETE_FUNC9: case SET_FUNC9:
            if (!function9(f, code, n, data, &off, length)) return FALSE;
            break;
        case CREATE_QUERY9: case DELETE_QUERY9: case ISSUE_QUERY9:
            if (!query9(f, code, n, data, &off, length)) return FALSE;
            break;
#endif
#ifdef RS_XPDM_VS
#ifdef RS_XPDM_PS
        case CREATE_PS:
        case DELETE_PS:
#ifdef RS_XPDM_GPU
        case CONSTANTS_PSI: case CONSTANTS_PSB:
#endif
        case CONSTANTS_PS:
            if (!pixel_state8(f, code, n, data, &off, length)) return FALSE;
            break;
#endif
        case CREATE_VS:
        case DELETE_VS:
#ifdef RS_XPDM_GPU
        case CONSTANTS_VSI: case CONSTANTS_VSB:
#endif
        case CONSTANTS_VS:
            if (!program_state8(f, code, n, data, &off, length)) return FALSE;
            break;
#endif
        case SET_VERTEX_SHADER:
        case SET_STREAM:
#ifdef RS_XPDM_GPU
        case SET_STREAM2: case SET_FREQUENCY9:
#endif
        case SET_USER_STREAM:
        case SET_INDICES:
        case DRAW_PRIMITIVE:
        case DRAW_INDEXED:
        case SET_PIXEL_SHADER:
        case CLIPPED_FAN:
        case DRAW_PRIMITIVE_BYTES:
        case DRAW_INDEXED_BYTES:
            if (!streams8(f, vp, code, n, data, &off, length)) return FALSE;
            break;
#endif
        case 8:
        case 25:
            if (!allow(off, n * 8, length)) return FALSE;
            for (unsigned i = 0; i < n; ++i, p += 8) {
                if (code == 8 ? !state8(f, wide(p), wide(p + 4)) : !stage8(f, p)) return FALSE;
            }
            off += n * 8;
            break;
#ifdef RS_XPDM_TL
        case 28:
        case 32:
        case 33:
        case 34:
        case 35:
        case 36:
            if (!vertex_command8(f, code, n, data, length, &off)) return FALSE;
            break;
#else
        case 28: // Viewports precede transformed, already clipped coordinates.
            if (!allow(off, n * 16, length)) return FALSE;
            off += n * 16;
            break;
        case 32:
#endif
        case 29: // D3DNTHAL_DP2WINFO. Software VP keeps the projection
                 // matrix in the runtime but still sends the W range.
        case 40:
            if (!allow(off, n * 8, length)) return FALSE;
#ifdef RS_XPDM_GPU
            if (code == 29 && n && f->table_fog) {
                const BYTE *w = p + 8 * (n - 1);
                DWORD near_w = wide(w), far_w = wide(w + 4);
                // A constant W (normally 1,1) selects viewport Z.
                BOOL varies = near_w != far_w && ((near_w | far_w) & 0x7fffffffu);
                if (!scalar_state8(f, &f->w_fog, varies)) return FALSE;
            }
#endif
            off += n * 8;
            break;
#ifdef RS_XPDM_GPU
        case 44: // D3DNTHAL_DP2SETCLIPPLANE: index followed by four floats
            // Older hosts can still receive software VP initialization
            // with no clip planes enabled. Keep the kernel FPU-free.
            if ((!f->user_clip && f->clip_mask) || !n || !allow(off, n * 20, length)) return FALSE;
            for (unsigned i = 0; i < n; ++i) {
                DWORD j = wide(p + 20 * i);
                if (j >= (f->user_clip ? RS8_USER_PLANES : 32)) return FALSE;
                if (!f->user_clip) continue;
                const BYTE *eq = p + 20 * i + 4;
                if (f->recording) {
                    if (!block_field8(f, f->planes.equation[j], eq, 16)) return FALSE;
                } else vertex_copy8(f->planes.equation[j], eq, 16);
            }
            off += n * 20;
            break;
#endif
        case 41:
            if (n != 1 || !allow(off, 8, length)) return FALSE;
#ifdef RS_XPDM_GPU
            if (!resolve_target9(f)) return FALSE;
            if (!select_target8(f, wide(p), wide(p + 4))) return FALSE;
#else
            if (!f->handle || wide(p) != f->handle || wide(p + 4) != f->zHandle ||
                !!f->target.depth != !!f->zHandle) return FALSE;
#endif
            off += 8;
            break;
        case 42: // D3DHAL_DP2CLEAR, one or more clipped rectangles.
            if (!allow(off, 16 + n * 16, length)) return FALSE;
#ifdef RS_XPDM_GPU
            if (!resolve_target9(f)) return FALSE;
#endif
#ifdef RS_XPDM_GLIDE_8888
            if (f->glide_aux) {
                if (!glide_aux9(f, p, n)) return FALSE;
                off += 16 + n * 16;
                break;
            }
#endif
            q->clear = wide(p);
            q->background = wide(p + 4);
            q->clear_z = wide(p + 8);
            unsigned clear_op = RS8_CLEAR;
#ifdef RS_XPDM_GPU
            clear_op |= sample_flags8(f, TRUE);
            if (alpha_target8(f) && (!f->fp_target || (q->clear & 1))) clear_op |= RS8_ARGB;
            if ((f->extra_bound || f->fp_bound) && (q->clear & 1)) {
                if (f->extra_bound) clear_op |= RS8_MRT;
                if (f->fp_bound) clear_op |= RS8_FLOAT_TARGETS;
                q->clear_targets = address8(&f->targets);
            }
            if (write_srgb8(f, f->extra_bound) && (q->clear & 1)) clear_op |= RS8_SRGB_WRITE;
            if ((q->clear & 4) && !stencil_bits8(f->packed_depth)) return FALSE;
            if (f->packed_depth) {
                clear_op |= depth_op8(f->packed_depth);
                // Initialise the padding with Z. A new MSAA layout requires
                // every stored bit of the packed plane to be defined.
                if (f->packed_depth == SURFACE_D24X8 && (q->clear & 2)) q->clear |= 4;
                DWORD mask = stencil_bits8(f->packed_depth);
                q->clear_stencil = mask ? wide(p + 12) & mask : 0;
            }
#ifdef RS_XPDM_GLIDE_8888
            if (f->glide_rgba) {
                if (f->fp_target || f->sampling.type || f->extra_bound || f->fp_bound || f->target.rgb565)
                    return FALSE;
                q->clear = rs8_glide_clear(q->clear, f->color_write, f->stencil_state.write_mask);
                if (!q->clear) return FALSE;
            }
#endif
#endif
            p += 16;
            for (DWORD i = 0; i < (n ? n : 1); ++i) {
                q->left = n ? wide(p + 16 * i) : 0;
                q->top = n ? wide(p + 16 * i + 4) : 0;
                q->right = n ? wide(p + 16 * i + 8) : q->width;
                q->bottom = n ? wide(p + 16 * i + 12) : q->height;
#ifdef RS_XPDM_GPU
                if (f->scissor) {
                    if (q->left > q->right || q->top > q->bottom ||
                        q->right > q->width || q->bottom > q->height) return FALSE;
                    if (!intersect8(q, &f->rect)) continue;
                }
                if (!prepare_target8(f, TRUE)) return FALSE;
#endif
                if (!send8(f, clear_op)) return FALSE;
#ifdef RS_XPDM_GPU
                dirty_targets9(f);
#endif
                f->dirty = TRUE;
            }
            off += 16 + n * 16;
            break;
#ifdef RS_XPDM_GPU
        case 15: // LINELIST and LINESTRIP have one WORD start.
        case 16:
            if (!n || !allow(off, 2, length) ||
                !submit8(f, vp, n, code == 15 ? RS8_LINES : RS8_LINE_STRIP, word(p), 0, 0)) return FALSE;
            off += 2;
            break;
        case 2: // INDEXEDLINELIST has no base vertex.
        case 17:
        case 27: {
            DWORD prefix = code == 2 ? 0 : 2;
            DWORD len = prefix + (code == 17 ? (n + 1) * 2 : n * 4);
            if (!n || !allow(off, len, length) ||
                !submit8(f, vp, n, code == 17 ? RS8_LINE_STRIP : RS8_LINES,
                         prefix ? word(p) : 0, address8(p) + prefix, code == 17 ? 2 : 4)) return FALSE;
            off += len;
            break;
        }
        case 24: { // LINELIST_IMM is DWORD-aligned and has no edge flags.
            if (!n || !vp || !vp->stride || vp->stride > DP2_STRIDE) return FALSE;
            off += (0u - address8(data + off)) & 3u;
            DWORD bytes = n * 2 * vp->stride;
            if (!allow(off, bytes, length)) return FALSE;
            Vertices immediate = {data + off, bytes, vp->stride, .type = vp->type};
            if (!submit8(f, &immediate, n, RS8_LINES, 0, 0, 0)) return FALSE;
            off += bytes;
            break;
        }
        case 1: // D3DHAL_DP2POINTS: n runs of (count, first vertex)
            if (!n || !allow(off, 4 * n, length)) return FALSE;
            for (unsigned i = 0; i < n; ++i, p += 4)
                if (!word(p) || !submit8(f, vp, word(p), RS8_POINTS, word(p + 2), 0, 0)) return FALSE;
            off += 4 * n;
            break;
#endif
        case 23: { // TRIANGLEFAN_IMM. Perimeter flags precede aligned vertices.
            if (!allow(off, 4, length) || !vp->stride || vp->stride > DP2_STRIDE) return FALSE;
            off += 4;
            off += (0u - address8(data + off)) & 3u;
            DWORD bytes = (n + 2) * vp->stride;
            if (!allow(off, bytes, length)) return FALSE;
            Vertices immediate = {data + off, bytes, vp->stride, .type = vp->type};
            BOOL edges = f->fill == 2;
            if (!submit8(f, &immediate, n, edges ? RS8_WIRE_FAN : RS8_FAN,
                         0, 0, edges ? wide(p) : 0)) return FALSE;
            off += bytes;
            break;
        }
        case 18:
        case 19:
        case 21:
            if (!allow(off, 2, length) ||
                !submit8(f, vp, n, code == 18 ? RS8_SINGLE : code == 19 ? RS8_STRIP : RS8_FAN,
                         word(p), 0, 0)) return FALSE;
            off += 2;
            break;
        case 3:
        case 20:
        case 22:
        case 26: {
            DWORD step = code == 3 ? 8 : code == 26 ? 6 : 2;
            DWORD len = step * n + (code == 3 ? 0 : code == 26 ? 2 : 6);
            if (!allow(off, len, length) ||
                !submit8(f, vp, n, code == 20 ? RS8_STRIP : code == 22 ? RS8_FAN : RS8_SINGLE,
                         code == 3 ? 0 : word(p), address8(p) + (code == 3 ? 0 : 2), step)) return FALSE;
            off += len;
            break;
        }
        default: return FALSE;
        }
    }
    *error = 0;
    return TRUE;
}
