/* Six managed texture formats, mip levels, indexed triangles and Z16.
 * Builds with LLVM-MinGW. Requires Direct3D 8 only when run.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d8.h>

int _fltused;
typedef IDirect3D8 *(WINAPI *Create8)(UINT);
typedef struct {
    float x, y, z, rhw;
    DWORD color;
    float u, v;
} TL;
typedef struct {
    float x, y, z, nx, ny, nz, u, v;
} Model;
typedef struct {
    Model base;
    float u, v;
} Dual;
enum { IMAGES = 6 };
static const D3DFORMAT formats[] = {
    D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A1R5G5B5,
    D3DFMT_A4R4G4B4, D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8
};
// Each 128x128 image has an eight-level managed mip chain. Display
// colour at levels zero and two and replicate alpha at level one.
static const struct {
    D3DFORMAT format;
    unsigned bytes, raw[3], rgb[3];
} channel8[] = {
    {D3DFMT_A8,       1, {0x40, 0x71, 0x82},       {0, 0x717171, 0}},
    {D3DFMT_L8,       1, {0x25, 0x32, 0x94},       {0x252525, 0xffffff, 0x949494}},
    {D3DFMT_A4L4,     1, {0x51, 0x87, 0xda},       {0x111111, 0x888888, 0xaaaaaa}},
    {D3DFMT_A8L8,     2, {0x4433, 0xbecd, 0x80dc}, {0x333333, 0xbebebe, 0xdcdcdc}},
    {D3DFMT_X4R4G4B4, 2, {0x0312, 0x0413, 0x81fa}, {0x331122, 0xffffff, 0x11ffaa}},
    {D3DFMT_R3G3B2,   1, {0x4d, 0x18, 0xae},       {0x496d55, 0xffffff, 0xb66daa}},
    {D3DFMT_A8R3G3B2, 2, {0x664d, 0x5218, 0x73ae}, {0x496d55, 0x525252, 0xb66daa}}
};
static BOOL channel_test, lod_test, aniso_test, aniso16, cube_aniso, wrap_test, edge_test, project_test, dynamic_test;
enum { SIDE = 4, ROW = SIDE + 1, VERTICES = ROW * ROW, TRIANGLES = 2 * SIDE * SIDE };
static const DWORD colors[] = {0xf800, 0x07e0, 0x001f, 0xffe0, 0xf81f, 0x07ff};
static const char *operation;
// Deliberately choose values that a RGB565 round trip cannot reproduce.
static const DWORD exact_rgb[IMAGES] = {0x123456, 0xabcde1, 0x987654, 0x030507, 0x81d435, 0xfaf4f8};
static BOOL exact_color, skin, state_test, keep_test;
static BOOL buffered, small, transform, dual, effects, triple, compressed, software, large_map, color_only;
#ifdef RS8_DDI9
static BOOL dxt_tail;
#else
enum { dxt_tail = FALSE };
#endif
static HWND window;
static IDirect3DDevice8 *dev;
static IDirect3DTexture8 *images[IMAGES];
static IDirect3DSurface8 *back;
static D3DPRESENT_PARAMETERS pp;
static unsigned tests, samples, expected, actual, width, height, bits;
static HRESULT hr;
#define TRY(name, expression) do { operation = name; hr = (expression); if (FAILED(hr)) return FALSE; } while (0)

// A request for the full chain can still yield a single level. Some
// early runtimes do not reject an out-of-range LockRect cleanly.
static BOOL check_levels(IDirect3DTexture8 *image, unsigned levels)
{
    unsigned count = image ? IDirect3DTexture8_GetLevelCount(image) : 0;
    if (count == levels) return TRUE;
    operation = "Texture level count";
    expected = levels;
    actual = count;
    hr = E_FAIL;
    return FALSE;
}

static BOOL lock_texture(IDirect3DTexture8 *image, unsigned level, D3DLOCKED_RECT *lock,
                         unsigned row_bytes, unsigned rows, unsigned alignment)
{
    TRY("Lock texture", IDirect3DTexture8_LockRect(image, level, lock, NULL, 0));
    if (lock->pBits && lock->Pitch >= (int)row_bytes && !(lock->Pitch & (alignment - 1)) &&
        (unsigned)lock->Pitch <= 0x7fffffff / rows) return TRUE;
    IDirect3DTexture8_UnlockRect(image, level);
    operation = "Texture row pitch";
    hr = E_FAIL;
    return FALSE;
}

#include "effects.h"
#include "info.h"
#include "compressed.h"
#include "program.h"
#include "pixel.h"
#include "target.h"
#include "states.h"

static DWORD texel(unsigned image, unsigned level)
{
    unsigned rgb = colors[(image + level) % IMAGES];
    unsigned r = (rgb >> 11) & 1, g = (rgb >> 5) & 1, b = rgb & 1;
    switch (image) {
    case 0: return rgb;
    case 1:
    case 2: return 0x8000 | (0x7c00 * r) | (0x03e0 * g) | (31 * b);
    case 3: return 0xf000 | (0x0f00 * r) | (0x00f0 * g) | (15 * b);
    default: return 0xff000000 | (0xff0000 * r) | (0xff00 * g) | (255 * b);
    }
}

static unsigned channel_index(unsigned slot)
{
    return slot + (slot == IMAGES - 1 && bits == 32);
}

// Reuse each bound texture across three frames. Discard changes the
// entire image. A later, inset update must preserve its new border.
static BOOL update_dynamic(unsigned level)
{
    const RECT inset = {32, 32, 96, 96};
    for (unsigned n = 0; n < IMAGES; ++n) {
        unsigned bytes = n < 4 ? 2 : 4;
        for (unsigned pass = 0; pass < 2; ++pass) {
            unsigned side = pass ? 64 : 128;
            D3DLOCKED_RECT rect;
            TRY("Dynamic lock", IDirect3DTexture8_LockRect(images[n], 0, &rect,
                pass ? &inset : NULL, pass ? 0 : D3DLOCK_DISCARD));
            if (!rect.pBits || rect.Pitch < (int)(side * bytes) || (rect.Pitch & (bytes - 1)) ||
                (unsigned)rect.Pitch > 0x7fffffff / side) {
                IDirect3DTexture8_UnlockRect(images[n], 0);
                operation = "Dynamic pitch";
                hr = E_FAIL;
                return FALSE;
            }
            DWORD value = texel(n, level + (pass ? 0 : 3));
            for (unsigned y = 0; y < side; ++y) {
                BYTE *row = (BYTE *)rect.pBits + y * rect.Pitch;
                if (bytes == 2) for (unsigned x = 0; x < side; ++x) ((WORD *)row)[x] = (WORD)value;
                else for (unsigned x = 0; x < side; ++x) ((DWORD *)row)[x] = value;
            }
            TRY("Dynamic unlock", IDirect3DTexture8_UnlockRect(images[n], 0));
        }
    }
    return TRUE;
}

static BOOL textures(void)
{
    if (dynamic_test) {
        D3DCAPS8 caps;
        TRY("Dynamic textures", IDirect3DDevice8_GetDeviceCaps(dev, &caps));
        if (!(caps.Caps2 & D3DCAPS2_DYNAMICTEXTURES)) {
            hr = D3DERR_NOTAVAILABLE;
            return FALSE;
        }
    }
    for (unsigned n = 0; n < IMAGES; n++) {
        unsigned k = channel_index(n);
        D3DFORMAT format = channel_test ? channel8[k].format : formats[n];
        if (dynamic_test) {
            TRY("Dynamic texture", IDirect3DDevice8_CreateTexture(dev, 128, 128, 1, D3DUSAGE_DYNAMIC,
                                                                  format, D3DPOOL_DEFAULT, images + n));
            if (!check_levels(images[n], 1)) return FALSE;
            continue;
        }
        unsigned w = edge_test ? (n & 1 ? 4 : 4096) : 128;
        unsigned h = edge_test ? (n & 1 ? 4096 : 4) : 128;
        unsigned levels = edge_test ? 13 : 8;
        TRY("CreateTexture", IDirect3DDevice8_CreateTexture(dev, w, h, 0, 0, format,
                                                            D3DPOOL_MANAGED, images + n));
        if (!check_levels(images[n], levels)) return FALSE;
        unsigned bytes = channel_test ? channel8[k].bytes : n < 4 ? 2 : 4;
        for (unsigned level = 0; level < levels; level++) {
            D3DLOCKED_RECT rect;
            if (!lock_texture(images[n], level, &rect, w * bytes, h, bytes)) return FALSE;
            DWORD value = channel_test ? (level < 3 ? channel8[k].raw[level] : 0x5a5a) : texel(n, level);
            if (edge_test) value = texel(n, level == 0 ? 0 : level == 11 ? 1 : level == 12 ? 2 : 4);
            for (unsigned y = 0; y < h; y++) {
                BYTE *row = (BYTE *)rect.pBits + y * rect.Pitch;
                if (bytes == 1) for (unsigned x = 0; x < w; x++) row[x] = (BYTE)value;
                else if (bytes == 2) for (unsigned x = 0; x < w; x++) ((WORD *)row)[x] = (WORD)value;
                else for (unsigned x = 0; x < w; x++) ((DWORD *)row)[x] = value;
            }
            TRY("Unlock texture", IDirect3DTexture8_UnlockRect(images[n], level));
            if (w > 1) w >>= 1;
            if (h > 1) h >>= 1;
        }
    }
    return TRUE;
}

// The fixed-function combiner may still process a stage whose
// arguments are all present without a bound image. Leave stage 0,
// stage 1, then both outer stages without an image.
static BOOL color_stages(unsigned level)
{
    for (unsigned i = 0; i <= level; ++i) {
        DWORD op = D3DTOP_SELECTARG1, arg = D3DTA_TFACTOR;
        if (level == 1) {
            if (!i) arg = D3DTA_TEXTURE;
            else op = D3DTOP_ADD;
        } else if (level == 2 && i) {
            if (i == 1) { op = D3DTOP_MODULATE; arg = D3DTA_TEXTURE; }
            else arg = D3DTA_CURRENT | D3DTA_COMPLEMENT;
        }
        TRY("UV set", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_TEXCOORDINDEX, 0));
        TRY("Mip", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_MIPFILTER, D3DTEXF_POINT));
        TRY("Color operation", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_COLOROP, op));
        TRY("Color input", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_COLORARG1, arg));
        TRY("Previous color", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_COLORARG2, D3DTA_CURRENT));
        TRY("Alpha operation", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
        TRY("Previous alpha", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_ALPHAARG1, D3DTA_CURRENT));
    }
    return TRUE;
}

static unsigned left(unsigned n) { return width / 2 - 144 + n % 3 * 112; }
static unsigned top(unsigned n) { return height / 2 - 88 + n / 3 * 112; }

// Exercise ordinary VB and IB draws as well as the UP calls in the
// other modes. Each tile owns a distinct slot for the entire scene.
// Pad both arrays so using the stream base as the first element fails.
static IDirect3DVertexBuffer8 *vb;
static IDirect3DIndexBuffer8 *ib;
enum { BASE = 5, MINIMUM = 3, START = 3, CORNERS = TRIANGLES * 3,
       VB_SLOT = BASE + MINIMUM + CORNERS, IB_SLOT = START + CORNERS };

static BOOL buffers(void)
{
    DWORD fvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
    TRY("Create VB", IDirect3DDevice8_CreateVertexBuffer(dev, IMAGES * 2 * VB_SLOT * sizeof(Model),
        0, fvf, D3DPOOL_SYSTEMMEM, &vb));
    TRY("Create IB", IDirect3DDevice8_CreateIndexBuffer(dev, IMAGES * 2 * IB_SLOT * sizeof(WORD),
        0, D3DFMT_INDEX16, D3DPOOL_SYSTEMMEM, &ib));
    return TRUE;
}

static BOOL buffered_tile(unsigned slot, unsigned level, const Model *vertices, const WORD *indices)
{
    BOOL indexed = !level || (level == 2 && (slot & 2));
    unsigned base = VB_SLOT * slot + BASE, first = base + MINIMUM, begin = IB_SLOT * slot + START;
    BYTE *dst;
    TRY("Lock VB", IDirect3DVertexBuffer8_Lock(vb, first * sizeof(Model),
        (indexed ? VERTICES : CORNERS) * sizeof(Model), &dst, 0));
    for (unsigned i = 0; i < (indexed ? VERTICES : CORNERS); ++i)
        ((Model *)dst)[i] = vertices[indexed ? i : indices[i]];
    TRY("Unlock VB", IDirect3DVertexBuffer8_Unlock(vb));
    TRY("Stream", IDirect3DDevice8_SetStreamSource(dev, 0, vb, sizeof(Model)));
    if (indexed) {
        TRY("Lock IB", IDirect3DIndexBuffer8_Lock(ib, begin * sizeof(WORD), CORNERS * sizeof(WORD), &dst, 0));
        for (unsigned i = 0; i < CORNERS; ++i) ((WORD *)dst)[i] = indices[i] + MINIMUM;
        TRY("Unlock IB", IDirect3DIndexBuffer8_Unlock(ib));
        TRY("Indices", IDirect3DDevice8_SetIndices(dev, ib, base));
        TRY("Indexed VB", IDirect3DDevice8_DrawIndexedPrimitive(dev, D3DPT_TRIANGLELIST, MINIMUM, VERTICES,
                                                               begin, TRIANGLES));
    } else {
        TRY("Draw VB", IDirect3DDevice8_DrawPrimitive(dev, D3DPT_TRIANGLELIST, first, TRIANGLES));
    }
    return TRUE;
}

// Each successive matrix translates the mesh by another width/16.
// Undo that shift in the input, using weights that alternate on the
// grid. The normal hardware T&L image is therefore the pixel oracle.
static BOOL skin_tile(unsigned fields, const Model *model, const WORD *indices)
{
    static float data[11*VERTICES];
    static const DWORD kinds[] = {D3DFVF_XYZB1, D3DFVF_XYZB2, D3DFVF_XYZB3};
    unsigned step = 8 + fields;
    for (unsigned i = 0; i < VERTICES; ++i) {
        float *p = data + step*i;
        const Model *m = model+i;
        float weight = 1, offset = 0;
        for (unsigned j = 0; j < fields; ++j) {
            float w = j ? .125f : (i & 1) ? .5f : .25f;
            p[3+j] = w;
            weight -= w;
            offset += w * (float)j;
        }
        p[0] = m->x - (offset + weight * (float)fields) * ((float)width / 16.f);
        p[1] = m->y;
        p[2] = m->z;
        p += 3 + fields;
        p[0] = m->nx;
        p[1] = m->ny;
        p[2] = m->nz;
        p[3] = m->u;
        p[4] = m->v;
    }
    TRY("XYZB", IDirect3DDevice8_SetVertexShader(dev, kinds[fields-1] | D3DFVF_NORMAL | D3DFVF_TEX1));
    TRY("Vertex weights", IDirect3DDevice8_SetRenderState(dev, D3DRS_VERTEXBLEND, fields));
    TRY("Weighted draw", IDirect3DDevice8_DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST,
        0, VERTICES, TRIANGLES, indices, D3DFMT_INDEX16, data, step * sizeof(float)));
    return TRUE;
}

static BOOL tile(unsigned n, unsigned level, BOOL behind)
{
    // A grid tests shared edges and produces a batch large enough for
    // the regular Metal path without special driver or host settings.
    TL v[VERTICES];
    Model model[VERTICES];
    Dual two[VERTICES];
    static DotVertex dot[VERTICES];
    BOOL vertex_dot = effects && !triple && !level && n >= IMAGES / 2;
    if (vertex_dot && !behind && n == IMAGES / 2 && !dot_source(TRUE)) return FALSE;
    WORD indices[TRIANGLES * 3];
    for (unsigned j = 0; j < VERTICES; j++) {
        unsigned x = j % ROW, y = j / ROW;
        if (x < SIDE && y < SIDE) {
            WORD *p = indices + (y * SIDE + x) * 6;
            p[0] = j;
            p[1] = p[4] = j + 1;
            p[2] = p[3] = j + ROW;
            p[5] = j + ROW + 1;
        }
        TL *p = v + j;
        p->x = (int)(left(n) + x * (64 / SIDE)) - .5f;
        p->y = (int)(top(n) + y * (64 / SIDE)) - .5f;
        p->z = behind ? .75f : .25f;
        p->rhw = 1;
        p->color = 0xffffffff;
        float scale = level == 0 ? .5f : level == 1 ? 1.f : 2.f;
        if (dynamic_test) scale = 1.f;
        // Across a 64-pixel tile this picks levels 7, 8 and 10 of the long axis.
        if (dxt_tail) scale = !level ? 8.f : level == 1 ? 16.f : 64.f;
        if (edge_test) scale = level == 0 ? 1.f / 64 : level == 1 ? 32.f : 64.f;
        if (lod_test && !level) scale = .125f; // 128 texels / 64 pixels at 1/8 scale, LOD -2
        p->u = (aniso_test ? (aniso16 ? 8.f : 4.f) : scale) * x / SIDE;
        p->v = (aniso_test ? .5f : scale) * y / SIDE;
        if (dxt_tail && bits == 32 && !level && n < 2) {
            // Keep the short coordinate negative across the whole tile.
            if (n) p->u -= 8.125f;
            else p->v -= 8.125f;
        }
        if (wrap_test) {
            // Six texels per pixel across the image, two across the
            // seam. Alternate directions on the shared indexed grid.
            p->u = (x & 1) ? .125f : .875f;
            p->v = (y & 1) ? .125f : .875f;
        }
        if (transform) model[j] = (Model){p->x, p->y, p->z, 0, 0, -1, p->u, p->v};
        if (dual) {
            float reverse = level == 0 ? 2.f : level == 1 ? 1.f : .5f;
            two[j] = (Dual){model[j], reverse * x / SIDE, reverse * y / SIDE};
            if (effects) two[j].u = two[j].v = .25f;
            if (triple) {
                unsigned k = (n + behind) % 3;
                float u = !level && k == 2 ? .75f : .25f;
                float v2 = !level && k == 1 ? .75f : .25f;
                dot[j] = (DotVertex){p->x, p->y, p->z, 0, 0, -1, 0xffffffff, 0,
                                     .75f, .75f, .75f, .25f, u, v2};
                if (large_map) {
                    float extent = level == 0 ? .0625f : level == 1 ? 32.f : 64.f;
                    dot[j].u0 = extent * x / SIDE;
                    dot[j].v0 = extent * y / SIDE;
                }
            } else if (vertex_dot)
                dot[j] = (DotVertex){p->x, p->y, p->z, 0, 0, -1, 0xff000000, 0xff000000 | normals[1][n],
                                     0, 0, p->u, p->v, .75f, .75f};
        }
    }
    // Leave both draws transparent when checking alpha rejection.
    unsigned index = compressed && transparent(n, level) ? n : (n + behind) % IMAGES;
    if (cube_test) return cube_tile((index + level) % IMAGES, model, indices);
    if (quad_test) for (unsigned i = 1; i < 4; ++i)
        TRY("Four textures", IDirect3DDevice8_SetTexture(dev, i, (IDirect3DBaseTexture8 *)images[(index + i) % IMAGES]));
    IDirect3DTexture8 *first = images[index], *second = images[(index + 1) % IMAGES];
    if (triple) {
        first = base_map;
        second = level ? delta[level - 1][index] : environment;
    } else if (effects) {
        first = level ? delta[level - 1][index] : dots[0][index];
        second = level || vertex_dot ? environment : dots[1][index];
    }
    if (color_only) {
        static const DWORD rgb[IMAGES] = {0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0xff00ff, 0x00ffff};
        DWORD factor = level == 2 ? 0xffff00ff : level == 1 ? 0xffff0000 : 0xff000000 | rgb[index];
        if (exact_color && bits == 32 && level == 0) factor = 0xff000000 | exact_rgb[index];
        TRY("Texture factor", IDirect3DDevice8_SetRenderState(dev, D3DRS_TEXTUREFACTOR, factor));
        TRY("Middle texture", IDirect3DDevice8_SetTexture(dev, 1, level == 2 ? (IDirect3DBaseTexture8 *)first : NULL));
        if (level != 1) first = NULL;
    }
    if (texture_target) {
        if (!paint_target((index + level) % IMAGES)) return FALSE;
        first = target_image;
    }
    TRY("SetTexture", IDirect3DDevice8_SetTexture(dev, 0, (IDirect3DBaseTexture8 *)first));
    if (dual) TRY("Texture 1", IDirect3DDevice8_SetTexture(dev, 1, (IDirect3DBaseTexture8 *)second));
    if (triple) TRY("Texture 2", IDirect3DDevice8_SetTexture(dev, 2, (IDirect3DBaseTexture8 *)environment));
    if ((effects || color_only) && !behind) {
        DWORD passes = 0;
        TRY(color_only ? "Validate color stages" : level == 2 ? "Validate BUMP+L" : level ? "Validate BUMP" : triple ? "Validate ADD" : "Validate DOT3",
            IDirect3DDevice8_ValidateDevice(dev, &passes));
        if (passes != 1) {
            operation = "Single-pass validation";
            hr = E_FAIL;
            return FALSE;
        }
    }
    const void *vertices = dual ? (const void *)two : transform ? (const void *)model : (const void *)v;
    unsigned stride = dual ? sizeof(Dual) : transform ? sizeof(Model) : sizeof(TL);
    if (triple || vertex_dot) {
        vertices = dot;
        stride = sizeof(DotVertex);
    }
    if (skin) return skin_tile(n % 3 + 1, model, indices);
    if (buffered) return buffered_tile(2 * n + !!behind, level, model, indices);
    TRY("Indexed draw", IDirect3DDevice8_DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST, 0, VERTICES, TRIANGLES,
                                                               indices, D3DFMT_INDEX16, vertices,
                                                               stride));
    return TRUE;
}

// Mix a CPU write with the ordinary HAL grid. Test three transitions:
// draw directly, clear only Z, then replace part of the pattern.
static unsigned stripe(unsigned level, unsigned y)
{
    unsigned i = level + (y & 1);
    return bits == 16 ? colors[i] : exact_rgb[i];
}

static BOOL write_stripes(unsigned level)
{
    D3DLOCKED_RECT lock;
    TRY("Get CPU target", IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    TRY("Lock CPU target", IDirect3DSurface8_LockRect(back, &lock, NULL, 0));
    unsigned bytes = bits / 8;
    if (!lock.pBits || lock.Pitch < (int)(width * bytes) || (lock.Pitch & (bytes - 1)) ||
        (unsigned)lock.Pitch > 0x7fffffff / height) {
        IDirect3DSurface8_UnlockRect(back);
        operation = "CPU target pitch";
        hr = E_FAIL;
        return FALSE;
    }
    for (unsigned y = 24; y < 56; ++y) {
        BYTE *row = (BYTE *)lock.pBits + y * lock.Pitch;
        for (unsigned x = 16; x < 80; ++x) {
            if (bits == 16) ((WORD *)row)[x] = (WORD)stripe(level, y);
            else ((DWORD *)row)[x] = stripe(level, y);
        }
    }
    TRY("Unlock CPU target", IDirect3DSurface8_UnlockRect(back));
    IDirect3DSurface8_Release(back);
    back = NULL;
    if (level == 1) {
        TRY("Clear only Z", IDirect3DDevice8_Clear(dev, 0, NULL, D3DCLEAR_ZBUFFER, 0, 1, 0));
    } else if (level == 2) {
        D3DRECT rect = {32, 24, 48, 56};
        TRY("Clear part", IDirect3DDevice8_Clear(dev, 1, &rect, D3DCLEAR_TARGET, 0xffffffff, 1, 0));
    }
    return TRUE;
}

static BOOL pixels(unsigned level)
{
    D3DLOCKED_RECT rect;
    TRY("Lock back buffer", IDirect3DSurface8_LockRect(back, &rect, NULL, D3DLOCK_READONLY));
    unsigned bytes = bits / 8;
    if (!rect.pBits || rect.Pitch < (int)(width * bytes) || (rect.Pitch & (bytes - 1)) ||
        (unsigned)rect.Pitch > 0x7fffffff / height) {
        IDirect3DSurface8_UnlockRect(back);
        operation = "Back buffer row pitch";
        hr = E_FAIL;
        return FALSE;
    }
    if (keep_test) for (unsigned y = 24; y < 56; ++y) {
        const BYTE *row = (BYTE *)rect.pBits + y * rect.Pitch;
        for (unsigned x = 16; x < 80; ++x) {
            expected = level == 2 && x >= 32 && x < 48 ? (bits == 16 ? 0xffff : 0xffffff) : stripe(level, y);
            actual = bits == 16 ? ((const WORD *)row)[x] : ((const DWORD *)row)[x] & 0xffffff;
            if (actual != expected) {
                IDirect3DSurface8_UnlockRect(back);
                operation = "Preserve CPU background";
                hr = E_FAIL;
                return FALSE;
            }
            samples++;
        }
    }
    for (unsigned n = 0; n < IMAGES; n++) {
        expected = colors[(n + level) % IMAGES];
        // U or V alone leaves the other axis at LOD 3. Both at LOD 1.
        if (wrap_test) expected = colors[(n + (level == 2 ? 1 : 3)) % IMAGES];
        if (aniso_test) expected = colors[(n + 2 - level) % IMAGES];
        if (cube_aniso) expected = colors[(n + level + 2*(2-level)) % IMAGES];
        if (lod_test) expected = colors[(n + (level == 0 ? 1 : level == 1 ? 0 : 4)) % IMAGES];
        if (compressed && transparent(n, level)) expected = 0xffff;
        if (quad_test) {
            // Fixed-function lighting modulates stage zero. The later
            // ADD may restore blue. The shader modulates its final color.
            if (!pixel_program && level == 2) expected &= 0xffe0;
            unsigned j = n + level;
            expected = ((expected & colors[(j + 1) % IMAGES]) | colors[(j + 2) % IMAGES]) & colors[(j + 3) % IMAGES];
        }
        if (pixel_program && !quad_test && !dependent && level == 1) expected &= 0xf81f;
        if (color_only) {
            if (level == 1) expected |= 0xf800;
            if (level == 2) expected = 0xffff ^ (expected & 0xf81f);
        } else if (transform && !compressed && level == 2 && (!quad_test || pixel_program)) expected &= 0xffe0; // Dim the blue lamp.
        if (dual) {
            // These texels use only full channels. Saturated add is
            // bitwise OR, and modulation is AND in RGB565.
            unsigned second = colors[(n + 1 + 2 - level) % IMAGES];
            expected = level == 1 ? expected & second : expected | second;
        }
        if (triple) expected = third_result(n, level);
        else if (effects) expected = effect_result(n, level);
        BOOL exact = exact_color && bits == 32 && level == 0;
        if (exact) expected = exact_rgb[n];
        if (channel_test) {
            DWORD c = channel8[channel_index(n)].rgb[level];
            exact = bits == 32;
            expected = exact ? c : (c >> 8 & 0xf800) | (c >> 5 & 0x7e0) | (c >> 3 & 31);
        }
        for (unsigned y = 0; y < 64; ++y) {
            const BYTE *row = (BYTE *)rect.pBits + (top(n) + y) * rect.Pitch;
            for (unsigned x = left(n); x < left(n) + 64; ++x) {
                if (dxt_tail && !level && !transparent(n, level)) {
                    // Both blocks of 8x2, and both rows of blocks of 2x8.
                    unsigned along = n & 1 ? y : x - left(n);
                    if (bits == 32 && n < 2) {
                        exact = TRUE;
                        expected = tail_color(along, n ? x - left(n) : y);
                    } else expected = colors[(n + ((along & 4) ? 3 : 0)) % IMAGES];
                }
                if (dynamic_test) {
                    BOOL inside = x - left(n) - 16 < 32 && y - 16 < 32;
                    expected = colors[(n + level + (inside ? 0 : 3)) % IMAGES];
                    if (level == 2) expected &= 0xffe0;
                }
                if (bits == 16) actual = ((const WORD *)row)[x];
                else {
                    DWORD c = ((const DWORD *)row)[x];
                    actual = exact ? c & 0xffffff : (c >> 8 & 0xf800) | (c >> 5 & 0x07e0) | (c >> 3 & 31);
                }
                if (actual != expected) {
                    IDirect3DSurface8_UnlockRect(back);
                    operation = exact ? "X8R8G8B8 comparison" : "RGB565 comparison";
                    hr = E_FAIL;
                    return FALSE;
                }
                samples++;
            }
        }
    }
    TRY("Unlock back buffer", IDirect3DSurface8_UnlockRect(back));
    return TRUE;
}

static BOOL lighting(unsigned level)
{
    static D3DLIGHT8 light;
    static D3DMATERIAL8 material;
    static D3DMATRIX world;
    world._11 = 2.f / (float)width;
    world._22 = -2.f / (float)height;
    world._33 = world._44 = world._42 = 1;
    world._41 = -1;
    light.Type = D3DLIGHT_DIRECTIONAL;
    light.Diffuse.r = light.Diffuse.g = light.Diffuse.a = 1;
    light.Diffuse.b = level == 2 && !compressed ? 0.f : 1.f;
    light.Direction.z = 1;
    material.Diffuse.r = material.Diffuse.g = material.Diffuse.b = material.Diffuse.a = 1;
    TRY("World matrix", IDirect3DDevice8_SetTransform(dev, D3DTS_WORLD, &world));
    if (skin) {
        for (unsigned i = 1; i < 4; ++i) {
            world._41 = -1 + (float)i * .125f;
            TRY("Blending matrix", IDirect3DDevice8_SetTransform(dev, D3DTS_WORLDMATRIX(i), &world));
        }
    }
    TRY("Material", IDirect3DDevice8_SetMaterial(dev, &material));
    if (!dual && !compressed && level) {
        // Sum eight equal lamps. Replacing an enabled handle also checks
        // that the compact array and each indexed source stay in sync.
        if (level == 2) TRY("Light disable", IDirect3DDevice8_LightEnable(dev, 3, FALSE));
        light.Diffuse.r = light.Diffuse.g = .125f;
        light.Diffuse.b = level == 2 ? 0.f : .125f;
        for (unsigned i = 0; i < 8; ++i) {
            // Exercise sparse light numbers independently of the active count.
            static const DWORD slots[] = {0, 1, 255, 3, 256, 257, 511, 512};
            DWORD slot = level == 2 && i == 3 ? 513 : slots[i];
            TRY("Eight lights", IDirect3DDevice8_SetLight(dev, slot, &light));
            TRY("Eight enables", IDirect3DDevice8_LightEnable(dev, slot, TRUE));
        }
        return TRUE;
    }
    TRY("Directional light", IDirect3DDevice8_SetLight(dev, 3, &light));
    TRY("Light enable", IDirect3DDevice8_LightEnable(dev, 3, TRUE));
    return TRUE;
}

#include "../scanout.h"
#include "../lockz.h"
#include "../depth24.h"
#include "../world-palette.h"
#include "../world-tween.h"
#include "../texture-blend.h"
#include "../pixel-fog.h"
#include "../lines.h"
#include "../test-window.h"
#include "../samples.h"

static BOOL mode(IDirect3D8 *api)
{
    pp.BackBufferWidth = width;
    pp.BackBufferHeight = height;
    pp.BackBufferFormat = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
    pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    if (scanout) pp.FullScreen_PresentationInterval = intervals[scan_mode()];
    pp.hDeviceWindow = window;
    pp.Windowed = FALSE;
    pp.EnableAutoDepthStencil = TRUE;
    if (lockz && !check_z_formats(api, pp.BackBufferFormat)) return FALSE;
    if (depth24 && !check_packed_format(api, pp.BackBufferFormat, D3DFMT_D24X8)) return FALSE;
    pp.AutoDepthStencilFormat = depth24 ? D3DFMT_D24X8 : lockz ? D3DFMT_D16_LOCKABLE :
                                D3DFMT_D16;
    pp.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
    TRY("CreateDevice", IDirect3D8_CreateDevice(api, 0, D3DDEVTYPE_HAL, window,
        transform && !software ? D3DCREATE_HARDWARE_VERTEXPROCESSING : D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev));
    if (scanout && !check_scanout()) return FALSE;
    if (lockz && !check_lockz()) return FALSE;
    if (depth24 && !check_depth24()) return FALSE;
    if (palette_test && !check_palette()) return FALSE;
    if (tween_test && !check_tween()) return FALSE;
    if ((texblend_test || texargs_test || premod_test) && !check_texblend()) return FALSE;
    if (pixel_fog_test && !check_pixel_fog()) return FALSE;
    if (line_test && !check_lines()) return FALSE;
    if (skin) {
        D3DCAPS8 caps;
        TRY("Blending caps", IDirect3DDevice8_GetDeviceCaps(dev, &caps));
        if (caps.MaxVertexBlendMatrices < 4) {
            operation = "Four world matrices";
            hr = E_FAIL;
            return FALSE;
        }
    }
    if (buffered && !buffers()) return FALSE;
    if (texture_target && !setup_target()) return FALSE;
    if (!texture_target && !cube_test && !pixel_program && !color_only && !buffered && (large_map || software) && !effect_caps(api)) return FALSE;
    if (compressed) {
        if (!compressed_textures(api)) return FALSE;
    } else if (!texture_target && !cube_test && (effects ? !effect_textures() : !textures())) return FALSE;
    TRY("FVF", IDirect3DDevice8_SetVertexShader(dev, (dual ? D3DFVF_TEX2 : D3DFVF_TEX1) |
        (transform ? D3DFVF_XYZ | D3DFVF_NORMAL : D3DFVF_XYZRHW | D3DFVF_DIFFUSE)));
    if (programmable && !setup_program(api)) return FALSE;
    if ((pixel_program || quad_test || cube_test) && !setup_pixel(api)) return FALSE;
    TRY("Lighting", IDirect3DDevice8_SetRenderState(dev, D3DRS_LIGHTING, transform && !programmable));
    TRY("Cull", IDirect3DDevice8_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("Z test", IDirect3DDevice8_SetRenderState(dev, D3DRS_ZENABLE, TRUE));
    if (project_test) {
        D3DCAPS8 caps;
        TRY("Projection caps", IDirect3DDevice8_GetDeviceCaps(dev, &caps));
        if (!(caps.TextureCaps & D3DPTEXTURECAPS_PROJECTED)) {
            hr = D3DERR_NOTAVAILABLE;
            return FALSE;
        }
    }
    if (edge_test) {
        D3DCAPS8 caps;
        TRY("4096 texture caps", IDirect3DDevice8_GetDeviceCaps(dev, &caps));
        if (caps.MaxTextureWidth < 4096 || caps.MaxTextureHeight < 4096 ||
            caps.MaxTextureAspectRatio < 4096 || caps.MaxTextureRepeat < 8192) {
            hr = D3DERR_NOTAVAILABLE;
            return FALSE;
        }
    }
    TRY("Mip selection", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MIPFILTER, D3DTEXF_POINT));
    if (lod_test) {
        D3DCAPS8 caps;
        TRY("LOD caps", IDirect3DDevice8_GetDeviceCaps(dev, &caps));
        if (!(caps.RasterCaps & D3DPRASTERCAPS_MIPMAPLODBIAS)) {
            hr = D3DERR_NOTAVAILABLE;
            return FALSE;
        }
    }
    if (aniso_test || cube_aniso) {
        D3DCAPS8 caps;
        TRY("Anisotropy caps", IDirect3DDevice8_GetDeviceCaps(dev, &caps));
        if (!(caps.RasterCaps & D3DPRASTERCAPS_ANISOTROPY) ||
            !(caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) || caps.MaxAnisotropy < 8 ||
            (cube_aniso && (!(caps.CubeTextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) ||
                            !(caps.TextureCaps & D3DPTEXTURECAPS_MIPCUBEMAP) || caps.MaxAnisotropy < 16))) {
            hr = D3DERR_NOTAVAILABLE;
            return FALSE;
        }
        aniso16 = caps.MaxAnisotropy >= 16;
        TRY("Anisotropic minification", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MINFILTER,
                                                                              D3DTEXF_ANISOTROPIC));
    }
    for (unsigned level = 0; level < 3; level++) {
        if (dynamic_test && !update_dynamic(level)) return FALSE;
        if (wrap_test)
            TRY("Wrap U/V", IDirect3DDevice8_SetRenderState(dev, D3DRS_WRAP0, level + 1));
        if (project_test) {
            // The texture matrix scales both coordinates and the homogeneous
            // component. Every post-divide footprint must remain unchanged.
            float q = (float)(2u << level);
            D3DMATRIX matrix = {.m = {{q,0,0,0},{0,q,0,0},{0,0,q,q},{0,0,0,1}}};
            TRY("Texture matrix", IDirect3DDevice8_SetTransform(dev, D3DTS_TEXTURE0, &matrix));
            DWORD count = level == 1 ? D3DTTFF_COUNT4 : D3DTTFF_COUNT3;
            TRY("Projected mip", IDirect3DDevice8_SetTextureStageState(dev, 0,
                D3DTSS_TEXTURETRANSFORMFLAGS, count | D3DTTFF_PROJECTED));
        }
        // Eight or sixteen texels along U and one along V. The mip
        // should move from level two through one to zero.
        if (aniso_test || cube_aniso)
            TRY("Anisotropy", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MAXANISOTROPY, (aniso16 ? 4u : 2u) << level));
        if (lod_test) {
            union { float f; DWORD u; } b = {level == 0 ? 3.f : level == 1 ? -1.25f : 0.f};
            TRY("Mip bias", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MIPMAPLODBIAS, b.u));
            TRY("Max mip", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MAXMIPLEVEL, level == 2 ? 4 : 0));
        }
        if (channel_test)
            TRY("Select texture component", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLORARG1,
                D3DTA_TEXTURE | (level == 1 ? D3DTA_ALPHAREPLICATE : 0)));
        if (transform && !(programmable ? set_lamp(level) : lighting(level))) return FALSE;
        if (pixel_program && !quad_test && !dependent && !pixel_lamp(level)) return FALSE;
        if (color_only && !color_stages(level)) return FALSE;
        if (state_test && !state_blocks(level)) return FALSE;
        if (dual) {
            TRY("Second UV", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_TEXCOORDINDEX, 1));
            TRY("Second mip", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_MIPFILTER, D3DTEXF_POINT));
            TRY("Second color", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_COLOROP,
                level == 1 ? D3DTOP_MODULATE : D3DTOP_ADD));
            TRY("Second texture", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_COLORARG1, D3DTA_TEXTURE));
            TRY("First result", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_COLORARG2, D3DTA_CURRENT));
            TRY("Second alpha", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
            TRY("First alpha", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_ALPHAARG1, D3DTA_CURRENT));
        }
        if (effects && !(triple ? third_stage(level) : effect_stage(level))) return FALSE;
        TRY("Clear", IDirect3DDevice8_Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,
                                             compressed ? 0xffffffff : 0xff182034, 1, 0));
        if (keep_test && !write_stripes(level)) return FALSE;
        TRY("BeginScene", IDirect3DDevice8_BeginScene(dev));
        BOOL ok = TRUE;
        for (unsigned n = 0; n < IMAGES && ok; n++)
            ok = tile(n, level, FALSE) && tile(n, level, TRUE);
        HRESULT end = IDirect3DDevice8_EndScene(dev);
        if (!ok) return FALSE;
        TRY("EndScene", end);
        TRY("GetBackBuffer", IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &back));
        if (!pixels(level)) return FALSE;
        IDirect3DSurface8_Release(back);
        back = NULL;
        TRY("Present", IDirect3DDevice8_Present(dev, NULL, NULL, NULL, NULL));
        tests++;
#ifdef RS8_HOLD_LAST
        // Only the app test waits here. It reads the presented screen
        // independently after the last successful back-buffer check.
        unsigned per_frame = IMAGES * 64u * 64u + (keep_test ? 64u * 32u : 0u);
        if (tests == (small ? 12u : 18u) && samples == tests * per_frame)
            Sleep(120000);
#endif
        Sleep(160);
    }
    return TRUE;
}

static void release(void)
{
    release_target();
    if (dev) release_pixel();
    if (dev && vs_handle) {
        IDirect3DDevice8_SetVertexShader(dev, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
        IDirect3DDevice8_DeleteVertexShader(dev, vs_handle);
        vs_handle = 0;
    }
    if (ib) IDirect3DIndexBuffer8_Release(ib);
    if (vb) IDirect3DVertexBuffer8_Release(vb);
    ib = NULL;
    vb = NULL;
    if (back) IDirect3DSurface8_Release(back);
    release_effects();
    for (unsigned i = 0; i < IMAGES; i++) {
        if (images[i]) IDirect3DTexture8_Release(images[i]);
        images[i] = NULL;
    }
    if (dev) IDirect3DDevice8_Release(dev);
    dev = NULL;
}

static BOOL test(IDirect3D8 *api)
{
    static const unsigned modes[] = {640, 800, 1024};
    WNDCLASSA wc = {.lpfnWndProc = proc, .hInstance = GetModuleHandleA(NULL), .lpszClassName = "RSCheck8"};
    if (sample_test && !RegisterClassA(&wc)) return aa_error("Window class");
    window = CreateWindowExA(0, sample_test ? wc.lpszClassName : "STATIC", "RS D3D8",
                             WS_POPUP | WS_VISIBLE, 0, 0, 1024, 768,
                             NULL, NULL, sample_test ? wc.hInstance : NULL, NULL);
    if (!window) return FALSE;
    ShowWindow(window, SW_SHOWNORMAL);
    UpdateWindow(window);
    if (sample_test) return aa_run(api);
    if (scanout && !directdraw_scan()) return FALSE;
    for (unsigned i = 0; i < (small ? 2u : 3u); ++i) {
        width = modes[i];
        height = width * 3 / 4;
        for (bits = 16; bits <= 32; bits += 16) {
            BOOL ok = mode(api);
            release();
            if (!ok) return FALSE;
        }
    }
    return TRUE;
}

void start(void)
{
    static char path[MAX_PATH + 16], info[256];
    UINT len = GetSystemDirectoryA(path, MAX_PATH);
    if (!len || len >= MAX_PATH) ExitProcess(2);
    lstrcatA(path, "\\d3d8.dll");
    HMODULE mod = LoadLibraryA(path);
    Create8 create = mod ? (Create8)(void *)GetProcAddress(mod, "Direct3DCreate8") : NULL;
    IDirect3D8 *api = create ? create(D3D_SDK_VERSION) : NULL;
    operation = api ? "Window" : "Direct3D 8 runtime";
    hr = E_FAIL;
    // Single mode switch, with optional software vertex processing and
    // the 800 suffix for a single board. Do not edit GetCommandLineA().
    const char *mode = "";
    for (const char *p = GetCommandLineA(); *p; ++p)
        if (p[0] == ' ' && p[1] == '/') mode = p + 2;
    char name[20];
    lstrcpynA(name, mode, sizeof name);
    unsigned lenArgs = lstrlenA(name);
    small = lenArgs >= 3 && !lstrcmpA(name + lenArgs - 3, "800");
    if (small) name[lenArgs - 3] = 0;
    BOOL query = !lstrcmpiA(name, "info");
    compressed = !lstrcmpiA(name, "dxt");
    software = !lstrcmpiA(name, "swbump") || !lstrcmpiA(name, "swtriple") ||
               !lstrcmpiA(name, "swwide") || !lstrcmpiA(name, "swcolor") || !lstrcmpiA(name, "swbuffer");
    software = software || !lstrcmpiA(name, "swrtt") || !lstrcmpiA(name, "swproject") || !lstrcmpiA(name, "swwrap");
    software = software || !lstrcmpiA(name, "swxrgb") || !lstrcmpiA(name, "swvs") || !lstrcmpiA(name, "swvsvb");
    software = software || !lstrcmpiA(name, "swps") || !lstrcmpiA(name, "swpsc7") || !lstrcmpiA(name, "swpsvb") ||
               !lstrcmpiA(name, "swps4") || !lstrcmpiA(name, "swquad") || !lstrcmpiA(name, "swcube") ||
               !lstrcmpiA(name, "swcubeaniso") || !lstrcmpiA(name, "swcubef") || !lstrcmpiA(name, "swpsmat") || !lstrcmpiA(name, "swvspec");
    software = software || !lstrcmpiA(name, "swpolygon") || !lstrcmpiA(name, "swlines") || !lstrcmpiA(name, "swfog") || !lstrcmpiA(name, "swlockz") || !lstrcmpiA(name, "swdynamic");
    software = software || !lstrcmpiA(name, "swd24x8") || !lstrcmpiA(name, "swpalette") || !lstrcmpiA(name, "swtween");
    software = software || !lstrcmpiA(name, "swtexblend") || !lstrcmpiA(name, "swtexargs") || !lstrcmpiA(name, "swpremod");
#ifdef RS8_DDI9
    software = software || !lstrcmpiA(name, "swdxttail");
    dxt_tail = !lstrcmpiA(name, "dxttail") || !lstrcmpiA(name, "swdxttail");
    compressed |= dxt_tail;
#endif
    mode = software ? name + 2 : name;
    unused_c7 = !lstrcmpiA(mode, "psc7");
    if (unused_c7) mode = "ps";
    channel_test = !lstrcmpiA(mode, "channels");
    lod_test = !lstrcmpiA(mode, "lod");
    aniso_test = !lstrcmpiA(mode, "aniso");
    wrap_test = !lstrcmpiA(mode, "wrap");
    edge_test = !lstrcmpiA(mode, "edge");
    project_test = !lstrcmpiA(mode, "project");
    scanout = !lstrcmpiA(mode, "scanout");
    lockz = !lstrcmpiA(mode, "lockz");
    depth24 = !lstrcmpiA(mode, "d24x8");
    palette_test = !lstrcmpiA(mode, "palette");
    tween_test = !lstrcmpiA(mode, "tween");
    premod_test = !lstrcmpiA(mode, "premod");
    texargs_test = !lstrcmpiA(mode, "texargs");
    texblend_test = !lstrcmpiA(mode, "texblend");
    pixel_fog_test = !lstrcmpiA(mode, "fog");
    polygon_test = !lstrcmpiA(mode, "polygon");
    line_test = polygon_test || !lstrcmpiA(mode, "lines");
    dynamic_test = !lstrcmpiA(mode, "dynamic");
    if (scanout || lockz || depth24 || palette_test || tween_test || premod_test || texargs_test || texblend_test || pixel_fog_test || line_test || dynamic_test) mode = "tl";
    state_test = !lstrcmpiA(mode, "state");
    if (state_test) mode = "psvb";
    keep_test = !lstrcmpiA(mode, "keep");
    if (keep_test) mode = "tl";
    large_map = !lstrcmpiA(mode, "wide");
    triple = large_map || !lstrcmpiA(mode, "triple");
    effects = triple || !lstrcmpiA(mode, "bump");
    dual = effects || !lstrcmpiA(mode, "dual");
    exact_color = !lstrcmpiA(mode, "xrgb");
    color_only = exact_color || !lstrcmpiA(mode, "color");
    view_reflection = !lstrcmpiA(mode, "vspec");
    dependent = view_reflection || !lstrcmpiA(mode, "psmat");
    cube_aniso = !lstrcmpiA(mode, "cubeaniso");
    cube_test = dependent || cube_aniso || !lstrcmpiA(mode, "cube") || !lstrcmpiA(mode, "cubef");
    quad_test = !lstrcmpiA(mode, "ps4") || !lstrcmpiA(mode, "quad");
    buffered = !lstrcmpiA(mode, "buffer") || !lstrcmpiA(mode, "vsvb") || !lstrcmpiA(mode, "psvb");
    pixel_program = dependent || !lstrcmpiA(mode, "cube") || !lstrcmpiA(mode, "ps4") ||
                    !lstrcmpiA(mode, "ps") || !lstrcmpiA(mode, "psvb");
    programmable = (pixel_program && !cube_test && !quad_test) || !lstrcmpiA(mode, "vs") || !lstrcmpiA(mode, "vsvb");
    texture_target = !lstrcmpiA(mode, "rtt");
    skin = !lstrcmpiA(mode, "skin");
    transform = wrap_test || project_test || skin || texture_target || cube_test || quad_test || programmable || buffered || compressed || color_only || dual || !lstrcmpiA(mode, "tl");
    aa_windowed = !lstrcmpiA(name, "aawin") || !lstrcmpiA(name, "swaawin");
    chain_test = !lstrcmpiA(name, "chain") || !lstrcmpiA(name, "swchain");
    modes_test = !lstrcmpiA(name, "modes") || !lstrcmpiA(name, "swmodes");
    aa_textures = !lstrcmpiA(name, "aatex") || !lstrcmpiA(name, "swaatex");
    aa_d24x8 = !lstrcmpiA(name, "aax8") || !lstrcmpiA(name, "swaax8");
    sample_test = aa_d24x8 || aa_textures || chain_test || modes_test || aa_windowed ||
                  !lstrcmpiA(name, "aa") || !lstrcmpiA(name, "swaa");
    if (sample_test) software = !lstrcmpiA(name, "swchain") || !lstrcmpiA(name, "swmodes") ||
                                !lstrcmpiA(name, "swaax8") ||
                                !lstrcmpiA(name, "swaa") || !lstrcmpiA(name, "swaawin") || !lstrcmpiA(name, "swaatex");
#ifdef RS8_DDI9
    aa_legacy9 = !lstrcmpiA(name, "aa9legacy") || !lstrcmpiA(name, "swaa9legacy");
    if (aa_legacy9 || !lstrcmpiA(name, "aa9") || !lstrcmpiA(name, "swaa9")) {
        aa_nine = sample_test = TRUE;
        software = !lstrcmpiA(name, "swaa9") || !lstrcmpiA(name, "swaa9legacy");
    }
    if (!lstrcmpiA(name, "aas4") || !lstrcmpiA(name, "swaas4")) {
        aa_stencil = 15;
        sample_test = TRUE;
        software = !lstrcmpiA(name, "swaas4");
    }
    if (!lstrcmpiA(name, "aas1") || !lstrcmpiA(name, "swaas1")) {
        aa_stencil = 1;
        sample_test = TRUE;
        software = !lstrcmpiA(name, "swaas1");
    }
#endif
    BOOL ok = api && (query ? describe8(api) : test(api));
    if (api) IDirect3D8_Release(api);
    if (sample_test && window && GetForegroundWindow() == window) SetCursor(LoadCursorA(NULL, IDC_ARROW));
    if (window) DestroyWindow(window);
    if (mod) FreeLibrary(mod);
    if (query && ok) ExitProcess(0);
    if (sample_test) aa_message(info, 8, ok);
    else if (ok) wsprintfA(info, "Direct3D 8 HAL - %u frames, %u matching pixels\r\n"
                      "640 x 480, 800 x 600%s / 16 and 32 bit\r\n"
                      "%s, %s%s", tests, samples, small ? "" : ", 1024 x 768",
                      skin ? "XYZB1, XYZB2 and XYZB3" :
                      channel_test ? "7 channel formats, 3 mip levels" :
                      polygon_test ? "Wireframe, points, solid, 49152 samples" :
                      line_test ? "Line lists, strips and Z, 49152 samples" :
                      pixel_fog_test ? "Z/W pixel fog, 49152 samples" :
                      lockz ? "Depth rectangle locks and Z comparisons" :
                      depth24 ? "Depth precision, partial clear, 24576 samples" :
                      premod_test ? "PREMODULATE, 98304 samples" :
                      texargs_test ? (stage_constants ? "Texture args + constants, 98304 samples" :
                                         "Texture args, 98304 samples") :
                      texblend_test ? "Texture blend, 98304 samples" :
                      tween_test && software ? "Tween, 294912 samples, SW primary normal" :
                      tween_test ? "Vertex tween, 294912 samples" :
                      palette_test ? "Matrix palette, 24576 samples" :
                      dynamic_test ? "Dynamic textures, discard and partial writes" :
                      scanout ? "Scan lines, vertical blank and flip intervals" :
                      cube_aniso ? "Cube 4x / 8x / 16x anisotropy" :
                      aniso_test ? (aniso16 ? "4x / 8x / 16x anisotropy" : "2x / 4x / 8x anisotropy") :
                      wrap_test ? "U, V and UV wrap: mip selection at seams" :
                      project_test ? "Projected textures through Z and W" :
                      edge_test ? "4096 texture edges and levels 0, 11, 12" :
                      lod_test ? "Signed mip bias and maximum mip level" :
                      keep_test ? "CPU background, Z-only and partial clears" :
                      texture_target ? "Render to texture and restore Z" :
                      view_reflection ? "ps_1_1 TEXM3x3VSPEC, signed normals" :
                      dependent ? "ps_1_1 TEXM3x3TEX, six cube faces" :
                      cube_test ? (pixel_program ? "ps_1_1, six cube faces" : "Fixed, six cube faces") :
                      quad_test ? (pixel_program ? "ps_1_1, four samplers" : "Four fixed-function stages") :
                      state_test ? "All, vertex, pixel and recorded state blocks" :
                      pixel_program ? (buffered ? "vs_1_1 + ps_1_1, VB/IB" : "vs_1_1 + ps_1_1, UP") :
                      programmable ? (buffered ? "vs_1_1, VB and IB" : "vs_1_1, user vertices") :
                      dxt_tail ? "DXT1-5, rectangular levels 7, 8 and 10" :
                      compressed ? "DXT1-5, alpha test, 3 mip levels" :
                      buffered ? "System memory VB and IB with offsets" :
                      exact_color ? "X8R8G8B8 exact color and RGB565" :
                      color_only ? "Unbound color stages, 1 UV set" :
                      large_map ? "1024x1024, 11 mips, 512x512 V8U8" :
                      triple ? "Base, bump, environment" :
                      effects ? "DOT3, BUMPENVMAP, BUMPENVMAPLUMINANCE" : "6 formats, 3 mip levels",
                      depth24 ? "D24X8" : lockz ? "D16 lock" : "D16",
                      programmable ? (software ? ", software VS" : ", HAL VS") :
                      software ? ", software T&L" : triple ? ", hardware T&L, triple textures" : dual ? ", hardware T&L, dual textures" : transform ? ", hardware T&L" : "");
    else wsprintfA(info, "%s failed (%08lx)\r\n%u x %u / %u bit, %u frames, %u pixels\r\n"
                   "Expected %04x, got %04x", operation, hr, width, height, bits, tests, samples, expected, actual);
    MessageBoxA(NULL, info, "NP2A-RS Direct3D 8", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    ExitProcess(ok ? 0 : 1);
}
