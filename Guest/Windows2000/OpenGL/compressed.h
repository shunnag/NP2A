/* Glue between Mesa's compressed image stores and the Glide texture manager.
 * Included by fxddtex.c in the temporary MesaFX source tree.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "ycbcr_fetch.h"

static GLboolean rs_black_selector(const struct gl_texture_image *img)
{
    const GLubyte *p = img->Data;
    GLuint i;
    // The same bit pattern is opaque black in GL_RGB_DXT1 and transparent
    // black in Glide. An RGB block using that entry needs the software sampler.
    if (img->TexFormat->MesaFormat != MESA_FORMAT_RGB_DXT1) return GL_FALSE;
    for (i = 0; i + 8 <= img->CompressedSize; i += 8, p += 8) {
        if ((p[0] | p[1] << 8) <= (p[2] | p[3] << 8)) {
            unsigned pairs = p[4] | (p[5] << 8) | (p[6] << 16) | ((unsigned)p[7] << 24);
            if (pairs & (pairs >> 1) & 0x55555555u) return GL_TRUE;
        }
    }
    return GL_FALSE;
}

static void rs_record_levels(GLcontext *ctx, struct gl_texture_object *obj, GLint level)
{
    GLint last = level;
    tfxTexInfo *ti;
    if (!obj->DriverData) {
        obj->DriverData = fxAllocTexObjData(FX_CONTEXT(ctx));
        if (!obj->DriverData) {
            _mesa_error(ctx, GL_OUT_OF_MEMORY, "compressed texture");
            return;
        }
    }
    ti = fxTMGetTexInfo(obj);
    fxTexInvalidate(ctx, obj);
    ti->padded = GL_FALSE;
    if (level == obj->BaseLevel && obj->GenerateMipmap) {
        last = _mesa_max_texture_levels(ctx, obj->Target) - 1;
        if (last > obj->MaxLevel) last = obj->MaxLevel;
    }
    for (; level <= last; ++level) {
        struct gl_texture_image *img = obj->Image[0][level];
        tfxMipMapLevel *mip;
        if (!img || !img->Data || !img->TexFormat) break;
        if (!img->DriverData) img->DriverData = CALLOC(sizeof(tfxMipMapLevel));
        mip = FX_MIPMAP_DATA(img);
        if (!mip) {
            _mesa_error(ctx, GL_OUT_OF_MEMORY, "texture level");
            return;
        }
        // Do not pad by stretching the compressed byte stream. Keep the
        // application-visible blocks even for aspect ratios beyond 8:1.
        mip->width = img->Width;
        mip->height = img->Height;
        mip->wScale = mip->hScale = 1;
        mip->glideFormat = fxGlideFormat(img->TexFormat->MesaFormat);
        mip->rsSpan = img->Width > 8*img->Height || img->Height > 8*img->Width ||
                      rs_black_selector(img);
        if (img->Format == GL_YCBCR_MESA) {
            // A single GL texel has no second chroma byte. Never
            // upload two bytes as a complete four-byte Glide pair.
            if (img->Width & 1) mip->rsSpan = GL_TRUE;
            img->FetchTexelc = rs_ycbcr_fetch;
            img->FetchTexelf = rs_ycbcr_fetchf;
        }
        ti->info.format = mip->glideFormat;
        if (img->Width == 1 && img->Height == 1) break;
    }
}
