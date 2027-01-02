/* Translate the public Glide state setters without forcing a device
 * round trip on each redundant state change.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "fog.h"

static void set_state(unsigned *p, unsigned value)
{
    if (*p != value) {
        invalidate();
        *p = value;
    }
}

// The API clip window follows the drawing origin. Keep the stored
// rectangle in top-down surface coordinates for draws, clears and LFB.
static void flip_clip_y(unsigned height, unsigned *top, unsigned *bottom)
{
    unsigned y = height - *bottom;
    *bottom = height - *top;
    *top = y;
}

void WINAPI grSstOrigin(unsigned origin)
{
    GLIDE_EVENT("origin %u", origin);
    State *s = &g.state;
    if (origin > 1 || origin == s->origin) return;
    invalidate();
    flip_clip_y(s->height, &s->top, &s->bottom);
    s->origin = origin;
}

void WINAPI grCullMode(unsigned mode) { set_state(&g.state.cull, mode); }

void WINAPI grHints(unsigned type, unsigned mask)
{
    if (type == 0) set_state(&g.state.hints, mask & (2 | 8 | 16));
#ifndef RS_GLIDE3
    else if (type == 2) {
        // GR_HINT_FPUPRECISION affects the calling thread, not the
        // saved graphics state. The 3dfx double mode also masks all
        // exceptions. Both modes retain the caller's rounding mode.
        WORD cw;
        __asm__ volatile ("fnclex\n\tfnstcw %0" : "=m"(cw) : : "memory");
        cw = (cw & ~0x0300u) | (mask ? 0x023f : 0);
        __asm__ volatile ("fldcw %0" : : "m"(cw) : "memory");
    }
#endif
}

void WINAPI grFogMode(unsigned mode)
{
    unsigned kind = mode & 255;
#ifdef RS_GLIDE3
    if (kind > 4) return;
    if (g.state.eye_start != g.state.eye_end) {
        invalidate();
        g.state.eye_start = g.state.eye_end = 0;
    }
    kind = kind == 1 ? 4 : kind == 4 ? 1 : kind;
#else
    kind &= 3;
#endif
    set_state(&g.state.fog, kind ? kind | (mode & (RS8_GLIDE_MULT2 | RS8_GLIDE_ADD2)) : 0);
}

void WINAPI grFogColorValue(DWORD color)
{
    set_state(&g.state.fog_color, pack_color(g.state.order, color) & 0xffffff);
}

void WINAPI grFogTable(const BYTE *entries)
{
    if (!entries) return;
    invalidate();
#ifdef RS_GLIDE3
    g.state.eye_start = g.state.eye_end = 0;
#endif
    memcpy(g.state.fog_table, entries, sizeof g.state.fog_table);
}

float WINAPI guFogTableIndexToW(int index) { return fog_w(index); }

void WINAPI guFogGenerateLinear(BYTE *entries, float start, float stop)
{
    fog_linear(entries, start, stop);
}

void WINAPI guFogGenerateExp(BYTE *entries, float density)
{
    fog_exp(entries, density, 0);
}

void WINAPI guFogGenerateExp2(BYTE *entries, float density)
{
    fog_exp(entries, density, 1);
}

void WINAPI grClipWindow(unsigned left, unsigned top, unsigned right, unsigned bottom)
{
    GLIDE_EVENT("clip %u %u %u %u", left, top, right, bottom);
    State *s = &g.state;
    if (left > s->width) left = s->width;
    if (right > s->width) right = s->width;
    if (top > s->height) top = s->height;
    if (bottom > s->height) bottom = s->height;
    if (s->origin) flip_clip_y(s->height, &top, &bottom);
    set_state(&s->left, left);
    set_state(&s->right, right);
    set_state(&s->top, top);
    set_state(&s->bottom, bottom);
}

void WINAPI grDepthBufferMode(unsigned mode)
{
    GLIDE_EVENT("z mode %u", mode);
    if (mode <= 4) set_state(&g.state.depth, mode);
}

void WINAPI grDepthBufferFunction(unsigned mode)
{
    GLIDE_EVENT("z func %u", mode);
    if (mode <= 7) set_state(&g.state.compare, mode);
}

void WINAPI grDepthMask(BOOL enabled)
{
    GLIDE_EVENT("z write %d", enabled);
    set_state(&g.state.write_z, !!enabled);
}

void WINAPI grColorMask(BOOL rgb, BOOL alpha)
{
#ifdef RS_GLIDE3
    if (g.rgba) {
        set_state(&g.state.mask, (rgb ? 7u : 0u) | (alpha ? 8u : 0u));
        return;
    }
#endif
    set_state(&g.state.mask, !!rgb);
    if (g.glide_alpha && !g.state.depth)
        set_state(&g.state.aux_alpha, (g.state.aux_alpha & 3) | (alpha ? 4 : 0));
}

#ifdef RS_GLIDE3
void WINAPI grColorMaskExt(BOOL red, BOOL green, BOOL blue, BOOL alpha)
{
    if (g.rgba) set_state(&g.state.mask, !!red | (!!green << 1) | (!!blue << 2) | (!!alpha << 3));
}
#endif

void WINAPI grAlphaTestFunction(unsigned mode)
{
    GLIDE_EVENT("alpha func %u", mode);
    if (mode <= 7) set_state(&g.state.test, mode);
}

void WINAPI grAlphaTestReferenceValue(BYTE value)
{
    GLIDE_EVENT("alpha ref %u", value);
    set_state(&g.state.reference, value);
}

#ifdef RS_GLIDE3
void WINAPI grTBufferWriteMaskExt(unsigned mask)
{
    // H5 ignores the mask below four samples, even when it is zero.
    if (g.samples >= 4) set_state(&g.state.tbuffer, mask & 15u);
}

void WINAPI grStencilFuncExt(unsigned func, BYTE ref, BYTE mask)
{
    if (!g.wide_pixel || !g.pp.EnableAutoDepthStencil || func > 7) return;
    set_state(&g.state.pixel.func, func);
    set_state(&g.state.pixel.ref, ref);
    set_state(&g.state.pixel.read, mask);
}

void WINAPI grStencilMaskExt(BYTE mask)
{
    if (g.wide_pixel && g.pp.EnableAutoDepthStencil) set_state(&g.state.pixel.write, mask);
}

void WINAPI grStencilOpExt(unsigned fail, unsigned zfail, unsigned pass)
{
    if (!g.wide_pixel || !g.pp.EnableAutoDepthStencil || (fail | zfail | pass) > 7) return;
    set_state(&g.state.pixel.fail, fail);
    set_state(&g.state.pixel.zfail, zfail);
    set_state(&g.state.pixel.pass, pass);
}

static BOOL alpha_factor3(unsigned f)
{
    return f <= 7 && f != 2 && f != 6;
}

static void blend3(unsigned src, unsigned dst, unsigned rgb_op, unsigned asrc, unsigned adst, unsigned alpha_op)
{
    if (rgb_op > 2 || alpha_op > 2) return;
    if (!g.wide_pixel && (!nd2_lfb_rgb_factor(src) || !nd2_lfb_rgb_factor(dst))) return;
    if (g.wide_pixel) {
        set_state(&g.state.pixel.src, alpha_factor3(asrc) ? asrc : 4);
        set_state(&g.state.pixel.dst, alpha_factor3(adst) ? adst : 0);
    } else if (g.argb1555 || g.glide_alpha) {
        // H5 only defines ONE and ZERO on the narrow alpha channel.
        set_state(&g.state.aux_alpha, (g.state.aux_alpha & 4) | (asrc == 0) | ((adst == 4) << 1));
    }
    set_state(&g.state.pixel.rgb_op, rgb_op);
    set_state(&g.state.pixel.alpha_op, alpha_op);
    set_state(&g.state.src, src);
    set_state(&g.state.dst, dst);
}
#endif

void WINAPI grAlphaBlendFunction(unsigned src, unsigned dest, unsigned asrc, unsigned adest)
{
    GLIDE_EVENT("blend %u %u %u %u", src, dest, asrc, adest);
#ifdef RS_GLIDE3
    if (g.wide_pixel || g.narrow_eq) {
        blend3(src, dest, 0, asrc, adest, 0);
        return;
    }
#endif
    // CVG accepts only ZERO and ONE on the two alpha multipliers.
    // Its defaults for unsupported selectors are ONE and ZERO.
    BOOL alpha = g.glide_alpha;
#ifdef RS_GLIDE3
    alpha |= g.argb1555;
#endif
    if (alpha)
        set_state(&g.state.aux_alpha, (g.state.aux_alpha & 4) | (asrc == 0) | ((adest == 4) << 1));
    set_state(&g.state.src, src);
    set_state(&g.state.dst, dest);
}

#ifdef RS_GLIDE3
void WINAPI grAlphaBlendFunctionExt(unsigned src, unsigned dst, unsigned rgb_op,
                                    unsigned asrc, unsigned adst, unsigned alpha_op)
{
    if (g.wide_pixel || g.narrow_eq) blend3(src, dst, rgb_op, asrc, adst, alpha_op);
    else if (!rgb_op && !alpha_op) grAlphaBlendFunction(src, dst, asrc, adst);
}
#endif

void WINAPI grConstantColorValue(DWORD value) { set_state(&g.state.constant, pack_color(g.state.order, value)); }
void WINAPI grChromakeyValue(DWORD key) { set_state(&g.state.key, pack_color(g.state.order, key) & 0xffffff); }
void WINAPI grChromakeyMode(unsigned mode)
{
    set_state(&g.state.chroma, (g.state.chroma & ~KEY_ON) | (mode ? KEY_ON : 0));
}

static void set_combine(Combine *slot, unsigned op, unsigned f, unsigned a, unsigned b, BOOL inv)
{
    if (slot->op == op && slot->factor == f && slot->local == a && slot->other == b && slot->invert == !!inv)
        return;
    invalidate();
    *slot = (Combine){op, f, a, b, !!inv};
}

void WINAPI grColorCombine(unsigned op, unsigned f, unsigned a, unsigned b, BOOL inv)
{
    GLIDE_EVENT("rgb %u %u %u %u %d", op, f, a, b, inv);
#ifdef RS_GLIDE3
    set_state(&g.state.h5.channel[2][0], 0);
#endif
    set_combine(&g.state.rgb, op, f, a, b, inv);
}

void WINAPI grAlphaControlsITRGBLighting(BOOL enable)
{
    set_state(&g.state.texture_lighting, !!enable);
}

void WINAPI grAlphaCombine(unsigned op, unsigned f, unsigned a, unsigned b, BOOL inv)
{
    GLIDE_EVENT("alpha %u %u %u %u %d", op, f, a, b, inv);
#ifdef RS_GLIDE3
    set_state(&g.state.h5.channel[2][1], 0);
#endif
    set_combine(&g.state.alpha, op, f, a, b, inv);
}

void WINAPI grTexCombine(unsigned unit, unsigned rgb, unsigned rf, unsigned alpha, unsigned af,
                         BOOL invert_rgb, BOOL invert_alpha)
{
    GLIDE_EVENT("tmu %u %u %u %u %u %d %d", unit, rgb, rf, alpha, af, invert_rgb, invert_alpha);
    if (!valid_unit(unit) || rgb > 16 || alpha > 16 || rf > 13 || af > 13) return;
#ifdef RS_GLIDE3
    set_state(&g.state.h5.channel[1-unit][0], 0);
    set_state(&g.state.h5.channel[1-unit][1], 0);
#endif
    TexOp *op = &g.state.op[unit];
    if (op->rgb == rgb && op->rf == rf && op->alpha == alpha && op->af == af &&
        op->inverse_rgb == !!invert_rgb && op->inverse_alpha == !!invert_alpha) return;
    invalidate();
    *op = (TexOp){rgb, rf, alpha, af, !!invert_rgb, !!invert_alpha};
}

void WINAPI grTexClampMode(unsigned unit, unsigned u, unsigned v)
{
    GLIDE_EVENT("clamp %u %u %u", unit, u, v);
    if (!valid_unit(unit)) return;
    set_state(&g.state.sampler[unit].clamp_u, u);
    set_state(&g.state.sampler[unit].clamp_v, v);
}

void WINAPI grTexFilterMode(unsigned unit, unsigned minification, unsigned magnification)
{
    GLIDE_EVENT("filter %u %u %u", unit, minification, magnification);
    if (!valid_unit(unit)) return;
    set_state(&g.state.sampler[unit].min, minification);
    set_state(&g.state.sampler[unit].mag, magnification);
}

void WINAPI grTexMipMapMode(unsigned unit, unsigned mode, BOOL blend)
{
    GLIDE_EVENT("mip %u %u %d", unit, mode, blend);
    if (!valid_unit(unit) || mode > 2) return;
    unsigned *mip = &g.state.sampler[unit].mip;
#ifdef RS_GLIDE3
    if (mode == 2 && !g.allow_mip_dither) mode = 1;
#endif
    unsigned filter = !mode ? MIP_OFF : blend ? MIP_BLEND : mode == 2 ? MIP_DITHER : MIP_POINT;
    set_state(mip, (*mip & ~3u) | filter);
}

void WINAPI grTexDetailControl(unsigned unit, int bias, BYTE scale, float maximum)
{
    if (!valid_unit(unit)) return;
    unsigned *mip = &g.state.sampler[unit].mip;
    set_state(mip, glide_detail(*mip, bias, scale, maximum));
}

void WINAPI grTexLodBiasValue(unsigned unit, float bias)
{
    if (!valid_unit(unit)) return;
    unsigned *mip = &g.state.sampler[unit].mip;
    set_state(mip, glide_bias(*mip, bias));
    GLIDE_EVENT("lod %u %u", unit, *mip >> 2);
}

static void apply_gamma(void)
{
    gamma_expand(g.current_gamma.red, g.gamma_points[0]);
    gamma_expand(g.current_gamma.green, g.gamma_points[1]);
    gamma_expand(g.current_gamma.blue, g.gamma_points[2]);
    g.gamma_changed = TRUE;
    if (!g.lost) IDirect3DDevice8_SetGammaRamp(g.dev, 0, &g.current_gamma);
}

#ifdef RS_GLIDE3
void WINAPI guGammaCorrectionRGB(float red, float green, float blue)
{
    if (!g.gamma_supported || !gamma_valid(red) || !gamma_valid(green) || !gamma_valid(blue)) return;
    gamma_curve(g.gamma_points[0], red);
    gamma_curve(g.gamma_points[1], green);
    gamma_curve(g.gamma_points[2], blue);
    apply_gamma();
}

// Read the current DAC control points, including the ramp inherited
// when the context opened. A caller may also have changed it via GDI.
static void read_gamma_points(void)
{
    D3DGAMMARAMP table = g.gamma_changed ? g.current_gamma : g.original_gamma;
    IDirect3DDevice8_GetGammaRamp(g.dev, &table);
    for (unsigned i = 0; i < GAMMA_ENTRIES; ++i) {
        g.gamma_points[0][i] = table.red[8*i] >> 8;
        g.gamma_points[1][i] = table.green[8*i] >> 8;
        g.gamma_points[2][i] = table.blue[8*i] >> 8;
    }
}

void WINAPI grGetGammaTableExt(unsigned count, unsigned *red, unsigned *green, unsigned *blue)
{
    if (!g.gamma_supported || g.lost || !count || !red || !green || !blue) return;
    if (count > GAMMA_ENTRIES) count = GAMMA_ENTRIES;
    read_gamma_points();
    for (unsigned i = 0; i < count; ++i) {
        red[i] = g.gamma_points[0][i];
        green[i] = g.gamma_points[1][i];
        blue[i] = g.gamma_points[2][i];
    }
}

void WINAPI grLoadGammaTable(unsigned count, const unsigned *red, const unsigned *green, const unsigned *blue)
{
    if (!g.gamma_supported || !count || !red || !green || !blue) return;
    if (count > GAMMA_ENTRIES) count = GAMMA_ENTRIES;
    if (count < GAMMA_ENTRIES && !g.lost) read_gamma_points();
    for (unsigned i = 0; i < count; ++i) {
        g.gamma_points[0][i] = (uint8_t)red[i];
        g.gamma_points[1][i] = (uint8_t)green[i];
        g.gamma_points[2][i] = (uint8_t)blue[i];
    }
    apply_gamma();
}
#else
void WINAPI grGammaCorrectionValue(float gamma)
{
    if (!g.gamma_supported || !gamma_valid(gamma)) return;
    gamma_curve(g.gamma_points[0], gamma);
    for (unsigned c = 1; c < 3; ++c)
        memcpy(g.gamma_points[c], g.gamma_points[0], GAMMA_ENTRIES);
    apply_gamma();
}
#endif

void WINAPI grDitherMode(unsigned mode)
{
    if (mode <= 2) set_state(&g.state.dither, mode);
}

#ifdef RS_GLIDE3
void WINAPI grDepthBiasLevel(int bias)
{
    if (g.wide_pixel) bias = (int)(((unsigned)bias & 0xffffff) ^ 0x800000) - 0x800000;
    else bias = (short)bias;
#else
void WINAPI grDepthBiasLevel(short bias)
{
#endif
    if (g.glide_depth && g.state.depth && g.state.bias != bias) invalidate();
    g.state.bias = bias;
}

void WINAPI grDisableAllEffects(void)
{
    grAlphaBlendFunction(4, 0, 4, 0);
    grAlphaTestFunction(7);
    grChromakeyMode(0);
    grDepthBiasLevel(0);
    grDepthBufferMode(0);
    grFogMode(0);
}

#ifndef RS_GLIDE3
void WINAPI grGlideGetVersion(char *text)
{
#ifdef RS_GLIDE21
    if (text) lstrcpyA(text, "2.1 (NP2A-RS Glide)");
#else
    if (text) lstrcpyA(text, "2.60 (NP2A-RS Glide compatibility)");
#endif
}
#endif
