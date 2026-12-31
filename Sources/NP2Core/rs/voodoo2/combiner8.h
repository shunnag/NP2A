// Fixed-function texture math shared by CPU replay, Metal compute and
// Metal rasterization. Each stage reads the previous CURRENT unchanged
// when evaluating RGB and alpha. Clamp after combining the two results.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_COMBINE_CODE
#define RS8_COMBINE_CODE(...) __VA_ARGS__
#define TEX_STAGE RS8Stage
#define TEX_LOCAL
#define TEX_RGBA rs8_rgba
#define TEX_SPLAT(x) ((RS8Color)(x))
#define TEX_SATURATE rs8_normalize
#define TEX_NO_FMA _Pragma("clang fp contract(off)")
#else
#define TEX_STAGE Stage
#define TEX_LOCAL thread
#define TEX_RGBA rgba
#define TEX_SPLAT(x) float4(x)
#define TEX_SATURATE saturate
#define TEX_NO_FMA
#endif
RS8_COMBINE_CODE(
// At five-bit texture precision compare the filtered alpha directly
// with the normalized reference. Use the same scale as unpacked ARGB,
// so that all 256 byte values still pass EQUAL against themselves.
static inline unsigned rs8_alpha_test(unsigned op, float alpha, unsigned ref, unsigned five_bits)
{
    TEX_NO_FMA
    if (five_bits) {
        float limit = (float)ref * (1.f / 255.f);
        return (op - 1u) & (alpha < limit ? 1u : alpha == limit ? 2u : 4u);
    }
    unsigned a = (unsigned)(alpha * 255.f + .5f);
    return (op - 1u) & (a < ref ? 1u : a == ref ? 2u : 4u);
}

static inline RS8Color rs8_arg(unsigned arg, RS8Color diffuse, RS8Color current, RS8Color texel,
                               RS8Color factor, RS8Color second, RS8Color temp, RS8Color stageColor)
{
    RS8Color src = (arg & 15) == 6 ? stageColor : (arg & 15) == 5 ? temp :
                   (arg & 15) == 2 ? texel : (arg & 15) == 3 ? factor :
                   (arg & 15) == 4 ? second : (arg & 15) == 1 ? current : diffuse;
    if (arg & 32) src = src.wwww;
    return arg & 16 ? 1.f - src : src;
}

// The weighting alpha is independent of the two selected arguments,
// even if one is complemented or replicated. The premultiplied case
// already has the texture alpha folded into the first colour.
static inline RS8Color rs8_texop(unsigned op, unsigned arg1, unsigned arg2,
                                RS8Color diffuse, RS8Color current, RS8Color texel,
                                RS8Color factor, RS8Color second, RS8Color temp, RS8Color stageColor,
                                float currentAlpha)
{
    TEX_NO_FMA
    RS8Color a = rs8_arg(arg1, diffuse, current, texel, factor, second, temp, stageColor);
    RS8Color b = rs8_arg(arg2, diffuse, current, texel, factor, second, temp, stageColor);
    switch (op) {
    case 2: case 17: return a;
    case 3: return b;
    case 4: return a * b;
    case 5: return 2.f * a * b;
    case 6: return 4.f * a * b;
    case 7: return a + b;
    case 8: return a + b - .5f;
    case 9: return 2.f * (a + b - .5f);
    case 10: return a - b;
    case 11: return a + (1.f - a) * b;
    case 12: return a * diffuse.w + b * (1.f - diffuse.w);
    case 13: return a * texel.w + b * (1.f - texel.w);
    case 14: return a * factor.w + b * (1.f - factor.w);
    case 15: return a + b * (1.f - texel.w);
    case 16: return a * currentAlpha + b * (1.f - currentAlpha);
    case 18: return a + b * a.w;
    case 19: return a * b + a.w;
    case 20: return a + b * (1.f - a.w);
    case 21: return (1.f - a) * b + a.w;
    case 24: {
        // Decode signed RGB. The fixed-function DP2 combiner selects
        // the alpha result independently. Do not dot the alpha inputs.
        RS8Color p = (2.f * a - 1.f) * (2.f * b - 1.f);
        return TEX_SPLAT(p.x + p.y + p.z);
    }
    case 25:
    case 26: {
        RS8Color weight = rs8_arg(arg1 >> 8, diffuse, current, texel, factor, second, temp, stageColor);
        return op == 25 ? weight + a * b : weight * a + (1.f - weight) * b;
    }
    default: return a;
    }
}

// PREMODULATE returns ARG1 in the declaring stage. Only a bound
// texture in the immediately following stage changes its CURRENT
// arguments. Keep the implicit blend weight and both registers intact.
static inline unsigned rs8_premod(TEX_STAGE t)
{
    return (t.color == 17 ? 1u : 0u) | (t.alpha == 17 ? 2u : 0u);
}

// The RGB and alpha operations see the same register pair. RESULTARG
// replaces one whole register only after both components are evaluated.
static inline RS8Color rs8_cascade(TEX_STAGE t, RS8Color factor, RS8Color diffuse, RS8Color current,
                                   RS8Color texel, RS8Color second, TEX_LOCAL RS8Color *temp, unsigned pre)
{
    RS8Color input = current;
    if (pre & 1) input.xyz *= texel.xyz;
    if (pre & 2) input.w *= texel.w;
    RS8Color stageColor = TEX_RGBA((t.color2 >> 16) | (t.alpha2 & 0xffff0000u));
    RS8Color c = rs8_texop(t.color, t.color1, t.color2, diffuse, input, texel, factor, second,
                           *temp, stageColor, current.w);
    c.w = t.alpha <= 1 ? current.w :
          rs8_texop(t.alpha, t.alpha1, t.alpha2, diffuse, input, texel, factor, second,
                    *temp, stageColor, current.w).w;
    c = TEX_SATURATE(c);
    if (!(t.color1 & 0x4000u)) return c;
    *temp = c;
    return current;
}
)
#undef TEX_LOCAL
#undef TEX_RGBA
#undef TEX_NO_FMA
#undef TEX_SATURATE
#undef TEX_SPLAT
#undef TEX_STAGE
#undef RS8_COMBINE_CODE
