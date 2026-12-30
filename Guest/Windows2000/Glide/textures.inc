/* A decoded image cache and colour tables for each TMU. Glide 3 can
 * map both units onto the same bytes without sharing their palettes.
 * Keep a byte-addressable copy independent of D3D
 * objects so an overwritten, resized or evicted image can be rebound.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "ncc.h"
#ifdef RS_GLIDE3
#include "palette.h"
#endif

enum { IMAGE_SLOTS = 1024 };
typedef struct {
    TexMap map;
    unsigned large, small, aspect, format, mask, ncc;
    IDirect3DTexture8 *tex;
    BOOL dirty;
#ifdef RS_GLIDE3
    TexChroma chroma;
#endif
} Image;
typedef struct {
    DWORD palette[256];
#ifdef RS_GLIDE3
    BOOL palette6;
#endif
    NccLookup ncc[2];
    Image slot[IMAGE_SLOTS];
    unsigned count, victim;
#ifndef RS_GLIDE3
    unsigned written;
#endif
} TextureBank;
static TextureBank banks[2];
static BYTE texture_ram[2 * MEM_BYTES];
#ifdef RS_GLIDE3
// An upload near the top of the shared store must not force every
// lower guest page into RAM when the context is closed.
enum { TMU_PAGE = 4096 };
static BYTE written_pages[sizeof texture_ram / TMU_PAGE];
#endif

static TexSpan tmu_window(const State *s, unsigned unit)
{
#ifdef RS_GLIDE3
    return texture_window(unit, s->unified);
#else
    (void)s;
    return texture_window(unit, 0);
#endif
}

#ifdef RS_GLIDE3
static void texture_uma(BOOL enabled)
{
    if (g.state.unified == enabled || (enabled && texture_units() < 2)) return;
    invalidate_image();
    g.state.unified = enabled;
    for (unsigned i = 0; i < 2; ++i) {
        TexSpan window = tmu_window(&g.state, i);
        TextureSource *s = g.state.image + i;
        // A register in the upper half no longer has a local address
        // after the split. Never wrap it into unrelated texture data.
        for (unsigned j = 0; j < 3; ++j)
            if (s->bases.next[j] > window.bytes) s->bases.next[j] = 0;
        if (s->address >= window.bytes) s->bound = FALSE;
        if (s->bound) texture_map(window, &s->map, &s->layout, s->address, &s->bases);
    }
}
#endif

static void free_images(void)
{
    for (unsigned unit = 0; unit < 2; ++unit) {
        TextureBank *tm = banks + unit;
        for (unsigned i = 0; i < tm->count; ++i)
            if (tm->slot[i].tex) IDirect3DTexture8_Release(tm->slot[i].tex);
#ifdef RS_GLIDE3
        unsigned first = unit * MEM_BYTES / TMU_PAGE;
        for (unsigned j = first; j < first + MEM_BYTES / TMU_PAGE; ++j) {
            if (!written_pages[j]) continue;
            memset(texture_ram + j * TMU_PAGE, 0, TMU_PAGE);
            written_pages[j] = 0;
        }
#else
        memset(texture_ram + unit * MEM_BYTES, 0, tm->written);
#endif
        memset(tm->palette, 0, sizeof tm->palette);
#ifdef RS_GLIDE3
        tm->palette6 = FALSE;
#endif
        memset(tm->ncc, 0, sizeof tm->ncc);
#ifdef RS_GLIDE3
        tm->count = tm->victim = 0;
#else
        tm->count = tm->victim = tm->written = 0;
#endif
    }
}

static unsigned expansion(unsigned n, unsigned mask)
{
    return (n * 255 + mask / 2) / mask;
}

static BOOL is_ncc(unsigned format)
{
    return format == YIQ422 || format == AYIQ8422;
}

static DWORD expanded(const TextureBank *tm, unsigned f, unsigned x, unsigned ncc)
{
    unsigned i = x & 255;
    switch (f) {
#ifdef RS_GLIDE3
    case ARGB8888: return x;
    case RGB565: case ARGB1555: case ARGB4444: return tex_chroma_argb16(f, (uint16_t)x);
#endif
    case YIQ422: case AYIQ8422: return ncc_texel(tm->ncc + ncc, x, f == AYIQ8422);
    case PAL8:
#ifdef RS_GLIDE3
        if (tm->palette6) return palette_expand6(tm->palette[i]);
#endif
        return tm->palette[i] | 0xff000000;
    case AP88: return (tm->palette[i] & 0xffffff) | ((x >> 8) << 24);
    case I8: return 0xff000000 | 0x010101 * i;
    case A8: return i * 0x01010101;
    case AI44: return (i >> 4) * 0x11000000u | (i & 15) * 0x111111;
    case AI88: return (x >> 8) << 24 | i * 0x010101;
    default: return (f == RGB332 ? 0xff000000 : (x >> 8) << 24) |
        (expansion(i >> 5, 7) << 16) | (expansion((i >> 2) & 7, 7) << 8) | expansion(i & 3, 3);
    }
}

static BOOL upload(const TextureBank *tm, Image *image, const Layout *l)
{
    D3DFORMAT fmt = l->format == RGB565 ? D3DFMT_R5G6B5 :
                    l->format == ARGB1555 ? D3DFMT_A1R5G5B5 :
                    l->format == ARGB4444 ? D3DFMT_A4R4G4B4 : D3DFMT_A8R8G8B8;
#ifdef RS_GLIDE3
    if (image->chroma.enabled) fmt = D3DFMT_A8R8G8B8;
#endif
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
        unsigned address = mip_memory_address(&image->map, src->offset);
        if (address == ABSENT_MIP || address > sizeof texture_ram - src->footprint) return FALSE;
        unsigned unit = color_bytes(l->format);
        D3DLOCKED_RECT lock;
        if (!success(IDirect3DTexture8_LockRect(image->tex, i, &lock, NULL, 0))) return FALSE;
        unsigned stride = fmt == D3DFMT_A8R8G8B8 ? 4 : 2;
        BOOL ok = lock.pBits && lock.Pitch >= (int)(m->width * stride) &&
                  (unsigned)lock.Pitch <= 0x7fffffffu / m->height && !(lock.Pitch & (stride - 1));
        BOOL direct = stride == 2;
#ifdef RS_GLIDE3
        if (l->format == ARGB8888 && !image->chroma.enabled) direct = TRUE;
        if (ok && packed_video(l->format)) {
            video_upload(l->format, texture_ram + address, src, m, lock.pBits,
                         (unsigned)lock.Pitch / 4, image->chroma);
        } else if (ok && dxt_kind(l->format)) {
            dxt_upload(dxt_kind(l->format), texture_ram + address, src, m, lock.pBits,
                       (unsigned)lock.Pitch / 4, image->chroma);
        } else if (ok && l->format == ARGB_CMP_FXT1) {
            fxt1_upload(texture_ram + address, src, m, lock.pBits, (unsigned)lock.Pitch / 4, image->chroma);
        } else
#endif
        if (ok) for (unsigned y = 0; y < m->height; ++y) {
            const BYTE *row = texture_ram + address +
                              mip_coordinate(y, src->height, m->height) * src->row;
            BYTE *dest = (BYTE *)lock.pBits + y * lock.Pitch;
            if (direct && src == m) memcpy(dest, row, m->row);
            else for (unsigned x = 0; x < m->width; ++x) {
                unsigned j = mip_coordinate(x, src->width, m->width);
                unsigned n;
#ifdef RS_GLIDE3
                // Split mip chains and chroma keys also need all four
                // bytes. The TMU source address can be unaligned.
                if (unit == 4) memcpy(&n, row + 4*j, 4);
                else
#endif
                    n = unit == 1 ? row[j] : row[2*j] | ((unsigned)row[2*j+1] << 8);
                if (stride == 2) ((WORD *)dest)[x] = (WORD)n;
                else {
                    DWORD color = expanded(tm, l->format, n, image->ncc);
#ifdef RS_GLIDE3
                    if (image->chroma.enabled) color = tex_chroma_sample(image->chroma.rgb, color);
#endif
                    ((DWORD *)dest)[x] = color;
                }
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

static IDirect3DTexture8 *get_image(unsigned unit)
{
    TextureBank *tm = banks + unit;
    const TextureSource *s = g.state.image + unit;
    const Layout *l = &s->layout;
    if (!s->map.count) return NULL;
    unsigned ncc = is_ncc(l->format) ? g.state.ncc[unit] : 0;
    Image *image = NULL;
#ifdef RS_GLIDE3
    const TexChroma *key = g.state.tex_chroma + unit;
#endif
    for (unsigned i = 0; i < tm->count; ++i) {
        Image *p = tm->slot + i;
        if (texture_same_map(&p->map, &s->map) && p->large == l->large && p->small == l->small &&
            p->aspect == l->aspect && p->format == l->format && p->mask == l->mask && p->ncc == ncc) {
#ifdef RS_GLIDE3
            // Retain one native and one keyed conversion per layout.
            // A new range reuses the 32-bit allocation after re-upload.
            if (p->chroma.enabled != key->enabled) continue;
            if (key->enabled && (p->chroma.rgb.low != key->rgb.low || p->chroma.rgb.high != key->rgb.high)) {
                p->chroma = *key;
                p->dirty = TRUE;
            }
#endif
            image = p;
            break;
        }
    }
    if (!image) {
        if (tm->count < IMAGE_SLOTS) image = tm->slot + tm->count++;
        else {
            image = tm->slot + (tm->victim++ % IMAGE_SLOTS);
            if (image->tex) IDirect3DTexture8_Release(image->tex);
        }
        *image = (Image){.map=s->map, .large=l->large, .small=l->small, .aspect=l->aspect,
                         .format=l->format, .mask=l->mask, .ncc=ncc, .dirty=TRUE};
#ifdef RS_GLIDE3
        image->chroma = *key;
#endif
    }
    if (image->dirty && !upload(tm, image, l)) return NULL;
    return image->tex;
}

static void changed_texels(unsigned unit, unsigned addr, unsigned end)
{
#ifdef RS_GLIDE3
    (void)unit;
#endif
    // Even in split mode a write can hit a cached UMA image on the
    // other unit. Finish all draws using the old data before replacing it.
    for (unsigned i = 0; i < 2; ++i) {
        const TextureSource *s = g.state.image + i;
        if (s->bound && texture_overlap(&s->map, addr, end)) {
            invalidate_image();
            break;
        }
    }
    for (unsigned i = 0; i < 2; ++i) {
#ifndef RS_GLIDE3
        if (unit != i) continue;
#endif
        TextureBank *tm = banks + i;
        for (unsigned j = 0; j < tm->count; ++j) {
            Image *image = tm->slot + j;
            if (texture_overlap(&image->map, addr, end)) image->dirty = TRUE;
        }
    }
#ifdef RS_GLIDE3
    unsigned first = addr / TMU_PAGE;
    memset(written_pages + first, 1, (end - 1) / TMU_PAGE - first + 1);
#else
    for (unsigned i = addr / MEM_BYTES; i <= (end - 1) / MEM_BYTES; ++i) {
        unsigned used = end - i * MEM_BYTES;
        if (used > MEM_BYTES) used = MEM_BYTES;
        if (banks[i].written < used) banks[i].written = used;
    }
#endif
}

static void write_texels(unsigned unit, unsigned addr, unsigned n, const void *p)
{
    TexSpan window = tmu_window(&g.state, unit);
    if (!p || !texture_fits(window, addr, n)) return;
    addr += window.start;
#ifdef RS_GLIDE3
    if (!buffer_write3(addr, addr + n)) return;
#endif
    changed_texels(unit, addr, addr + n);
    memcpy(texture_ram + addr, p, n);
}

unsigned WINAPI grTexMinAddress(unsigned unit) { (void)unit; return 0; }
unsigned WINAPI grTexMaxAddress(unsigned unit)
{
    return !unit || unit < texture_units() ? tmu_window(&g.state, unit).bytes - 8 : 0;
}

static unsigned api_layout(Layout *l, const Texture2 *info, unsigned mask)
{
#ifdef RS_GLIDE3
    if (info && info->large > 8 && !big_textures()) return 0;
    return mip_layout3(l, info, mask);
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

static void write_rows(unsigned unit, unsigned address, const Mip *m, unsigned format,
                       const BYTE *p, unsigned first, unsigned count)
{
    address += m->offset;
#ifdef RS_GLIDE3
    if (format == ARGB_CMP_DXT1 && m->row == 2) {
        while (count) {
            unsigned n = 4 - (first & 3);
            if (n > count) n = count;
            write_texels(unit, address + dxt_offset(m, first), n * m->row, p);
            count -= n;
            first += n;
            p += n * m->row;
        }
        return;
    }
#else
    (void)format;
#endif
    write_texels(unit, address + first * m->row, count * m->row, p);
}

void WINAPI grTexDownloadMipMap(unsigned unit, unsigned address, unsigned mask, const Texture2 *info)
{
    Layout l;
    if (!info || !info->pixels || !valid_unit(unit)) return;
    GLIDE_EVENT("tex %x %x %d %d %d %d", address, mask, info->small, info->large, info->aspect, info->format);
    unsigned n = api_layout(&l, info, mask);
    if (!texture_fits(tmu_window(&g.state, unit), address, n)) return;
    for (unsigned i = 0; i < l.count; ++i) {
        const Mip *m = l.level + i;
        if (m->offset != ABSENT_MIP)
            write_rows(unit, address, m, l.format, (const BYTE *)info->pixels + m->input, 0, m->rows);
    }
}

static void write_level(unsigned unit, unsigned address, int lod, int large, int aspect, int format,
                        unsigned mask, const void *data, int first, int last, BOOL full)
{
    Texture2 spec = {lod, large, aspect, format, NULL};
    Layout l;
    unsigned n = api_layout(&l, &spec, mask);
    if (!valid_unit(unit) || !data || !texture_fits(tmu_window(&g.state, unit), address, n)) return;
    const Mip *m = l.level + l.count - 1;
    if (full) last = (int)m->rows - 1;
    if (m->offset == ABSENT_MIP || first < 0 || first > last || (unsigned)last >= m->rows) return;
    write_rows(unit, address, m, l.format, data, first, last - first + 1);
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

static void choose_ncc(unsigned unit, unsigned table)
{
    if (table > 1 || table == g.state.ncc[unit]) return;
    invalidate_image();
    g.state.ncc[unit] = table;
}

static void upload_table(unsigned unit, unsigned table, const void *data, int first, int last)
{
    if (!data || first < 0 || first > last || last >= 256) return;
    TextureBank *tm = banks + unit;
    if (table < 2) {
        if (last >= 12) return;
        // Consume pending draws against the old table before replacing
        // it, including when the application reuses the same pointer.
        invalidate_image();
        ncc_update(tm->ncc + table, data, first, last);
        for (unsigned i = 0; i < tm->count; ++i) {
            Image *p = tm->slot + i;
            if (is_ncc(p->format) && p->ncc == table) p->dirty = TRUE;
        }
        return;
    }
#ifdef RS_GLIDE3
    if (table > 3) return;
#else
    if (table != 2) return;
#endif
    invalidate_image();
    memcpy(tm->palette + first, (const BYTE *)data + 4 * first, (last - first + 1) * 4);
#ifdef RS_GLIDE3
    tm->palette6 = table == 3;
    if (tm->palette6) {
        for (int i = first; i <= last; ++i) tm->palette[i] = palette_pack6(tm->palette[i]);
    }
#endif
    for (unsigned i = 0; i < tm->count; ++i) {
        if (tm->slot[i].format == PAL8 || tm->slot[i].format == AP88) tm->slot[i].dirty = TRUE;
    }
}

#ifdef RS_GLIDE3
// The optional pointcast ABI used by MesaFX addresses one bank.
// The core Glide 3 entry points below still broadcast to both TMUs.
void WINAPI grTexNCCTableExt(unsigned unit, unsigned table)
{
    if (valid_unit(unit)) choose_ncc(unit, table);
}

void WINAPI grTexDownloadTablePartialExt(unsigned unit, unsigned table, const void *data, int first, int last)
{
    if (valid_unit(unit)) upload_table(unit, table, data, first, last);
}

void WINAPI grTexDownloadTableExt(unsigned unit, unsigned table, const void *data)
{
    grTexDownloadTablePartialExt(unit, table, data, 0, table < 2 ? 11 : 255);
}

void WINAPI grTexNCCTable(unsigned table)
{
    for (unsigned i = 0; i < 2; ++i) choose_ncc(i, table);
}

void WINAPI grTexDownloadTablePartial(unsigned table, const void *data, int first, int last)
{
    for (unsigned i = 0; i < 2; ++i) upload_table(i, table, data, first, last);
}

void WINAPI grTexDownloadTable(unsigned table, const void *data)
{
    grTexDownloadTablePartial(table, data, 0, table < 2 ? 11 : 255);
}
#else
void WINAPI grTexNCCTable(unsigned unit, unsigned table)
{
    if (valid_unit(unit)) choose_ncc(unit, table);
}

void WINAPI grTexDownloadTablePartial(unsigned unit, unsigned table, const void *data, int first, int last)
{
    if (valid_unit(unit)) upload_table(unit, table, data, first, last);
}

void WINAPI grTexDownloadTable(unsigned unit, unsigned table, const void *data)
{
    grTexDownloadTablePartial(unit, table, data, 0, table < 2 ? 11 : 255);
}
#endif

void WINAPI grTexSource(unsigned unit, unsigned address, unsigned mask, const Texture2 *info)
{
    if (!valid_unit(unit)) return;
    TextureSource *s = g.state.image + unit;
#ifndef RS_GLIDE3
    s->handle = 0;
#endif
    Layout l = {0};
    unsigned n = api_layout(&l, info, mask);
    TexSpan window = tmu_window(&g.state, unit);
    if (!n || address >= window.bytes || (!s->bases.enabled && !texture_fits(window, address, n))) {
        GLIDE_EVENT("bad source %x %x", address, mask);
        invalidate_image();
        s->bound = FALSE;
        return;
    }
    GLIDE_EVENT("src %x %x %d %d %d %d", address, mask, info->small, info->large, info->aspect, info->format);
    if (s->bound && address == s->address && same_layout(&s->layout, &l)) return;
    // Switching between a complete and split chain can change
    // the shader even if all sampler and combiner state is unchanged.
    unsigned old = s->layout.mask;
    if (g.glide_tmu && ((old == 1 || old == 2) != (mask != 3))) invalidate();
    else invalidate_image();
    s->address = address;
    s->layout = l;
    texture_map(window, &s->map, &l, address, &s->bases);
    s->bound = TRUE;
}

void WINAPI grTexMultibase(unsigned unit, BOOL enable)
{
    if (!valid_unit(unit)) return;
    TextureSource *s = g.state.image + unit;
    if (s->bases.enabled == (unsigned)!!enable) return;
    if (s->bound) invalidate_image();
    s->bases.enabled = !!enable;
    if (s->bound) texture_map(tmu_window(&g.state, unit), &s->map, &s->layout, s->address, &s->bases);
}

void WINAPI grTexMultibaseAddress(unsigned unit, unsigned range, unsigned address,
                                 unsigned mask, const Texture2 *info)
{
#ifdef RS_GLIDE3
    if (!valid_unit(unit) || range > 7) return;
    BOOL big = range >= 4;
    if (big && !g.big_textures) return;
    range = 3 - (range & 3);
#else
    if (!valid_unit(unit) || range > 3) return;
#endif
    Layout l;
    if (!api_layout(&l, info, mask)) return;
#ifdef RS_GLIDE3
    // Big textures use the four base registers for 2048, 1024, 512
    // and 256..1. A separate tail can be supplied before grTexSource.
    if (big && l.large < BIG_MIP) {
        if (range != 3) return;
        l.large += BIG_MIP + 3;
        l.small += BIG_MIP + 3;
    } else if (big != (l.large >= BIG_MIP)) return;
#endif
    if (!fragment_address(tmu_window(&g.state, unit), &l, range, address)) return;
    TextureSource *s = g.state.image + unit;
    unsigned *reg = range ? &s->bases.next[range-1] : &s->address;
    unsigned value = range ? address + 1 : address;
    if (*reg == value) return;
    BOOL active = s->bound && (!range || s->bases.enabled);
    if (active) invalidate_image();
    *reg = value;
#ifndef RS_GLIDE3
    if (!range) s->handle = 0;
#endif
    if (active) texture_map(tmu_window(&g.state, unit), &s->map, &s->layout, s->address, &s->bases);
}
