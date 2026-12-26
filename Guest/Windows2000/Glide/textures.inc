/* One virtual TMU. Keep a byte-addressable copy independent of D3D
 * objects so an overwritten, resized or evicted image can be rebound.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
enum { IMAGE_SLOTS = 1024 };
typedef struct {
    unsigned address, length, large, small, aspect, format, mask;
    IDirect3DTexture8 *tex;
    BOOL dirty;
} Image;
static struct {
    BYTE ram[MEM_BYTES];
    DWORD palette[256];
    Image slot[IMAGE_SLOTS];
    unsigned count, victim;
} tm;

static void free_images(void)
{
    for (unsigned i = 0; i < tm.count; ++i) {
        if (tm.slot[i].tex) IDirect3DTexture8_Release(tm.slot[i].tex);
    }
    memset(&tm, 0, sizeof tm);
}

static unsigned expansion(unsigned n, unsigned mask)
{
    return (n * 255 + mask / 2) / mask;
}

static DWORD expanded(unsigned f, unsigned x)
{
    unsigned i = x & 255;
    switch (f) {
    case PAL8: return tm.palette[i] | 0xff000000;
    case AP88: return (tm.palette[i] & 0xffffff) | ((x >> 8) << 24);
    case I8: return 0xff000000 | 0x010101 * i;
    case A8: return i * 0x01010101;
    case AI44: return (i >> 4) * 0x11000000u | (i & 15) * 0x111111;
    case AI88: return (x >> 8) << 24 | i * 0x010101;
    default: return (f == RGB332 ? 0xff000000 : (x >> 8) << 24) |
        (expansion(i >> 5, 7) << 16) | (expansion((i >> 2) & 7, 7) << 8) | expansion(i & 3, 3);
    }
}

static BOOL upload(Image *image, const Layout *l)
{
    D3DFORMAT fmt = l->format == RGB565 ? D3DFMT_R5G6B5 :
                    l->format == ARGB1555 ? D3DFMT_A1R5G5B5 :
                    l->format == ARGB4444 ? D3DFMT_A4R4G4B4 : D3DFMT_A8R8G8B8;
    if (!image->tex) {
        if (!success(IDirect3DDevice8_CreateTexture(g.dev, l->level[0].width, l->level[0].height,
                       l->count, 0, fmt, D3DPOOL_MANAGED, &image->tex))) return FALSE;
        if (IDirect3DTexture8_GetLevelCount(image->tex) != l->count) {
            IDirect3DTexture8_Release(image->tex);
            image->tex = NULL;
            return FALSE;
        }
    }
    for (unsigned i = 0; i < l->count; ++i) {
        const Mip *m = l->level + i;
        const Mip *src = sampled_mip(l, i);
        unsigned unit = color_bytes(l->format);
        D3DLOCKED_RECT lock;
        if (!success(IDirect3DTexture8_LockRect(image->tex, i, &lock, NULL, 0))) return FALSE;
        unsigned stride = fmt == D3DFMT_A8R8G8B8 ? 4 : 2;
        BOOL ok = lock.pBits && lock.Pitch >= (int)(m->width * stride) &&
                  (unsigned)lock.Pitch <= 0x7fffffffu / m->height && !(lock.Pitch & (stride - 1));
        if (ok) for (unsigned y = 0; y < m->height; ++y) {
            const BYTE *row = tm.ram + image->address + src->offset +
                              mip_coordinate(y, src->height, m->height) * src->row;
            BYTE *dest = (BYTE *)lock.pBits + y * lock.Pitch;
            if (stride == 2 && src == m) memcpy(dest, row, m->row);
            else for (unsigned x = 0; x < m->width; ++x) {
                unsigned j = mip_coordinate(x, src->width, m->width);
                unsigned n = unit == 1 ? row[j] : row[2*j] | ((unsigned)row[2*j+1] << 8);
                if (stride == 2) ((WORD *)dest)[x] = (WORD)n;
                else ((DWORD *)dest)[x] = expanded(l->format, n);
            }
        }
        if (!success(IDirect3DTexture8_UnlockRect(image->tex, i)) || !ok) return FALSE;
    }
    image->dirty = FALSE;
    return TRUE;
}

static BOOL same_layout(const Layout *l, const Layout *r)
{
    return l->large == r->large && l->small == r->small &&
           l->aspect == r->aspect && l->format == r->format && l->mask == r->mask;
}

static IDirect3DTexture8 *get_image(const State *s)
{
    const Layout *l = &s->layout;
    Image *image = NULL;
    for (unsigned i = 0; i < tm.count; ++i) {
        Image *p = tm.slot + i;
        if (p->address == s->address && p->large == l->large && p->small == l->small &&
            p->aspect == l->aspect && p->format == l->format && p->mask == l->mask) {
            image = p;
            break;
        }
    }
    if (!image) {
        if (tm.count < IMAGE_SLOTS) image = tm.slot + tm.count++;
        else {
            image = tm.slot + (tm.victim++ % IMAGE_SLOTS);
            if (image->tex) IDirect3DTexture8_Release(image->tex);
        }
        *image = (Image){s->address, l->bytes, l->large, l->small, l->aspect, l->format,
                         l->mask, NULL, TRUE};
    }
    if (image->dirty && !upload(image, l)) return NULL;
    return image->tex;
}

static void write_texels(unsigned addr, unsigned n, const void *p)
{
    if (!p || !n || n > MEM_BYTES || addr > MEM_BYTES - n) return;
    unsigned end = addr + n;
    State *s = &g.state;
    if (s->bound && s->address < end && s->address + s->layout.bytes > addr) invalidate_image();
    for (unsigned i = 0; i < tm.count; ++i) {
        Image *image = tm.slot + i;
        if (image->address < end && image->address + image->length > addr) image->dirty = TRUE;
    }
    memcpy(tm.ram + addr, p, n);
}

unsigned WINAPI grTexMinAddress(unsigned unit) { (void)unit; return 0; }
unsigned WINAPI grTexMaxAddress(unsigned unit) { return unit ? 0 : MEM_BYTES - 8; }

// Internally LOD zero denotes a 256-pixel edge. Glide 3 passes
// log2(size) and log2(width / height) instead. The parity is unchanged.
static unsigned api_layout(Layout *l, const Texture2 *info, unsigned mask)
{
#ifdef RS_GLIDE3
    if (!info || (unsigned)info->large > 8 || (unsigned)info->small > 8 ||
        info->aspect < -3 || info->aspect > 3) return 0;
    Texture2 legacy = {8 - info->small, 8 - info->large, 3 - info->aspect, info->format, NULL};
    return mip_layout(l, &legacy, mask);
#else
    return mip_layout(l, info, mask);
#endif
}

unsigned WINAPI grTexTextureMemRequired(unsigned mask, const Texture2 *info)
{
    Layout l;
    return api_layout(&l, info, mask);
}

unsigned WINAPI grTexCalcMemRequired(int small_lod, int large_lod, int aspect, int format)
{
    Texture2 spec = {small_lod, large_lod, aspect, format, NULL};
    return grTexTextureMemRequired(3, &spec);
}

void WINAPI grTexDownloadMipMap(unsigned unit, unsigned address, unsigned mask, const Texture2 *info)
{
    Layout l;
    if (!info || !info->pixels || unit) return;
    GLIDE_EVENT("tex %x %x %d %d %d %d", address, mask, info->small, info->large, info->aspect, info->format);
    unsigned n = api_layout(&l, info, mask);
    if (!n || address > MEM_BYTES - n) return;
    for (unsigned i = 0; i < l.count; ++i) {
        const Mip *m = l.level + i;
        if (m->offset != ABSENT_MIP)
            write_texels(address + m->offset, m->height * m->row, (const BYTE *)info->pixels + m->input);
    }
}

static void write_level(unsigned unit, unsigned address, int lod, int large, int aspect, int format,
                        unsigned mask, const void *data, int first, int last, BOOL full)
{
    Texture2 spec = {lod, large, aspect, format, NULL};
    Layout l;
    unsigned n = api_layout(&l, &spec, mask);
    if (unit || !data || !n || address > MEM_BYTES - n) return;
    const Mip *m = l.level + l.count - 1;
    if (full) last = (int)m->height - 1;
    if (m->offset == ABSENT_MIP || first < 0 || first > last || (unsigned)last >= m->height) return;
    write_texels(address + m->offset + first * m->row, (last - first + 1) * m->row, data);
}

void WINAPI grTexDownloadMipMapLevel(unsigned unit, unsigned address, int lod, int large, int aspect,
                                     int format, unsigned mask, const void *data)
{
    write_level(unit, address, lod, large, aspect, format, mask, data, 0, 0, TRUE);
}

void WINAPI grTexDownloadMipMapLevelPartial(unsigned unit, unsigned address, int lod, int large, int aspect,
                                            int format, unsigned mask, const void *data, int first, int last)
{
    write_level(unit, address, lod, large, aspect, format, mask, data, first, last, FALSE);
}

static void upload_table(unsigned table, const void *data, int first, int last)
{
    if (table != 2 || !data || first < 0 || first > last || last >= 256) return;
    invalidate_image();
    memcpy(tm.palette + first, (const BYTE *)data + 4 * first, (last - first + 1) * 4);
    for (unsigned i = 0; i < tm.count; ++i) {
        if (tm.slot[i].format == PAL8 || tm.slot[i].format == AP88) tm.slot[i].dirty = TRUE;
    }
}

#ifdef RS_GLIDE3
void WINAPI grTexDownloadTablePartial(unsigned table, const void *data, int first, int last)
{
    upload_table(table, data, first, last);
}

void WINAPI grTexDownloadTable(unsigned table, const void *data)
{
    upload_table(table, data, 0, 255);
}
#else
void WINAPI grTexDownloadTablePartial(unsigned unit, unsigned table, const void *data, int first, int last)
{
    if (!unit) upload_table(table, data, first, last);
}

void WINAPI grTexDownloadTable(unsigned unit, unsigned table, const void *data)
{
    if (!unit) upload_table(table, data, 0, 255);
}
#endif

void WINAPI grTexSource(unsigned unit, unsigned address, unsigned mask, const Texture2 *info)
{
    State *s = &g.state;
    if (unit) return;
    Layout l = {0};
    unsigned n = api_layout(&l, info, mask);
    if (!n || address > MEM_BYTES - n) {
        GLIDE_EVENT("bad source %x %x", address, mask);
        invalidate_image();
        s->bound = FALSE;
        return;
    }
    GLIDE_EVENT("src %x %x %d %d %d %d", address, mask, info->small, info->large, info->aspect, info->format);
    if (s->bound && address == s->address && same_layout(&s->layout, &l)) return;
    invalidate_image();
    s->address = address;
    s->layout = l;
    s->bound = TRUE;
}
