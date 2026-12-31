/* Packed and compressed texture capabilities and fallback selection in fxdd.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

static GLboolean rs_has_format(GrTextureFormat_t format, FxU32 bytes)
{
    GrTexInfo info;
    info.smallLodLog2 = info.largeLodLog2 = GR_LOD_LOG2_4;
    info.aspectRatioLog2 = GR_ASPECT_LOG2_1x1;
    info.data = NULL;
    info.format = format;
    return grTexTextureMemRequired(GR_MIPMAPLEVELMASK_BOTH, &info) == bytes;
}

static void rs_block_formats(GLcontext *ctx)
{
    fxMesaContext fxMesa = FX_CONTEXT(ctx);
    if (!fxMesa->HaveTexFmt) return;
    if (rs_has_format(GR_TEXFMT_UYVY_422, 32))
        _mesa_enable_extension(ctx, "GL_MESA_ycbcr_texture");
    if (rs_has_format(GR_TEXFMT_ARGB_CMP_FXT1, 16)) {
        _mesa_enable_extension(ctx, "GL_ARB_texture_compression");
        _mesa_enable_extension(ctx, "GL_3DFX_texture_compression_FXT1");
    }
    if (rs_has_format(GR_TEXFMT_ARGB_CMP_DXT1, 16) &&
        rs_has_format(GR_TEXFMT_ARGB_CMP_DXT3, 16) &&
        rs_has_format(GR_TEXFMT_ARGB_CMP_DXT5, 16)) {
        _mesa_enable_extension(ctx, "GL_ARB_texture_compression");
        _mesa_enable_extension(ctx, "GL_EXT_texture_compression_s3tc");
    }
}

static GLboolean rs_need_spans(GLcontext *ctx)
{
    fxMesaContext fxMesa = FX_CONTEXT(ctx);
    GLuint unit;
    for (unit = 0; unit < (fxMesa->haveTwoTMUs ? 2u : 1u); ++unit) {
        const struct gl_texture_unit *u = &ctx->Texture.Unit[unit];
        const struct gl_texture_object *obj = u->_Current;
        GLint level;
        if (!u->_ReallyEnabled || !obj) continue;
        for (level = obj->BaseLevel; level <= obj->_MaxLevel; ++level) {
            const struct gl_texture_image *img = obj->Image[0][level];
            if (!img || (!img->IsCompressed && img->Format != GL_YCBCR_MESA)) break;
            if (!img->DriverData || FX_MIPMAP_DATA(img)->rsSpan)
                return GL_TRUE;
        }
    }
    return GL_FALSE;
}
