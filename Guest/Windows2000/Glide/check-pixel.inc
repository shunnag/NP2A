/* Verify the H5 output stages through Z EQUAL draws. The runtime
 * does not expose a lockable 24-bit depth/stencil surface.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

typedef void (WINAPI *FillExt3)(DWORD, BYTE, unsigned, BYTE);
typedef void (WINAPI *FuncExt3)(unsigned, BYTE, BYTE);
typedef void (WINAPI *WriteExt3)(BYTE);
typedef void (WINAPI *SampleMask3)(unsigned);
typedef void (WINAPI *OpExt3)(unsigned, unsigned, unsigned);
typedef void (WINAPI *BlendExt3)(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned);

static BOOL pixel_tile(unsigned i, DWORD expected)
{
    return rgba_pixel(BACK, LEFT + (i%8)*SIDE + 8, TOP + (i/8)*SIDE + 8, expected);
}

static void rectangle_z3(unsigned col, unsigned row, DWORD color, float z)
{
    static Vertex2 v[4];
    for (unsigned i = 0; i < 4; ++i) {
        v[i].x = (float)((col + (i & 1)) * (width / 8));
        v[i].y = (float)((row + (i >> 1)) * (width / 4));
        v[i].ooz = z;
        v[i].oow = 1;
        v[i].r = (float)((color >> 16) & 255);
        v[i].g = (float)((color >> 8) & 255);
        v[i].b = (float)(color & 255);
        v[i].a = (float)(color >> 24);
    }
    draw3(v, 0, color);
}

static void rectangle3(unsigned col, unsigned row, DWORD color)
{
    rectangle_z3(col, row, color, 0x345678);
}

static DWORD pixel_color(unsigned col, unsigned row)
{
    static const DWORD ramp[8] = {0x64d7f0, 0x89f6c1, 0xdff68f, 0xffd777,
                                  0xff9469, 0xeb7fab, 0xbb91ff, 0x719bff};
    return ((0x80u + row * 32 + col) << 24) | (ramp[col] - row * 0x1a1a1a);
}

static BOOL check_chart(DWORD (*color)(unsigned, unsigned))
{
    unsigned height = width * 3 / 4;
#ifdef RS_GLIDE_HOLD
    if (width == 1024) SetCursor(NULL);
#endif
    grBufferSwap(0);
    ++frames;
    static DWORD rows[32][1025];
    for (unsigned top = 0; top < height; top += 32) {
        unsigned n = height - top < 32 ? height - top : 32;
        for (unsigned j = 0; j < n; ++j) rows[j][width] = 0xbeea1015;
        if (!grLfbReadRegion(FRONT, 0, top, width, n, sizeof rows[0], rows)) return FALSE;
        for (unsigned j = 0; j < n; ++j) {
            if (rows[j][width] != 0xbeea1015) return FALSE;
            for (unsigned x = 0; x < width; ++x) {
                DWORD expected = color(x / (width/8), (top+j) / (width/4));
                if (rows[j][x] != expected) {
                    failed_x = x; failed_y = top+j;
                    wanted = expected; actual = rows[j][x];
                    return FALSE;
                }
                ++samples;
            }
        }
    }
    return TRUE;
}

// Columns: KEEP, ZERO, REPLACE, saturating +/-1, INVERT, wrapping +/-1.
// Rows: stencil failed, depth failed, or both passed. Check the masked
// value by drawing again with EQUAL. An unconditional pass turns white.
static BOOL stencil_chart(FillExt3 clear, FuncExt3 func, WriteExt3 write, OpExt3 op)
{
    static const BYTE seed[8] = {0x68, 0xf6, 0xa4, 0xff, 0x00, 0x56, 0xff, 0x00};
    static const BYTE result[8] = {0x68, 0x00, 0x27, 0xff, 0x00, 0x6a, 0x00, 0xff};
    unsigned height = width * 3 / 4;
    grEnable(7);
    grDepthBufferMode(1);
    grDepthMask(TRUE);
    write(255);
    for (unsigned col = 0; col < 8; ++col) {
        grClipWindow(col * (width/8), 0, (col+1) * (width/8), height);
        clear(0x100d0b, 0xff, 0x345678, seed[col]);
    }
    grClipWindow(0, 0, width, height);
    grDepthMask(FALSE);
    grColorMask(FALSE, FALSE);
    for (unsigned row = 0; row < 3; ++row) {
        func(row ? 7 : 0, 0x27, 255);
        grDepthBufferFunction(row == 1 ? 0 : 2);
        for (unsigned col = 0; col < 8; ++col) {
            write(col == 5 ? 0x3c : 255);
            op(row == 0 ? col : 0, row == 1 ? col : 0, row == 2 ? col : 0);
            rectangle3(col, row, 0xffffff00);
        }
    }
    grColorMask(TRUE, TRUE);
    op(0, 0, 0);
    write(0);
    grDepthBufferFunction(2);
    for (unsigned col = 0; col < 8; ++col) {
        for (unsigned reject = 0; reject < 2; ++reject) {
            func(2, result[col] ^ reject, 255);
            for (unsigned row = 0; row < 3; ++row)
                rectangle3(col, row, reject ? 0xffffffff : pixel_color(col, row));
        }
    }
    step = "Stencil operations";
    return check_chart(pixel_color);
}

// PREFOG_COLOR on the destination uses the unmodified input even
// under opaque fog. The ordinary COLOR factor must follow the tint.
// Source and destination SAME_COLOR take their own RGB, not alpha.
static DWORD fog_product(unsigned col, unsigned row)
{
    DWORD value = row == 1 ? 0x71000000 : 0x92000000;
    for (unsigned bit = 0; bit < 24; bit += 8) {
        int before = (0xdb6b8f >> bit) & 255, old = (0xdc9d68 >> bit) & 255;
        int tint = (0x37affc >> bit) & 255;
        int src = !row ? before : row == 1 ? (before + tint) >> 1 : tint;
        int n;
        switch (col) {
        case 0: n = old * before; break;
        case 1: n = old * src; break;
        case 2: n = src * src; break;
        case 3: n = src * (255 - src); break;
        case 4: n = old * old; break;
        case 5: n = old * (255 - old); break;
        case 6: n = src * 255 - old * before; break;
        default: n = src * (255 - 0x71) + old * before; break;
        }
        value |= (DWORD)(n <= 0 ? 0 : n >= 65025 ? 255 : (n + 127) / 255) << bit;
    }
    return value;
}

static BOOL prefog_chart(BlendExt3 blend)
{
    static const BYTE source[8] = {0, 0, 8, 9, 0, 0, 4, 15};
    static const BYTE dest[8] = {15, 2, 0, 0, 8, 9, 15, 15};
    step = "Pre-fog and same colour";
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grColorMask(TRUE, TRUE);
    grBufferClear(0xdc9d68, 0x71, 0);
    grFogColorValue(0xff37affc);
    for (unsigned row = 0; row < 3; ++row) {
        grColorMask(TRUE, row != 1);
        grFogMode(row ? 3 : 0);
        for (unsigned col = 0; col < 8; ++col) {
            blend(source[col], dest[col], col == 6, 4, 0, 0);
            rectangle_z3(col, row, 0x92db6b8f, row == 1 ? 0x7f0000 : 0xff0000);
        }
    }
    return check_chart(fog_product);
}

static BOOL pixel_scene(FillExt3 clear, FuncExt3 func, WriteExt3 write, OpExt3 op, BlendExt3 blend,
                        WriteExt3 constant)
{
    const DWORD red = 0x8de21243, blue = 0x942277cd, old = 0x3417334e;
    int info[2];
    step = "Z24 limits";
    if (grGet(1, 4, info) != 4 || info[0] != 32 ||
        grGet(0x28, 8, info) != 8 || info[0] != 0xffffff || info[1] ||
        grGet(0x27, 8, info) != 8 || info[0] || info[1] != 0xffffff) return FALSE;
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grColorMask(TRUE, TRUE);
    grDepthBufferMode(1);
    grDepthBufferFunction(2);
    grDepthMask(TRUE);
    grEnable(7);
    write(255);
    clear(old, 0x34, 0x123456, 0xa5);
    step = "Z24 clear";
    if (!pixel_tile(0, old)) return FALSE;
    grDepthMask(FALSE);
    grColorMask(FALSE, FALSE);
    write(15);
    clear(0, 0, 0x123455, 0x3c);
    grColorMask(TRUE, TRUE);
    grDepthMask(TRUE);
    write(255);
    func(2, 0xac, 255);
    constant(0x53);
    op(0, 0, 5);
    step = "Stencil clear";
    draw(0, red, 0x123456, 1, 0, 0, FALSE);
    draw(1, red, 0x123457, 1, 0, 0, FALSE);
    if (!pixel_tile(0, red) || !pixel_tile(1, old)) return FALSE;
    step = "Stencil invert";
    func(2, 0x53, 255);
    op(0, 0, 0);
    draw(0, blue, 0x123456, 1, 0, 0, FALSE);
    draw(1, blue, 0x123456, 1, 0, 0, FALSE);
    if (!pixel_tile(0, blue) || !pixel_tile(1, old)) return FALSE;
    grDisable(7);
    step = "Z24 positive bias";
    grDepthBiasLevel(0x10001);
    draw(1, red, 0x113455, 1, 0, 0, FALSE);
    if (!pixel_tile(1, red)) return FALSE;
    step = "Z24 negative bias";
    grDepthBiasLevel(-0x10001);
    draw(2, blue, 0x133457, 1, 0, 0, FALSE);
    if (!pixel_tile(2, blue)) return FALSE;
    step = "Z24 compare reference";
    grDepthBufferMode(3);
    grDepthBiasLevel(0x123456);
    grGlideGetState(saved);
    grDepthBiasLevel(0);
    grGlideSetState(saved);
    draw(3, red, 0x654321, 1, 0, 0, FALSE);
    if (!pixel_tile(3, red)) return FALSE;
    grDepthBufferMode(1);
    grDepthBiasLevel(0);
    step = "Z24 stored value";
    draw(3, blue, 0x654321, 1, 0, 0, FALSE);
    if (!pixel_tile(3, blue)) return FALSE;
    step = "W24 precision";
    grDepthBufferMode(2);
    grDepthBufferFunction(7);
    draw(4, red, 0, .5f, 0, 0, FALSE);
    draw(5, red, 0, .5f + 0x1p-15f, 0, 0, FALSE);
    grDepthBufferMode(1);
    grDepthBufferFunction(2);
    draw(4, blue, 0x100000, 1, 0, 0, FALSE);
    draw(5, blue, 0x0fffc0, 1, 0, 0, FALSE);
    if (!pixel_tile(4, blue) || !pixel_tile(5, blue)) return FALSE;
    grDepthBufferMode(0);
    grDepthMask(FALSE);
    grBufferSwap(0);
    ++frames;
    step = "Destination alpha";
    grBufferClear(0x112335, 0x88, 0);
    grAlphaBlendFunction(3, 0, 4, 0);
    tile(0, 0x66ffffff);
    if (!pixel_tile(0, 0x66888888)) return FALSE;
    step = "Separate alpha";
    grAlphaBlendFunction(7, 0, 0, 4);
    tile(1, 0x44ffffff);
    if (!pixel_tile(1, 0x88777777)) return FALSE;
    step = "Reverse subtract";
    blend(4, 4, 1, 4, 4, 2);
    grGlideGetState(saved);
    grAlphaBlendFunction(4, 0, 4, 0);
    grGlideSetState(saved);
    tile(2, 0x44775566);
    if (!pixel_tile(2, 0x44663231)) return FALSE;
    grAlphaBlendFunction(4, 0, 4, 0);
    // In 32-bit mode Z supplies its upper byte to both fog and
    // local alpha. The low 16 bits must not saturate either input.
    step = "Z24 fog and alpha";
    grAlphaCombine(1, 0, 2, 0, FALSE);
    grFogColorValue(0xff000000);
    grFogMode(3);
    draw(6, 0x61ffffff, 0x81fe33, 1, 0, 0, FALSE);
    if (!pixel_tile(6, 0x817d7d7d)) return FALSE;
    grFogMode(0);
    draw(7, 0x62705030, 0x00ffff, 1, 0, 0, FALSE);
    if (!pixel_tile(7, 0x00705030)) return FALSE;
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grBufferSwap(0);
    ++frames;
    return rgba_pixel(FRONT, LEFT + 2*SIDE + 8, TOP + 8, 0x44663231) &&
           stencil_chart(clear, func, write, op);
}

static BOOL paired_aux(unsigned height)
{
    // Three simultaneous colour/Z formats. The first source is
    // bottom-up with a guard word, the others use different lane orders.
    const DWORD pair[2][2] = {{0x0102001f, 0x77291510}, {0x8134f800, 0x77291510}};
    const DWORD green = 0xc0072301;
    const DWORD alpha[2] = {0x003f9bc2, 0xf800fedc};
    step = "AUX 565+Z";
    grLfbConstantAlpha(0x65);
    if (!grLfbWriteRegion(BACK, 11, 8, 12, 1, 2, FALSE, -8, pair[1])) return FALSE;
    step = "AUX 555+Z";
    grLfbWriteColorFormat(3);
    grLfbWriteColorSwizzle(TRUE, FALSE);
    if (!grLfbWriteRegion(BACK, 12, 8, 13, 1, 1, FALSE, 4, &green)) return FALSE;
    step = "AUX 1555+Z";
    grLfbWriteColorFormat(2);
    grLfbWriteColorSwizzle(FALSE, TRUE);
    if (!grLfbWriteRegion(BACK, 13, 8, 14, 2, 1, FALSE, 8, alpha)) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);
    grLfbWriteColorFormat(0);
    step = "AUX paired lock";
    Mapping2 m = {.size = sizeof m};
    if (!grLfbLock(WRITE_BUFFER, BACK, 13, 1, FALSE, &m) ||
        m.format != 13 || m.stride < width * 4 || m.origin != 1) return FALSE;
    DWORD *line = (DWORD *)((BYTE *)m.pixels + (height-9) * m.stride);
    if (line[11] != 0x81347c00 || line[12] != 0x012303e0 || line[13] != 0x9bc2001f ||
        line[14] != 0xfedc7c00) return FALSE;
    // Updating only Z must retain all eight bits of every colour
    // channel. Updating only colour must not quantize Z to 16 bits.
    line[15] = (line[15] & 65535) | 0x34560000;
    line[16] = (line[16] & ~65535u) | 0x03e0;
    if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
    step = "AUX paired values";
    const DWORD rgb[7] = {0x65ff0000, 0x6500ff00, 0xff0000ff, 0x00ff0000,
                          0x41183549, 0x6500ff00, 0x41183549};
    const DWORD z[7] = {0xa5813481, 0xa5012301, 0xa59bc29b, 0xa5fedcfe,
                        0xa5345634, 0xa5123456, 0xa5123456};
    DWORD data[2][8];
    if (!grLfbReadRegion(AUX_BUFFER, 11, 8, 7, 2, sizeof data[0], data)) return FALSE;
    for (unsigned x = 0; x < 7; ++x) {
        if (!rgba_pixel(BACK, 11+x, 8, rgb[x])) return FALSE;
        actual = data[0][x]; wanted = z[x];
        if (actual != wanted) return FALSE;
        ++samples;
    }
    actual = data[1][0]; wanted = 0xa5010201;
    if (actual != wanted) return FALSE;
    ++samples;
    grLfbConstantAlpha(255);
    return rgba_pixel(BACK, 11, 9, 0x650000ff);
}

static BOOL aux_chart(FillExt3 clear, FuncExt3 func, WriteExt3 write, OpExt3 op)
{
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grColorMask(TRUE, TRUE);
    grDepthBufferMode(1);
    grDepthBufferFunction(2);
    grDepthMask(TRUE);
    grEnable(7);
    write(255);
    func(2, 0xa5, 255);
    op(0, 0, 0);
    clear(0x183549, 0x41, 0x123456, 0xa5);
    Mapping2 m = {.size = sizeof m};
    DWORD data[2][3] = {{0, 0, 0x10101010}, {0, 0, 0x10101010}};
    step = "AUX Z32 read";
    wanted = 0xa5123456; actual = 0;
    if (!grLfbReadRegion(AUX_BUFFER, 1, 2, 2, 2, sizeof data[0], data)) return FALSE;
    step = "AUX Z32 clear";
    for (unsigned i = 0; i < 2; ++i) {
        if (data[i][2] != 0x10101010) return FALSE;
        for (unsigned x = 0; x < 2; ++x) {
            actual = data[i][x];
            if (wanted != actual) return FALSE;
            ++samples;
        }
    }
    // A read lock exposes the H5 memory layout, even with the
    // top-left origin and no swizzles. A Z32 write has another layout.
    step = "AUX S8Z24 lock";
    if (!grLfbLock(READ_BUFFER, AUX_BUFFER, 255, 0, FALSE, &m) ||
        m.format != 8 || m.origin || m.stride < width * 4) return FALSE;
    actual = *(DWORD *)m.pixels;
    if (!grLfbUnlock(READ_BUFFER, AUX_BUFFER) || actual != wanted) return FALSE;
    ++samples;
    step = "AUX S8Z24 span";
    actual = 0;
    if (!grLfbReadRegion(AUX_BUFFER, 0, 0, 1, 1, 0, &actual) || actual != wanted) return FALSE;
    ++samples;
    step = "AUX invalid format";
    int pipe = 0;
    if (grGet(0x09, 4, &pipe) != 4 ||
        grLfbLock(WRITE_BUFFER, BACK, 8, 0, FALSE, &m) ||
        grLfbLock(WRITE_BUFFER, AUX_BUFFER, 5, 0, FALSE, &m) ||
        (!pipe && grLfbLock(WRITE_BUFFER, AUX_BUFFER, 8, 0, TRUE, &m)) ||
        grLfbWriteRegion(AUX_BUFFER, 0, 0, 8, 2, 2, FALSE, 7, data) ||
        grLfbWriteRegion(AUX_BUFFER, 0, 0, 255, 1, 1, FALSE, 4, data)) return FALSE;
    unsigned height = width * 3 / 4;
    step = "AUX Z32 region";
    // Bottom-up source with a guard word in each line. A raw Z32
    // update uses the upper 24 bits only, regardless of colour order.
    DWORD src[2][3] = {{0xfedcba00, 0x67af33ff, 0}, {0, 0xffffffee, 0}};
    grLfbWriteColorFormat(3);
    if (!grLfbWriteRegion(AUX_BUFFER, 1, 2, 8, 2, 2, FALSE, -12, src[1]) ||
        !grLfbLock(READ_BUFFER, AUX_BUFFER, 15, 1, FALSE, &m) ||
        m.format != 8 || m.origin != 1 || m.stride < width*4) return FALSE;
    for (unsigned y = 0; y < 2; ++y) {
        DWORD *p = (DWORD *)((BYTE *)m.pixels + (height - 3 - y) * m.stride);
        for (unsigned x = 0; x < 4; ++x) {
            wanted = x == 0 || x == 3 ? 0xa5123456 : (src[1-y][x-1] >> 8) | 0xa5000000u;
            actual = p[x];
            if (actual != wanted) return FALSE;
            ++samples;
        }
    }
    if (grLfbUnlock(READ_BUFFER, BACK) || !grLfbUnlock(READ_BUFFER, AUX_BUFFER)) return FALSE;
    step = "AUX ZA16";
    WORD narrow[3] = {0x3481, 0x129a, 0xbeef};
    grLfbWriteColorSwizzle(TRUE, FALSE);
    if (!grLfbWriteRegion(AUX_BUFFER, 0, 0, 15, 2, 1, FALSE, 6, narrow) ||
        !grLfbLock(WRITE_BUFFER, AUX_BUFFER, 15, 1, FALSE, &m) ||
        m.format != 15 || m.stride < 2*width || m.origin != 1) return FALSE;
    WORD *first = (WORD *)((BYTE *)m.pixels + (height-1) * m.stride);
    if (first[0] != narrow[0] || first[1] != narrow[1]) return FALSE;
    first[2] = 0xd04d;
    grLfbWriteColorSwizzle(FALSE, FALSE); // ignored while locked
    if (!grLfbUnlock(WRITE_BUFFER, AUX_BUFFER)) return FALSE;
    grLfbWriteColorSwizzle(FALSE, TRUE);
    DWORD swapped = 0x23940b11;
    if (!grLfbWriteRegion(AUX_BUFFER, 2, 0, 8, 1, 1, FALSE, 4, &swapped)) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);
    grLfbWriteColorFormat(0);
    DWORD row[6];
    const DWORD expect[5] = {0xa59a129a, 0xa5813481, 0xa50b1123, 0xa54dd04d, 0xa5123456};
    if (!grLfbReadRegion(AUX_BUFFER, 0, 0, 5, 1, sizeof row, row)) return FALSE;
    for (unsigned x = 0; x < 5; ++x) {
        actual = row[x]; wanted = expect[x];
        if (actual != wanted) return FALSE;
        ++samples;
    }
    // An odd ZA16 span can touch the two pixels outside the
    // requested columns after word swapping. Its partners stay put.
    step = "AUX swapped rectangle";
    WORD ends[2][3] = {{0x1234, 0x5678, 0xdead}, {0x91ab, 0xcdef, 0xbeef}};
    grLfbWriteColorSwizzle(FALSE, TRUE);
    if (!grLfbWriteRegion(AUX_BUFFER, width-3, height-2, 15, 2, 2, FALSE, -6, ends[1])) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);
    DWORD span[2][5] = {{0,0,0,0,0x01020304}, {0,0,0,0,0x05060708}};
    const DWORD edge[2][5] = {{0xa591ab91,0xa5123456,0xa5123456,0xa5cdefcd,0x01020304},
                              {0xa5123412,0xa5123456,0xa5123456,0xa5567856,0x05060708}};
    if (!grLfbReadRegion(AUX_BUFFER, width-4, height-2, 4, 2, sizeof span[0], span)) return FALSE;
    for (unsigned j = 0; j < 2; ++j) {
        for (unsigned i = 0; i < 5; ++i) {
            wanted = edge[j][i]; actual = span[j][i];
            if (wanted != actual) return FALSE;
            if (i < 4) ++samples;
        }
    }
    if (!rgba_pixel(BACK, 1, 2, 0x41183549)) return FALSE;
    if (!paired_aux(height)) return FALSE;
    step = "AUX Z32 write";
    if (!grLfbLock(WRITE_BUFFER, AUX_BUFFER, 255, 1, FALSE, &m) ||
        m.format != 8 || m.stride < width * 4 || m.origin != 1) return FALSE;
    for (unsigned y = 0; y < height; ++y) {
        DWORD *row = (DWORD *)((BYTE *)m.pixels + (height - 1 - y) * m.stride);
        for (unsigned x = 0; x < width; ++x) {
            unsigned index = (y/(width/4))*8 + x/(width/8);
            row[x] = (0x2849c0u + index) * 256 + 0x6c;
        }
    }
    step = "AUX Z32 upload";
    if (!grLfbUnlock(WRITE_BUFFER, AUX_BUFFER)) return FALSE;
    step = "AUX Z32 compare";
    for (unsigned i = 0; i < 24; ++i)
        rectangle_z3(i%8, i/8, pixel_color(i%8, i/8), (float)(0x2849c0+i));
    if (!check_chart(pixel_color)) return FALSE;
    step = "AUX after swap";
    actual = 0; wanted = 0xa52849d7;
    if (!grLfbReadRegion(AUX_BUFFER, width - 1, height - 1, 1, 1, sizeof row, row)) return FALSE;
    actual = row[0];
    if (actual != wanted) return FALSE;
    ++samples;
    step = "AUX front retained";
    const DWORD replace = 0x65a93c77;
    grLfbWriteColorSwizzle(TRUE, TRUE);
    if (!grLfbWriteRegion(AUX_BUFFER, 7, 7, 8, 1, 1, FALSE, 4, &replace)) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);
    if (!grLfbReadRegion(AUX_BUFFER, 7, 7, 1, 1, 4, row)) return FALSE;
    wanted = 0xa5a96577; actual = row[0];
    if (actual != wanted) return FALSE;
    ++samples;
    step = "AUX paired front";
    if (!grLfbLock(WRITE_BUFFER, FRONT, 14, 0, FALSE, &m)) return FALSE;
    DWORD *front = (DWORD *)((BYTE *)m.pixels + 7*m.stride);
    front[7] = (front[7] & 65535) | 0xdb340000;
    if (!grLfbUnlock(WRITE_BUFFER, FRONT) ||
        !grLfbReadRegion(AUX_BUFFER, 7, 7, 1, 1, 4, row)) return FALSE;
    wanted = 0xa5db34db; actual = row[0];
    if (actual != wanted) return FALSE;
    ++samples;
    return rgba_pixel(FRONT, 7, 7, pixel_color(0, 0));
}

// Exercise the triangle test's independent reference with LFB inputs.
// There is no draw between the upload and the readback.
static BOOL pipe_blend(BlendExt3 blend)
{
    static const BYTE left[8] = {0, 0, 8, 9, 0, 0, 4, 15};
    static const BYTE right[8] = {15, 2, 0, 0, 8, 9, 15, 15};
    const DWORD input = 0x92db6b8f;
    DWORD old[3][8];
    BYTE state[512];
    grGlideGetState(state);
    grDepthMask(FALSE);
    grDepthBufferFunction(7);
    grDisable(7);
    step = "ARGB pre-fog";
    for (unsigned y = 0; y < 3; ++y)
        for (unsigned x = 0; x < 8; ++x) old[y][x] = 0x71dc9d68;
    if (!grLfbWriteRegion(BACK, 24, 8, 5, 8, 3, FALSE, sizeof old[0], old)) return FALSE;
    grFogColorValue(0xff37affc);
    for (unsigned y = 0; y < 3; ++y) {
        grLfbConstantDepth(y == 1 ? 0x7f0000 : 0xff0000);
        grColorMask(TRUE, y != 1);
        grFogMode(y ? 3 : 0);
        for (unsigned x = 0; x < 8; ++x) {
            blend(left[x], right[x], x == 6, 4, 0, 0);
            if (!grLfbWriteRegion(BACK, 24+x, 8+y, 5, 1, 1, TRUE, 4, &input) ||
                !rgba_pixel(BACK, 24+x, 8+y, fog_product(x, y))) return FALSE;
        }
    }
    step = "ARGB channel mask";
    MaskExt3 mask = (MaskExt3)grGetProcAddress("grColorMaskExt");
    if (!mask) return FALSE;
    mask(TRUE, FALSE, TRUE, TRUE);
    grFogMode(0);
    blend(4, 0, 0, 4, 4, 2);
    if (!grLfbWriteRegion(BACK, 24, 12, 5, 1, 1, TRUE, 4, &input) ||
        !rgba_pixel(BACK, 24, 12, 0x6ddb008f)) return FALSE;
    step = "ARGB narrow source";
    grColorMask(TRUE, TRUE);
    blend(4, 0, 0, 4, 0, 0);
    grLfbConstantAlpha(0x33);
    grLfbWriteColorSwizzle(FALSE, TRUE);
    const WORD narrow[2][2] = {{0xf800, 0x07e0}, {0x001f, 0xffff}};
    if (!grLfbWriteRegion(BACK, 24, 14, 0, 2, 2, TRUE, -4, narrow[1]) ||
        !rgba_pixel(BACK, 24, 14, 0x33ffffff) || !rgba_pixel(BACK, 25, 14, 0x330000ff) ||
        !rgba_pixel(BACK, 24, 15, 0x3300ff00) || !rgba_pixel(BACK, 25, 15, 0x33ff0000)) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);
    for (unsigned i = 1; i <= 2; ++i) {
        WORD word = 0xfc00;
        if (!grLfbWriteRegion(BACK, 24+i, 16, i, 1, 1, TRUE, 2, &word) ||
            !rgba_pixel(BACK, 24+i, 16, i == 1 ? 0x33ff0000 : 0xffff0000)) return FALSE;
    }
    grGlideSetState(state);
    return TRUE;
}

static BOOL pipe_chart(FillExt3 clear, FuncExt3 func, WriteExt3 write, OpExt3 op, BlendExt3 blend,
                       WriteExt3 constant, BOOL depth)
{
    int pipe = 0;
    if (grGet(0x09, 4, &pipe) != 4 || !pipe) {
        missing_extension = "Glide 3 ARGB pixel pipeline";
        return FALSE;
    }
    unsigned height = width * 3 / 4;
    Mapping2 m = {.size=sizeof m};
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grColorMask(TRUE, TRUE);
    if (depth) {
        grDepthBufferMode(1);
        grDepthBufferFunction(3);
        grDepthMask(TRUE);
        grEnable(7);
        write(255);
        func(7, 0, 255);
        op(0, 0, 6);
        clear(0xff, 255, 0xffffff, 0xfe);
    } else {
        step = "No attached depth";
        if (grLfbLock(WRITE_BUFFER, AUX_BUFFER, 8, 0, TRUE, &m) ||
            grLfbLock(WRITE_BUFFER, BACK, 12, 0, TRUE, &m)) return FALSE;
        grBufferClear(0xff, 255, 0);
    }

    // The second identical store reads the first blend and wraps the
    // stencil. Exercise all 24 bits of the saved constant depth.
    step = "ARGB repeated writes";
    grClipWindow(2, 3, 5, 4);
    grLfbConstantDepth(0x123456);
    grLfbConstantAlpha(128);
    blend(1, 5, 0, 4, 0, 0);
    BYTE state[512];
    grGlideGetState(state);
    grLfbConstantDepth(0x654321);
    grLfbConstantAlpha(255);
    grGlideSetState(state);
    if (!grLfbLock(WRITE_BUFFER, BACK, 4, 1, TRUE, &m) ||
        m.origin != 1 || m.format != 4 || m.stride < width*4) return FALSE;
    volatile DWORD *dst = (DWORD *)((BYTE *)m.pixels + (height - 4)*m.stride);
    dst[1] = dst[4] = 0x33ff0000;
    dst[4] = 0x33ff0000;
    if (grLfbUnlock(WRITE_BUFFER, FRONT) || !grLfbUnlock(WRITE_BUFFER, BACK) ||
        !rgba_pixel(BACK, 1, 3, 0xff0000ff) || !rgba_pixel(BACK, 4, 3, 0x80c0003f)) return FALSE;
    if (depth && !rgba_pixel(AUX_BUFFER, 4, 3, 0x00123456)) return FALSE;
    grClipWindow(0, 0, width, height);
    blend(4, 0, 0, 4, 0, 0);

    step = "ARGB keyed row";
    grChromakeyMode(1);
    grChromakeyValue(0x112233);
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(4);
    DWORD line[3] = {0xff112233, 0x04112234, 0x55802233};
    if (!grLfbWriteRegion(BACK, 8, 1, 5, 3, 1, TRUE, sizeof line, line) ||
        !rgba_pixel(BACK, 8, 1, 0xff0000ff) || !rgba_pixel(BACK, 9, 1, 0xff0000ff) ||
        !rgba_pixel(BACK, 10, 1, line[2])) return FALSE;
    grChromakeyMode(0);
    grAlphaTestFunction(7);
    if (!pipe_blend(blend)) return FALSE;
    if (depth) {
        if (!rgba_pixel(AUX_BUFFER, 8, 1, 0xfeffffff) ||
            !rgba_pixel(AUX_BUFFER, 9, 1, 0xfeffffff) ||
            !rgba_pixel(AUX_BUFFER, 10, 1, 0xff123456)) return FALSE;
        step = "ARGB Z sources";
        grDepthBufferFunction(7);
        grConstantColorValue(0x5a5e33ac);
        grLfbConstantAlpha(0x71);
        const DWORD word = 0x234567dd, pair = 0x345607e0;
        const WORD half = 0xbcde;
        if (!grLfbWriteRegion(AUX_BUFFER, 13, 4, 8, 1, 1, TRUE, 4, &word) ||
            !grLfbWriteRegion(AUX_BUFFER, 14, 4, 15, 1, 1, TRUE, 2, &half) ||
            !grLfbWriteRegion(BACK, 15, 4, 12, 1, 1, TRUE, 4, &pair) ||
            !rgba_pixel(BACK, 13, 4, 0x715e33ac) || !rgba_pixel(AUX_BUFFER, 13, 4, 0xff234567) ||
            !rgba_pixel(BACK, 14, 4, 0x715e33ac) || !rgba_pixel(AUX_BUFFER, 14, 4, 0xffbcdebc) ||
            !rgba_pixel(BACK, 15, 4, 0x7100ff00) || !rgba_pixel(AUX_BUFFER, 15, 4, 0xff345634)) return FALSE;
        for (unsigned i = 13; i <= 14; ++i) {
            const DWORD value = 0x4567fc00;
            if (!grLfbWriteRegion(BACK, 24+i, 4, i, 1, 1, TRUE, 4, &value) ||
                !rgba_pixel(BACK, 24+i, 4, i == 13 ? 0x71ff0000 : 0xffff0000) ||
                !rgba_pixel(AUX_BUFFER, 24+i, 4, 0xff456745)) return FALSE;
        }
        step = "ARGB fail masks";
        func(2, 0xf2, 255);
        constant(0x3b);
        write(15);
        op(2, 5, 0);
        grDepthBufferFunction(1);
        grLfbConstantDepth(0xffffff);
        for (unsigned i = 0; i < 2; ++i)
            if (!grLfbWriteRegion(BACK, 16, 4, 5, 1, 1, TRUE, 4, &word) ||
                !rgba_pixel(BACK, 16, 4, 0xff0000ff) ||
                !rgba_pixel(AUX_BUFFER, 16, 4, i ? 0xfdffffff : 0xf2ffffff)) return FALSE;
        write(255);
        func(2, 0xa5, 255);
        op(0, 0, 0);
        grDepthBufferFunction(7);
        clear(0, 0, 0xffffff, 0xa5);
        grColorMask(FALSE, FALSE);
    }

    // A following triangle must reload the host's linear Z writes.
    // Without an auxiliary attachment paint the same chart directly.
    step = "ARGB chart";
    unsigned page = depth ? AUX_BUFFER : BACK;
    if (!grLfbLock(WRITE_BUFFER, page, depth ? 8 : 5, 0, TRUE, &m)) return FALSE;
    for (unsigned y = 0; y < height; ++y) {
        DWORD *row = (DWORD *)((BYTE *)m.pixels + y*m.stride);
        unsigned j = y / (width/4);
        for (unsigned i = 0; i < 8; ++i) {
            DWORD v = depth ? 0x2849c033 + ((j*8+i) << 8) : pixel_color(i, j);
            for (unsigned x = i*(width/8); x < (i+1)*(width/8); ++x) row[x] = v;
        }
    }
    if (!grLfbUnlock(WRITE_BUFFER, page)) return FALSE;
    if (depth) {
        grColorMask(TRUE, TRUE);
        grDepthBufferFunction(2);
        for (unsigned i = 0; i < 24; ++i)
            rectangle_z3(i%8, i/8, pixel_color(i%8, i/8), (float)(0x2849c0+i));
    }
    if (!check_chart(pixel_color)) return FALSE;
    step = "ARGB front write";
    if (depth) {
        grDepthBufferFunction(7);
        grDepthMask(FALSE);
    }
    DWORD old = pixel_color(0, 0);
    return grLfbWriteRegion(FRONT, 5, 5, 5, 1, 1, TRUE, 4, line+2) &&
           rgba_pixel(FRONT, 5, 5, line[2]) &&
           grLfbWriteRegion(FRONT, 5, 5, 5, 1, 1, TRUE, 4, &old) &&
           rgba_pixel(FRONT, 5, 5, old);
}

// Change just the LFB stencil constant. Neither a T-buffer mask nor
// the constant may replace the active stencil reference on this screen.
static BOOL pixel_constants3(WriteExt3 constant, SampleMask3 samples, BOOL depth)
{
    BYTE other[sizeof saved];
    step = "LFB stencil and sample mask";
    saved[state_bytes] = other[state_bytes] = 0xa7;
    constant(0x35);
    grGlideGetState(saved);
    constant(0xca);
    grGlideGetState(other);
    unsigned changes = 0;
    for (unsigned j = 0; j < state_bytes; ++j) {
        if (saved[j] == other[j]) continue;
        if (saved[j] != 0x35 || other[j] != 0xca) return FALSE;
        ++changes;
    }
    if (changes != (unsigned)depth) return FALSE;
    grGlideSetState(saved);
    samples(0xffffffffu);
    samples(0);
    grGlideGetState(other);
    for (unsigned j = 0; j < state_bytes; ++j)
        if (saved[j] != other[j]) return FALSE;
    return saved[state_bytes] == 0xa7 && other[state_bytes] == 0xa7;
}

static BOOL pixel_screens(HWND window)
{
    static const unsigned modes[] = {7, 8, 12};
    static const unsigned widths[] = {640, 800, 1024};
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
    FuncExt3 func = (FuncExt3)grGetProcAddress("grStencilFuncExt");
    WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
    OpExt3 op = (OpExt3)grGetProcAddress("grStencilOpExt");
    BlendExt3 blend = (BlendExt3)grGetProcAddress("grAlphaBlendFunctionExt");
    WriteExt3 constant = (WriteExt3)grGetProcAddress("grLfbConstantStencilExt");
    SampleMask3 samples = (SampleMask3)grGetProcAddress("grTBufferWriteMaskExt");
    if (!open || !clear || !func || !write || !op || !blend || !constant || !samples) {
        missing_extension = "32-bit stencil and alpha";
        return FALSE;
    }
    if (prefog_test) {
        HDC dc = GetDC(NULL);
        int reply = dc ? ExtEscape(dc, RS8_GLIDE_PREFOG_QUERY, 0, NULL, 0, NULL) : 0;
        if (dc) ReleaseDC(NULL, dc);
        if (reply != RS8_GLIDE_PREFOG_REPLY) {
            missing_extension = "Pre-fog destination colour";
            return FALSE;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        width = widths[i];
        step = "RGBA with D24S8";
        BOOL depth = !(prefog_test || pipe32_test) || i != 0;
        unsigned context = open(window, modes[i], 0, 0, 0, 5, i == 1 ? 3 : 2, depth);
        if (!context || !setup3(context) || !pixel_constants3(constant, samples, depth)) return FALSE;
        if (aux32_test) {
            HDC dc = GetDC(NULL);
            int reply = dc ? ExtEscape(dc, RS8_GLIDE_AUX_QUERY, 0, NULL, 0, NULL) : 0;
            if (dc) ReleaseDC(NULL, dc);
            if (((unsigned)reply & 0xffff0000u) != RS8_GLIDE_AUX_REPLY) {
                missing_extension = "Glide 3 Z32 transfer";
                return FALSE;
            }
        }
        if (prefog_test && !i) {
            Mapping2 m = {.size = sizeof m};
            step = "No auxiliary surface";
            if (grLfbLock(READ_BUFFER, AUX_BUFFER, 255, 0, FALSE, &m) ||
                grLfbLock(WRITE_BUFFER, AUX_BUFFER, 8, 0, FALSE, &m)) return FALSE;
        }
        if (pipe32_test ? !pipe_chart(clear, func, write, op, blend, constant, depth) :
            aux32_test ? !aux_chart(clear, func, write, op) :
            prefog_test ? !prefog_chart(blend) : !pixel_scene(clear, func, write, op, blend, constant)) return FALSE;
        if (i == 2) hold_screen();
        if (!grSstWinClose(context)) return FALSE;
    }
    return TRUE;
}

// A vertical edge at the pixel centre splits both H5 grids in half.
// Use both geometry and texture boundaries.
static void ss_quad(float right, DWORD rgb, float z, float q)
{
    static Vertex2 p[4];
    for (unsigned i = 0; i < 4; ++i) {
        p[i].x = i & 1 ? right : 0;
        p[i].y = i & 2 ? 64.f : 0;
        p[i].r = (float)((rgb >> 16) & 255);
        p[i].g = (float)((rgb >> 8) & 255);
        p[i].b = (float)(rgb & 255);
        p[i].a = 255;
        p[i].oow = q;
        p[i].ooz = z;
        p[i].uv[0] = (Projected){i & 1 ? 256.f : 0, 64.f, 0};
    }
    grDrawTriangle(p, p+1, p+2);
    grDrawTriangle(p+2, p+1, p+3);
}

// At x = 32.75 the 4x grid covers tap 0. On the H5 8x grid
// the same mask selects 0 and 4, but only tap 0 is inside. The
// other pair was cleared to green before saving the state.
static BOOL ss_masks(SampleMask3 mask)
{
    BYTE state[512];
    grDitherMode(0);
    grColorMask(TRUE, ss_a8_test);
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grAlphaBlendFunction(4, 0, 4, 0);
    grDepthMask(FALSE);
    grDepthBufferMode(0);
    mask(15);
    grBufferClear(0xff, 0, 0);
    if (width == 640) {
        // After two swaps the back page is blue and the last GPU
        // clear was red. Even a full rectangle must reload the
        // original page when any T-buffer taps are disabled.
        grBufferSwap(0);
        grBufferClear(0xff0000, 255, 0);
        grBufferSwap(0);
        frames += 2;
    }
    mask(0);
    grBufferClear(0xffffff, 255, 0);
    mask(2);
    grBufferClear(0x00ff00, 255, 0);
    step = "SSAA clear mask";
    if (ss_a8_test ? !rgba_pixel(BACK, 32, 24, 0x400040bf) :
        !page_word3(BACK, 32, 24, ss_a1_test ? 0x0117 : 0x0217)) return FALSE;
    mask(1);
    grGlideGetState(state);
    mask(0);
    grGlideSetState(state);
    ss_quad(32.75f, 0xff0000, 0, 1);
    mask(15);
    step = "SSAA draw mask";
    if (ss8_test) {
        if (ss_a8_test) return rgba_pixel(BACK, 32, 24, 0x6020409f) && rgba_pixel(BACK, 33, 24, 0x400040bf);
        return page_word3(BACK, 32, 24, ss_a1_test ? 0x1113 : 0x2213) &&
               page_word3(BACK, 33, 24, ss_a1_test ? 0x0117 : 0x0217);
    }
    if (ss_a8_test) return rgba_pixel(BACK, 32, 24, 0x80404080) && rgba_pixel(BACK, 33, 24, 0x400040bf);
    return page_word3(BACK, 32, 24, ss_a1_test ? 0xa110 : 0x4210) &&
           page_word3(BACK, 33, 24, ss_a1_test ? 0x0117 : 0x0217);
}

static BOOL ss_edges16(BOOL aux)
{
    int bits[4] = {0};
    BOOL five = ss_a1_test;
    WORD red = five ? 0xfc00 : 0xf800;
    WORD rb = five ? 0xc010 : 0x8010;
    WORD rg = five ? 0xc200 : 0x8400;
    step = "SSAA format";
    if (grGet(2, 16, bits) != 16 || bits[0] != 5 || bits[1] != (five ? 5 : 6) ||
        bits[2] != 5 || bits[3] != five || grGet(1, 4, bits) != 4 || bits[0] != (aux ? 16 : 0)) return FALSE;
    grDitherMode(0);
    grColorMask(TRUE, FALSE);
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grAlphaBlendFunction(4, 0, 4, 0);
    grDepthMask(aux);
    grDepthBufferMode(aux);
    grDepthBufferFunction(1);
    grBufferClear(0x0000ff, 0, 65535);
    ss_quad(32.5f, 0xff0000, 16384, 1);
    step = "SSAA edge";
    if (!page_word3(BACK, 31, 24, red) || !page_word3(BACK, 32, 24, rb) ||
        !page_word3(BACK, 33, 24, 0x001f)) return FALSE;
    if (aux) {
        step = "SSAA depth";
        if (!page_word3(AUX_BUFFER, 31, 24, 16384) || !page_word3(AUX_BUFFER, 33, 24, 65535)) return FALSE;
        Mapping2 view = {.size = sizeof view};
        if (!grLfbLock(WRITE_BUFFER, BACK, 0xff, 0, FALSE, &view) ||
            view.format != (five ? 2 : 0) || view.stride < 2*width) return FALSE;
        ((WORD *)((BYTE *)view.pixels + 24*view.stride))[31] = 0xffff;
        if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
        // Only the blue half can pass LESS. Flattening either
        // colour or Z on readback gives a different result.
        ss_quad(65.f, 0x00ff00, 32768, 1);
        step = "SSAA reload";
        if (!page_word3(BACK, 31, 24, 0xffff) || !page_word3(BACK, 32, 24, rg) ||
            !page_word3(BACK, 33, 24, five ? 0x83e0 : 0x07e0)) return FALSE;
        grDepthMask(FALSE);
        grDepthBufferMode(0);
    }
    grBufferSwap(0);
    ++frames;
    step = "SSAA swap";
    if (!page_word3(FRONT, 32, 24, aux ? rg : rb)) return FALSE;
    step = "SSAA front";
    // After rotating the chain the right taps are still green or blue.
    // Only the left taps take the white foreground and logarithmic W.
    grRenderBuffer(FRONT);
    if (aux) {
        grDepthBufferMode(2);
        grDepthMask(TRUE);
    }
    ss_quad(32.5f, 0xffffff, 49152, .25f);
    grRenderBuffer(BACK);
    WORD edge = five ? (aux ? 0xc3f0 : 0xc21f) : (aux ? 0x87f0 : 0x841f);
    if (!page_word3(FRONT, 32, 24, edge)) return FALSE;
    if (aux) {
        if (!page_word3(AUX_BUFFER, 31, 24, 8192) || !page_word3(AUX_BUFFER, 33, 24, 32768)) return FALSE;
        grDepthMask(FALSE);
        grDepthBufferMode(0);
    }
    return TRUE;
}

static BOOL ss_edges32(BOOL aux)
{
    FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
    FuncExt3 func = (FuncExt3)grGetProcAddress("grStencilFuncExt");
    WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
    OpExt3 op = (OpExt3)grGetProcAddress("grStencilOpExt");
    step = "SSAA ARGB format";
    int bits[4] = {0};
    if (!clear || !func || !write || !op || grGet(2, 16, bits) != 16 ||
        bits[0] != 8 || bits[1] != 8 || bits[2] != 8 || bits[3] != 8 ||
        grGet(1, 4, bits) != 4 || bits[0] != (aux ? 32 : 0)) return FALSE;
    grColorMask(TRUE, TRUE);
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grAlphaBlendFunction(4, 0, 4, 0);
    grDepthMask(aux);
    grDepthBufferMode(aux);
    grDepthBufferFunction(1);
    if (aux) {
        grEnable(7);
        write(255);
        func(7, 0xa5, 255);
        op(0, 0, 2);
        clear(0xff, 0, 0x445566, 0x18);
    } else grBufferClear(0xff, 0, 0);
    ss_quad(32.5f, 0xff0000, 0x123456, 1);
    step = "SSAA ARGB edge";
    if (!rgba_pixel(BACK, 31, 24, 0xffff0000) || !rgba_pixel(BACK, 32, 24, 0x80800080) ||
        !rgba_pixel(BACK, 33, 24, 0x000000ff)) return FALSE;
    if (aux) {
        step = "SSAA D24S8";
        // Sample 0 is to the right of the edge on all three grids.
        if (!rgba_pixel(AUX_BUFFER, 31, 24, 0xa5123456) ||
            !rgba_pixel(AUX_BUFFER, 32, 24, 0x18445566) ||
            !rgba_pixel(AUX_BUFFER, 33, 24, 0x18445566)) return FALSE;
        Mapping2 view = {.size = sizeof view};
        if (!grLfbLock(WRITE_BUFFER, BACK, 0xff, 0, FALSE, &view) ||
            view.format != 5 || view.stride < 4*width) return FALSE;
        ((DWORD *)((BYTE *)view.pixels + 24*view.stride))[31] = 0x4f765432;
        if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
        // A Z32 write updates every depth without copying stencil
        // between samples. Only the blue taps should pass EQUAL.
        DWORD z = 0x33445599;
        step = "SSAA Z32";
        if (!grLfbWriteRegion(AUX_BUFFER, 32, 24, 8, 1, 1, FALSE, 4, &z) ||
            !rgba_pixel(AUX_BUFFER, 32, 24, 0x18334455)) return FALSE;
        func(2, 0x18, 255);
        op(0, 0, 0);
        ss_quad(65.f, 0x00ff00, 0x102030, 1);
        step = "SSAA stencil reload";
        if (!rgba_pixel(BACK, 31, 24, 0x4f765432) || !rgba_pixel(BACK, 32, 24, 0xff808000) ||
            !rgba_pixel(BACK, 33, 24, 0xff00ff00)) return FALSE;
        grDisable(7);
        grDepthMask(FALSE);
        grDepthBufferMode(0);
    }
    grBufferSwap(0);
    ++frames;
    step = "SSAA ARGB swap";
    if (!rgba_pixel(FRONT, 32, 24, aux ? 0xff808000 : 0x80800080)) return FALSE;
    grRenderBuffer(FRONT);
    ss_quad(32.5f, 0xffffff, 0, 1);
    grRenderBuffer(BACK);
    step = "SSAA ARGB front";
    return rgba_pixel(FRONT, 32, 24, aux ? 0xff80ff80 : 0x808080ff);
}

static BOOL ss_chart(BOOL aux)
{
    unsigned h = width * 3/4;
    BOOL five = ss_a1_test;
    WORD red = five ? 0xfc00 : 0xf800;
    WORD rb = five ? 0xc010 : 0x8010;
    if (!(ss_a8_test ? ss_edges32(aux) : ss_edges16(aux))) return FALSE;
    step = "SSAA texture";
    WORD texels[4] = {0xfc00, 0x801f, 0xfc00, 0x801f};
    Texture2 map = {LOD_2, LOD_2, SQUARE, ARGB1555, texels};
    grTexDownloadMipMap(0, 0, 3, &map);
    grTexSource(0, 0, 3, &map);
    grColorCombine(3, 1, 0, 1, FALSE);
    grAlphaCombine(3, 8, 1, 1, FALSE);
    grTexFilterMode(0, 0, 0);
    grBufferClear(0, 0, 0);
    ss_quad(65.f, 0xffffff, 0, 1);
    if (ss_a8_test) {
        if (!rgba_pixel(BACK, 31, 24, 0xffff0000) || !rgba_pixel(BACK, 32, 24, 0xff800080) ||
            !rgba_pixel(BACK, 33, 24, 0xff0000ff)) return FALSE;
    } else if (!page_word3(BACK, 31, 24, red) || !page_word3(BACK, 32, 24, rb) ||
               !page_word3(BACK, 33, 24, five ? 0x801f : 0x001f)) return FALSE;
    grBufferSwap(0);
    ++frames;
    step = "SSAA diagonal";
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grBufferClear(ss_a8_test ? 0x0020ff : five ? 0x0040ff : 0x0000ff, 0, 0);
    static Vertex2 p[3];
    // Distinguish 1/2, 1/4 and 3/8 coverage. On the H5 grid the
    // diagonal includes taps 2, 5 and 6, but excludes tap 7.
    float extent = (float)h - (ss8_test ? .1875f : ss4_test ? .375f : 0.f);
    for (unsigned i = 0; i < 3; ++i) {
        p[i].x = i == 1 ? extent : 0;
        p[i].y = i == 2 ? extent : 0;
        p[i].r = p[i].a = 255;
        p[i].oow = 1;
    }
#ifdef RS_GLIDE_HOLD
    if (width == 1024) SetCursor(NULL);
#endif
    grDrawTriangle(p, p+1, p+2);
    grBufferSwap(0);
    ++frames;
    if (ss_a8_test) {
        DWORD edge = ss8_test ? 0x6060149f : ss4_test ? 0x404018bf : 0x80801080;
        return rgba_pixel(FRONT, h-18, 16, 0xffff0000) && rgba_pixel(FRONT, h-17, 16, edge) &&
               rgba_pixel(FRONT, h-16, 16, 0x000020ff);
    }
    WORD edge = ss8_test ? (five ? 0x30b3 : 0x6013) :
                ss4_test ? (five ? 0x20d7 : 0x4017) : (five ? 0xc090 : rb);
    return page_word3(FRONT, h-18, 16, red) && page_word3(FRONT, h-17, 16, edge) &&
           page_word3(FRONT, h-16, 16, five ? 0x011f : 0x001f);
}

static BOOL ss_screens(HWND window)
{
    static const unsigned modes[] = {7, 8, 12}, widths[] = {640, 800, 1024};
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    SampleMask3 mask = (SampleMask3)grGetProcAddress("grTBufferWriteMaskExt");
    int bits;
    unsigned format = ss_a8_test ? 8 : ss_a1_test ? 7 : 6;
    unsigned query = ss_a8_test ? RS8_GLIDE_SS2A8_QUERY :
                     ss_a1_test ? RS8_GLIDE_SS2A1_QUERY : RS8_GLIDE_SS2_QUERY;
    int reply = ss_a8_test ? RS8_GLIDE_SS2A8_REPLY :
                ss_a1_test ? RS8_GLIDE_SS2A1_REPLY : RS8_GLIDE_SS2_REPLY;
    if (ss8_test) {
        format += 6;
        if (grGet(RS8_GLIDE_SS8_QUERY, 4, &bits) != 4 || bits != RS8_GLIDE_SS8_REPLY) {
            missing_extension = "8x SSAA";
            return FALSE;
        }
    } else if (ss4_test) {
        format += 3;
        if (grGet(RS8_GLIDE_SS4_QUERY, 4, &bits) != 4 || bits != RS8_GLIDE_SS4_REPLY) {
            missing_extension = "4x SSAA";
            return FALSE;
        }
    }
    if (!open || !mask || grGet(query, 4, &bits) != 4 || bits != reply) {
        missing_extension = ss_a8_test ? "2x ARGB8888" : ss_a1_test ? "2x ARGB1555" : "2x RGB565";
        return FALSE;
    }
    for (unsigned i = 0; i < 3; ++i) {
        width = widths[i];
        step = "SSAA open";
        unsigned context = open(window, modes[i], 0, 0, 0, format, i == 1 ? 3 : 2, i != 0);
        if (!context || !setup3(context) || open(window, modes[i], 0, 0, 0, 0xff, 2, 0)) return FALSE;
        if (ss4_test || ss8_test) {
            if (!ss_masks(mask)) return FALSE;
        } else mask(0); // H5 ignores the mask with fewer than four samples.
        if (!ss_chart(i != 0)) return FALSE;
        if (i == 2) hold_screen();
        if (!grSstWinClose(context)) return FALSE;
    }
    return TRUE;
}

// Draw on opaque green. The first two triples select ADD, SUB and
// REVSUB for red and blue sources. The row selects the alpha op.
static BOOL blend_screens16(HWND window)
{
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    BlendExt3 blend = (BlendExt3)grGetProcAddress("grAlphaBlendFunctionExt");
    int reply;
    if (!open || !blend || grGet(RS8_GLIDE_EQ_QUERY, 4, &reply) != 4 || reply != RS8_GLIDE_EQ_REPLY) {
        missing_extension = "H5 16-bit blend";
        return FALSE;
    }
    // Retain a pre-open extension string across eight context changes.
    const char *initial = grGetString(0xa0);
    char before[256];
    step = "PIXEXT before open";
    if (!initial || lstrlenA(initial) >= (int)sizeof before || !has_extension("PIXEXT")) return FALSE;
    lstrcpyA(before, initial);
    width = 640;
    for (unsigned i = 0; i < 8; ++i) {
        BOOL five = i & 1;
        unsigned format = 3 + 3*(i/2) + five;
        step = "H5 blend open";
        unsigned context = open(window, 7, 0, 0, 0, format, 2, 1);
        if (!context || !setup3(context)) return FALSE;
        step = "PIXEXT after open";
        if (!has_extension("PIXEXT") || lstrcmpA(initial, before)) return FALSE;
        grDepthBufferMode(0);
        grDepthMask(FALSE);
        grDitherMode(0);
        grColorMask(TRUE, TRUE);
        grColorCombine(1, 0, 0, 0, FALSE);
        grAlphaCombine(1, 0, 0, 0, FALSE);
        WORD expected[3][8];
        for (unsigned pass = 0; pass < 2; ++pass) {
            step = pass ? "H5 triangle blend" : "H5 LFB blend";
            grBufferClear(0x00ff00, 255, 0);
            for (unsigned a = 0; a < 3; ++a) for (unsigned x = 0; x < 8; ++x) {
                unsigned c = x % 3;
                DWORD color = x < 3 ? 0x40ff0000 : x < 6 ? 0xc00000ff : 0x40a00000;
                unsigned alpha = a == 0 ? 255 : a == 1 ? 0 : 255 - (color >> 24);
                WORD fg = x < 3 ? (five ? 0x7c00 : 0xf800) : 31;
                WORD bg = five ? 0x03e0 : 0x07e0;
                WORD rgb = c == 0 ? fg | bg : c == 1 ? fg : bg;
                if (x < 6) {
                    blend(4, 4, c, 4, 4, a);
                    if (x == 2) {
                        BYTE saved[512];
                        grGlideGetState(saved);
                        grAlphaBlendFunction(4, 0, 4, 0);
                        grGlideSetState(saved);
                    }
                } else if (x == 6) {
                    blend(8, 9, 0, 4, 4, a);
                    rgb = five ? 0x3000 : 0x6000;
                } else {
                    // The original function must also restore both ADD ops.
                    blend(4, 4, 2, 4, 4, 2);
                    grAlphaBlendFunction(4, 0, 4, 0);
                    color = 0xff4078b8;
                    rgb = five ? 0x21f7 : 0x43d7;
                    alpha = 255;
                }
                expected[a][x] = rgb | (five && alpha >= 128 ? 0x8000 : 0);
                if (!pass) {
                    if (!grLfbWriteRegion(BACK, x, a, 5, 1, 1, TRUE, 4, &color) ||
                        !page_word3(BACK, x, a, expected[a][x]) ||
                        (!five && !page_word3(AUX_BUFFER, x, a, (WORD)alpha))) return FALSE;
                } else rectangle3(x, a, color);
            }
        }
        if (i == 7) SetCursor(NULL);
        grBufferSwap(2);
        ++frames;
        step = "H5 blend readback";
        static WORD rows[16][640];
        for (unsigned top = 0; top < 480; top += 16) {
            if (!grLfbReadRegion(FRONT, 0, top, 640, 16, sizeof rows[0], rows)) return FALSE;
            for (unsigned j = 0; j < 16; ++j) for (unsigned x = 0; x < 640; ++x) {
                WORD word = expected[(top+j)/160][x/80];
                if (rows[j][x] != word) {
                    failed_x = x; failed_y = top+j;
                    wanted = word; actual = rows[j][x];
                    return FALSE;
                }
                ++samples;
            }
        }
        if (i == 7) hold_screen();
        if (!grSstWinClose(context) || !has_extension("PIXEXT") || lstrcmpA(initial, before)) return FALSE;
    }
    return TRUE;
}
