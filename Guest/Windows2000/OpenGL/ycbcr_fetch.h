/* Software texture spans for a single-column tail and for images
 * outside Glide's aspect range. Keep both fetch functions consistent
 * with the Glide 3 texture upload.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "ycbcr.h"

static void rs_ycbcr_fetch(const struct gl_texture_image *image, GLint x, GLint y,
                            GLint z, GLchan *color)
{
    const GLubyte *row = (const GLubyte *)image->Data + 2*y*image->RowStride;
    unsigned c = rs_ycbcr_color(row, image->Width, x);
    (void)z;
    color[0] = (c >> 16) & 255;
    color[1] = (c >> 8) & 255;
    color[2] = c & 255;
    color[3] = 255;
}

static void rs_ycbcr_fetchf(const struct gl_texture_image *image, GLint x, GLint y,
                             GLint z, GLfloat *color)
{
    unsigned i;
    GLchan c[4];
    rs_ycbcr_fetch(image, x, y, z, c);
    for (i = 0; i < 4; ++i) color[i] = c[i] * (1.f / 255);
}
