// Glide 2 utility passes. One physical TMU can hold both textures.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { MP_ADD, MP_MULTIPLY, MP_DETAIL0, MP_DETAIL1, MP_TRILINEAR0, MP_TRILINEAR1 };

void WINAPI guMPTexCombineFunction(unsigned function)
{
    mp_function = function;
}

void WINAPI guMPTexSource(unsigned slot, unsigned id)
{
    if (slot < 2) mp_image[slot] = id;
    else glide_error("guMPTexSource: invalid virtual unit", FALSE);
}

// Validate BOTH allocations before changing any state or drawing a pixel.
// The public handle records can have been edited since the download.
static BOOL mp_ready(void)
{
    if (mp_function > MP_TRILINEAR1 || (mp_function >= MP_DETAIL0 && !g.glide_tmu)) return FALSE;
    for (unsigned i = 0; i < 2; ++i) {
        unsigned id = mp_image[i];
        const GuMipMap *m = guTexGetMipMapInfo(id);
        Layout layout;
        if (!m || !gu_fits(gu.slot + id, m, &layout) || !valid_unit(m->unit) ||
            g.state.image[m->unit].bases.enabled) return FALSE;
    }
    return TRUE;
}

static void mp_source(unsigned pass)
{
    unsigned id = mp_image[pass], unit = gu.slot[id].unit;
    guTexSource(id);
    unsigned op = 1, factor = 0;
    if (mp_function >= MP_DETAIL0) {
        // With no preceding input, LOCAL - f*LOCAL selects the
        // complement. Reverse the factor on the opposite pass.
        op = 9;
        factor = mp_function < MP_TRILINEAR0 ? 4 : 5;
        if ((mp_function ^ pass) & 1) factor |= 8;
    }
    if (unit) grTexCombine(0, 3, 8, 3, 8, FALSE, FALSE);
    grTexCombine(unit, op, factor, op, factor, FALSE, FALSE);
}

// Strip the local RGB/alpha addition and subtraction so that a bias
// already present in the destination is not accumulated a second time.
static void mp_scale(const Combine *c)
{
    unsigned op = c->op >= 3 && c->op <= 8 ? 3 : 0;
    grColorCombine(op, c->factor, c->local, c->other, c->invert);
}

void WINAPI guMPDrawTriangle(const Vertex2 *a, const Vertex2 *b, const Vertex2 *c)
{
    if (!a || !b || !c || !g.dev || g.lost || g.locked || !mp_ready()) {
        glide_error("guMPDrawTriangle: invalid triangle, mode or texture", FALSE);
        return;
    }
    State *s = &g.state;
    if (s->src != 4 || s->dst || s->texture_lighting || s->test != 7 || s->chroma ||
        (use_aux_alpha(s) && (s->aux_alpha & 3))) {
        glide_error("guMPDrawTriangle: incompatible alpha or chroma state", FALSE);
        return;
    }
    if (!flush()) return;
    const State before = *s;
    BOOL multiply = mp_function == MP_MULTIPLY;
    mp_source(0);
    if (multiply) {
        mp_scale(&before.rgb);
        if (before.fog) grFogMode(before.fog | RS8_GLIDE_ADD2);
    }
    grDrawTriangle(a,b,c);
    if (!flush()) goto restore;

    // A depth-writing first pass owns the sample. Further passes can
    // shade it only at the same depth and may not change the depth plane.
    if (before.depth) {
        grDepthMask(FALSE);
        grDepthBufferFunction(2);
    }
    mp_source(1);
    if (multiply) {
        grColorCombine(3,8,0,1,FALSE);
        grFogMode(0);
        grAlphaBlendFunction(2,0,4,0);
    } else {
        mp_scale(&before.rgb);
        if (before.fog) grFogMode(before.fog | RS8_GLIDE_ADD2);
        grAlphaBlendFunction(4,4,4,4);
    }
    grDrawTriangle(a,b,c);
    if (!flush()) goto restore;
    if (multiply && before.fog) {
        // Add the fog colour once, after the destination multiplication.
        grFogMode(before.fog | RS8_GLIDE_MULT2);
        grAlphaBlendFunction(4,4,4,4);
        grDrawTriangle(a,b,c);
        flush();
    }
restore:
    // guTexSource leaves the last handle and its sampler selected.
    // Only the per-pass combine, depth, fog and blend changes are local.
    s->op[0] = before.op[0];
    s->op[1] = before.op[1];
    s->rgb = before.rgb;
    s->fog = before.fog;
    s->compare = before.compare;
    s->write_z = before.write_z;
    s->src = before.src;
    s->dst = before.dst;
    s->aux_alpha = before.aux_alpha;
    g.dirty = TRUE;
    g.combine.inputs = 0;
}
