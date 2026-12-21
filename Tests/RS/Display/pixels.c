/*
 * Read the signed app's PNG files as sRGB BGRX, matching FrameImage.swift.
 * The unused byte is zero on the PC-98 surface. Metal snapshots are larger.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static int read_image(const char *path, int pixels)
{
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, strlen(path), false);
    if (!url) return 1;
    CGImageSourceRef source = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    if (!source) return 1;
    CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, NULL);
    CFRelease(source);
    if (!image) return 1;
    size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = NULL;
    int result = 1;
    if (!space || !w || !h || w > UINT_MAX / 4 / h) goto done;
    ctx = CGBitmapContextCreate(NULL, w, h, 8, 4 * w, space,
                                kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst);
    if (!ctx) goto done;
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), image);
    uint32_t *p = CGBitmapContextGetData(ctx);
    if (!p) goto done;
    size_t lit = 0;
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            p[y * w + x] &= 0xffffff;
            if (x % 4 == 0 && y % 4 == 0 && p[y * w + x]) ++lit;
        }
    }
    printf("%zu %zu %08lx %zu\n", w, h, crc32(0, (const Bytef *)p, (uInt)(w * h * 4)), lit);
    if (pixels && fwrite(p, 4, w * h, stdout) != w * h) goto done;
    result = ferror(stdout);
done:
    if (ctx) CGContextRelease(ctx);
    if (space) CGColorSpaceRelease(space);
    CGImageRelease(image);
    return result;
}

int main(int argc, char **argv)
{
    int pixels = argc > 1 && !strcmp(argv[1], "--pixels");
    if (argc < 2 || (pixels && argc != 3)) return 2;
    for (int i = 1 + pixels; i < argc; ++i) {
        if (read_image(argv[i], pixels)) {
            fprintf(stderr, "Failed to read PNG %d\n", i);
            return 1;
        }
    }
    return fflush(stdout) != 0;
}
