/* DirectX 7 DP2 commands to a bounded RS3D frame. Command values follow
 * the public D3DNTHAL_DP2OPERATION definitions. No DDK or COM dependency
 * in this parser, so it can also be exercised under host sanitizers.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef struct {
    Render target;
    DWORD id, handle, zHandle, indexed;
    DWORD cull, fill, shade, z, zWrite, zFunc, zBias, alpha, alphaTest, tex, fog, stencil;
    BOOL cleared, dirty, inside, failed;
} Frame;
typedef struct {
    const BYTE *v;
    DWORD bytes, stride, type;
} Vertices;
static int allow(DWORD position, DWORD n, DWORD limit)
{
    return n <= limit && position <= limit - n;
}
// The test machine uses a 2 GiB address space per process.
static BOOL process_range(DWORD base, DWORD offset, DWORD length)
{
    return base >= 0x10000 && length && allow(base, offset, 0x7fff0000u) &&
           allow(base + offset, length, 0x7fff0000u);
}
static DWORD word(const BYTE *p)
{
    return (DWORD)p[0] | ((DWORD)p[1] << 8);
}
static DWORD wide(const BYTE *p)
{
    return word(p) | (word(p + 2) << 16);
}
// Input is IEEE binary32, screen space. Use the same 12.4 truncation
// as the Voodoo2 setup engine. Never borrow an application's x87 state.
static int grid(DWORD bits, unsigned limit)
{
    if (bits > 0x44800000u) return -1; // also rejects negatives, NaNs and infinity
    unsigned e = bits >> 23;
    if (e < 115) return 0;
    unsigned m = 0x800000u | (bits & 0x7fffffu), shift = 146 - e;
    unsigned p = m >> shift;
    if (p > 16 * limit || (p == 16 * limit && (m & ((1u << shift) - 1)))) return -1;
    return (int)p;
}
// Screen space Z in [0, 1] maps to [0, 65535]. Form the binary32
// product in integer registers, including ties-to-even rounding, without
// touching the process FPU. Tiny values vanish even at 20.12 precision.
static BOOL scale_z(DWORD bits, DWORD *result)
{
    if (bits == 0x80000000u) bits = 0;
    if (bits > 0x3f800000u) return FALSE;
    DWORD e = bits >> 23;
    if (e < 96) {
        *result = 0;
        return TRUE;
    }
    unsigned long long p = ((bits & 0x7fffffu) | 0x800000u) * 65535ull;
    DWORD shift = p >= (1ull << 39) ? 16 : 15;
    DWORD m = (DWORD)(p >> shift);
    DWORD tail = (DWORD)p & ((1u << shift) - 1), half = 1u << (shift - 1);
    if (tail > half || (tail == half && (m & 1))) ++m;
    *result = ((e + shift - 1) << 23) + m;
    return TRUE;
}
static BOOL primitive(Frame *f, const Vertices *vp, ULONG a, ULONG b, ULONG c)
{
    RS3DScene *scene = &f->target.draw.scene;
    if (f->target.depth ? (f->z != 1 || !f->zWrite || f->zFunc != 2 || f->zBias) : f->z != 0) return FALSE;
    if (!vp || !f->cleared || f->alpha || f->alphaTest || f->tex || f->fog || f->stencil || f->fill != 3 ||
        (f->shade != 1 && f->shade != 2) || !f->cull || f->cull > 3 || !vp->v ||
        scene->triangles >= RS3D_MAX_TRIANGLES)
        return FALSE;
    if (!((vp->type == 0x1c4 && vp->stride == 32) || (vp->type == 0x44 && vp->stride == 20) ||
          (vp->type == 0xc4 && vp->stride == 24)))
        return FALSE;
    // Opaque painter order for a surface without an attached Z buffer.
    int x[3], y[3];
    RS3DVertex *triangle = &scene->v[3 * scene->triangles];
    ULONG layer = 0x477ffe00u - scene->triangles * 256u;
    for (ULONG i = 0; i < 3; i++) {
        ULONG index = i == 0 ? a : i == 1 ? b : c;
        if (index >= vp->bytes / vp->stride) return FALSE;
        const BYTE *src = vp->v + index * vp->stride;
        RS3DVertex *dest = triangle + i;
        dest->x = wide(src);
        dest->y = wide(src + 4);
        if (dest->x == 0x80000000u) dest->x = 0;
        if (dest->y == 0x80000000u) dest->y = 0;
        x[i] = grid(dest->x, f->target.draw.width);
        y[i] = grid(dest->y, f->target.draw.height);
        if (x[i] < 0 || y[i] < 0) return FALSE;
        dest->color = (f->shade == 1 && i) ? triangle[0].color : wide(src + 16);
        dest->z = layer;
        if (f->target.depth && !scale_z(wide(src + 8), &dest->z)) return FALSE;
    }
    int area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
    if (!area || (f->cull == 2 && area > 0) || (f->cull == 3 && area < 0)) return TRUE;
    scene->triangles++;
    f->dirty = TRUE;
    return TRUE;
}
// Only byte loads. Commands following a start vertex can be 2-byte
// aligned. Counts and lengths are validated before touching an operand.
// This accepts no textures, shaders, arbitrary packets or unclipped geometry.
static BOOL commands(Frame *f, const BYTE *data, DWORD length, const Vertices *vp, DWORD *error)
{
    DWORD off = 0;
    if (!data || !length || length > 65536 || f->failed) return FALSE;
    while (off < length) {
        *error = off;
        if (!allow(off, 4, length)) return FALSE;
        DWORD code = data[off], n = word(data + off + 2);

        off += 4;
        const BYTE *p = data + off;
        switch (code) {
        case 8: // RenderState
            if (!allow(off, 8 * n, length)) return FALSE;
            for (ULONG i = 0; i < n; i++, p += 8) {
                DWORD id = wide(p), v = wide(p + 4);
                switch (id) {
                case 7:
                    f->z = v;
                    break;
                case 8:
                    f->fill = v;
                    break;
                case 9:
                    f->shade = v;
                    break;
                case 14:
                    f->zWrite = v;
                    break;
                case 23:
                    f->zFunc = v;
                    break;
                case 47:
                    f->zBias = v;
                    break;
                case 15:
                    f->alphaTest = v;
                    break;
                case 22:
                    f->cull = v;
                    break;
                case 27:
                    f->alpha = v;
                    break;
                case 28:
                    f->fog = v;
                    break;
                case 52:
                    f->stencil = v;
                    break;
                case 62:
                    f->inside = !!v;
                    break;
                }
            }
            off += 8 * n;
            break;
        case 25: // TextureStageState
            if (!allow(off, 8 * n, length)) return FALSE;
            for (ULONG i = 0; i < n; i++, p += 8)
                if (word(p + 2) == 0) {
                    if (word(p) == 0)
                        f->tex = wide(p + 4);
                    else if (wide(p + 4))
                        return FALSE;
                }
            off += 8 * n;
            break;
        case 28: // ViewportInfo
            if (n != 1 || !allow(off, 16, length) || wide(p) || wide(p + 4) ||
                wide(p + 8) != f->target.draw.width || wide(p + 12) != f->target.draw.height)
                return FALSE;
            off += 16;
            break;
        case 29:
        case 32:
            if (!allow(off, 8 * n, length)) return FALSE;
            off += 8 * n;
            break;
        case 42: // Clear
            if (n != 1 || !allow(off, 32, length) ||
                (f->target.depth ? (wide(p) != 3 || wide(p + 8) != 0x3f800000u) : wide(p) != 1) ||
                wide(p + 16) || wide(p + 20) || wide(p + 24) != f->target.draw.width ||
                wide(p + 28) != f->target.draw.height)
                return FALSE;
            f->target.draw.scene.background = wide(p + 4);
            f->target.draw.scene.triangles = f->indexed = 0;
            f->dirty = f->cleared = TRUE;
            off += 32;
            break;
        case 18: { // TriangleList
            if (!allow(off, 2, length) || n > RS3D_MAX_TRIANGLES) return FALSE;
            ULONG s = word(p);
            for (ULONG i = 0; i < n; i++, s += 3)
                if (!primitive(f, vp, s, s + 1, s + 2)) return FALSE;
            off += 2;
            break;
        }
        case 19:
        case 21: { // TriangleStrip or TriangleFan
            if (!allow(off, 2, length) || n > RS3D_MAX_TRIANGLES) return FALSE;
            ULONG s = word(p);
            for (ULONG i = 0; i < n; i++) {
                ULONG a = code == 21 ? s : s + i + (i & 1), b = code == 21 ? s + i + 1 : s + i + 1 - (i & 1);
                if (!primitive(f, vp, a, b, s + i + 2)) return FALSE;
            }
            off += 2;
            break;
        }
        case 26: { // IndexedTriangleList2
            if (!allow(off, 2 + 6 * n, length) || n > RS3D_MAX_TRIANGLES) return FALSE;
            DWORD s = word(p);
            p += 2;
            for (ULONG i = 0; i < n; i++, p += 6)
                if (!primitive(f, vp, s + word(p), s + word(p + 2), s + word(p + 4))) return FALSE;
            f->indexed += n;
            off += 2 + 6 * n;
            break;
        }
        default:
            return FALSE;
        }
    }
    *error = 0;
    return TRUE;
}
