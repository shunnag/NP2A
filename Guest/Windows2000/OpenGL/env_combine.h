// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Translation for MesaFX 6.2 with the Glide 3 COMBINE extension.
// The hardware selection pass and the state upload must agree. In
// particular, never send uninitialized input modes to a Glide DLL.
// See ARB_texture_env_combine, equation and operand tables.
#pragma once

typedef struct {
    unsigned a, ma, b, mb, c, ci, d, di, shift, invert;
} RSEnv;

static inline int rs_env_source(GLenum source, GLenum operand, int iterated, unsigned *id)
{
    int scalar = operand == GL_SRC_ALPHA || operand == GL_ONE_MINUS_SRC_ALPHA;
    if (!scalar && operand != GL_SRC_COLOR && operand != GL_ONE_MINUS_SRC_COLOR) return 0;
    switch (source) {
    case GL_TEXTURE:
        *id = scalar ? GR_CMBX_LOCAL_TEXTURE_ALPHA : GR_CMBX_LOCAL_TEXTURE_RGB;
        break;
    case GL_CONSTANT_ARB:
        *id = scalar ? GR_CMBX_TMU_CALPHA : GR_CMBX_TMU_CCOLOR;
        break;
    case GL_PREVIOUS_ARB:
        if (!iterated) {
            *id = scalar ? GR_CMBX_OTHER_TEXTURE_ALPHA : GR_CMBX_OTHER_TEXTURE_RGB;
            break;
        }
        // On the first enabled unit PREVIOUS means PRIMARY_COLOR.
        /* fall through */
    case GL_PRIMARY_COLOR_ARB:
        *id = scalar ? GR_CMBX_ITALPHA : GR_CMBX_ITRGB;
        break;
    default:
        return 0;
    }
    return 1;
}

static inline int rs_env_channel(RSEnv *out, GLenum op, const GLenum src[3],
                                 const GLenum operand[3], unsigned shift, int iterated)
{
    unsigned args = op == GL_REPLACE ? 1 : op == GL_INTERPOLATE_ARB ? 3 : 2;
    unsigned v[3] = {0}, inverse[3] = {0};
    if (shift > 2) return 0;
    for (unsigned n = 0; n < args; ++n) {
        if (!rs_env_source(src[n], operand[n], iterated, v+n)) return 0;
        inverse[n] = operand[n] == GL_ONE_MINUS_SRC_ALPHA || operand[n] == GL_ONE_MINUS_SRC_COLOR;
    }
    RSEnv r = {.a=v[0], .ma=inverse[0] ? GR_FUNC_MODE_ONE_MINUS_X : GR_FUNC_MODE_X,
               .ci=1, .shift=shift};
    switch (op) {
    case GL_REPLACE:
        break;
    case GL_MODULATE:
        r.c = v[1];
        r.ci = inverse[1];
        break;
    case GL_ADD:
    case GL_ADD_SIGNED_ARB:
        r.b = v[1];
        r.mb = inverse[1] ? GR_FUNC_MODE_ONE_MINUS_X : GR_FUNC_MODE_X;
        if (op == GL_ADD_SIGNED_ARB) {
            // Bias only one input and keep the sum signed until after scaling.
            if (!inverse[0]) r.ma = GR_FUNC_MODE_X_MINUS_HALF;
            else if (!inverse[1]) r.mb = GR_FUNC_MODE_X_MINUS_HALF;
            else return 0;
        }
        break;
    case GL_SUBTRACT_ARB:
        r.b = v[1];
        r.mb = GR_FUNC_MODE_NEGATIVE_X;
        if (inverse[1]) {
            if (inverse[0]) {
                // (1-a) - (1-b) = b-a
                r.ma = GR_FUNC_MODE_NEGATIVE_X;
                r.mb = GR_FUNC_MODE_X;
            } else {
                // a - (1-b) = 1 - ((1-a) + (1-b)). The final
                // inversion follows the shift and cannot precede it.
                if (shift) return 0;
                r.ma = r.mb = GR_FUNC_MODE_ONE_MINUS_X;
                r.invert = 1;
            }
        }
        break;
    case GL_INTERPOLATE_ARB:
        // (a-b)*c + b. B on the addend selects the unmodified
        // second input. Exchange endpoints and complement C when
        // only the second endpoint needs inversion.
        r.b = v[1];
        r.mb = GR_FUNC_MODE_NEGATIVE_X;
        r.c = v[2];
        r.ci = inverse[2];
        r.d = GR_CMBX_B;
        if (inverse[1]) {
            r.ma = GR_FUNC_MODE_X;
            if (inverse[0]) {
                if (shift) return 0;
                r.invert = 1;
            } else {
                r.a = v[1];
                r.ma = GR_FUNC_MODE_ONE_MINUS_X;
                r.b = v[0];
                r.ci ^= 1;
            }
        }
        break;
    default:
        return 0;
    }
    *out = r;
    return 1;
}

static inline int rs_env_pair(const struct gl_tex_env_combine_state *s, int iterated,
                              RSEnv *rgb, RSEnv *alpha)
{
    return rs_env_channel(rgb, s->ModeRGB, s->SourceRGB, s->OperandRGB, s->ScaleShiftRGB, iterated) &&
           rs_env_channel(alpha, s->ModeA, s->SourceA, s->OperandA, s->ScaleShiftA, iterated);
}

// Retain Mesa's span path for an equation a single H5 stage cannot express.
static inline int rs_env_supported(const struct gl_texture_unit *u)
{
    RSEnv rgb, alpha;
    return !u->_ReallyEnabled || u->EnvMode != GL_COMBINE_ARB || rs_env_pair(&u->Combine, 1, &rgb, &alpha);
}
