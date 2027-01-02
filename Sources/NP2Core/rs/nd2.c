// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// An NPDISP implementation for the PC-9800 Windows 2000 driver.
// Request words have the little-endian layout of the guest and the Mac.
// The driver delegates only the operations advertised in the flags.
#include "nd2.h"
#include "nd2_rect.h"
#include "voodoo2/float9.h"
#include "mixreg.h"
_Static_assert(ND2_TEXTURE_END > ND2_SIZE && ND2_TEXTURE_END <= ND2_DDB_FIRST, "separate texture and DDB heaps");
_Static_assert((unsigned)ND2_DD_END <= ND2_SIZE, "DirectDraw heap exceeds NPDISP memory");
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__aarch64__) && !defined(RS_NO_NEON)
#include <arm_neon.h>
#endif

enum {
    TEST = 1, INFO, MODE, SELECT, BLIT = 0x10, OUTPUT = 0x11, GDI = 0x12, POINTER = 0x16,
    OK = ND2_OK, INVALID = ND2_INVALID, UNSUPPORTED = ND2_UNSUPPORTED,
    PRESENT = 1, ENABLED = 2, HOSTCALL = 4, MODES = 8, BITBLT = 16, HOST_OUTPUT = 32, TEXT = 64,
    STRETCH = 0x80, EFFECTS = 0x100, LINES = 0x200, HOST_POINTER = 0x1000, HOST_ALPHA = 0x10000,
    COMMAND_VERSION = 0x10000, HOST_DDB = 0x20000, HOST_DDB_VRAM = 0x40000,
    HOST_GEOMETRIC = 0x100000, HOST_SUBMIT = 0x80000, SUBMIT_BASE = 0x100, SUBMIT_END = SUBMIT_BASE + 32 * 4,
    DST_SCREEN = 1, SRC_SCREEN = 2, MASK_SCREEN = 4, TRIVIAL_XLATE = 8, DST_DDB = 16, SRC_DDB = 32,
    DST_VRAM = 64, SRC_VRAM = 128
};

typedef struct { unsigned width, height; } Size;
enum { DESKTOP_COUNT = 17 };
// Mode numbers are persistent in Windows and in snapshots. Append only.
static const Size modes[] = {
    {640, 480}, {800, 600}, {1024, 768}, {1152, 864}, {1280, 720},
    {1280, 960}, {1280, 1024}, {1600, 900}, {1600, 1200}, {1920, 1080},
    {1280, 800}, {1360, 768}, {1440, 900}, {1680, 1050}, {1920, 1200},
    {2048, 1152}, {2560, 1440},
#define GAME_SIZE(i,id,w,h,ht,vt) [DESKTOP_COUNT + (i)] = {w, h},
    ND2_EXTRA_MODES(GAME_SIZE)
#undef GAME_SIZE
};
enum { MODE_COUNT = sizeof(modes) / sizeof(modes[0]) };
_Static_assert(MODE_COUNT == DESKTOP_COUNT + ND2_EXTRA_COUNT, "RS-GPU mode indices");

static bool paged_mode(unsigned i)
{
    return i < 3 || (i >= DESKTOP_COUNT && i < MODE_COUNT);
}

bool nd2_create(ND2 *d, uint8_t *(*page)(void *, uint32_t, bool), void *context)
{
    *d = (ND2){.pixels = calloc(1, ND2_SIZE), .page = page, .context = context,
               .accelerate = true, .movsd = true, .regions = true, .text = true, .effects = true, .scale = true,
               .state = {.width = 640, .height = 480, .depth = 32, .stride = 2560}};
    if (!d->pixels) return false;
    d->track_gdi = getenv("NP2A_RS_STATS") != NULL;
    // No pages of the composite display need to be touched until
    // the guest actually requests its first pointer.
    unsigned largest = 0;
    for (unsigned i = 0; i < MODE_COUNT; ++i) {
        unsigned n = modes[i].width * modes[i].height;
        if (n > largest) largest = n;
    }
    d->output = malloc(largest * sizeof(uint32_t));
    d->pointer = d->output != NULL;
    return true;
}

bool nd2_expand_vram(ND2 *d)
{
    if (!d->pixels || !d->page || !d->accelerate || !d->ddb || d->gpu || d->state.active ||
        d->written || d->vram) return false;
    ND2VramPages *map = calloc(1, sizeof *map);
    if (!map) return false;
    uint32_t *pixels = calloc(1, ND2_APERTURE);
    if (!pixels) {
        free(map);
        return false;
    }
    free(d->pixels);
    d->pixels = pixels;
    d->vram = map;
    return true;
}

void nd2_destroy(ND2 *d)
{
    if (d->gpu_finish) d->gpu_finish();
    if (d->track_gdi) {
        const struct { const char *name; uint64_t value; } limits[] = {
            {"xlate", d->scale_limits.xlate},
            {"surface", d->scale_limits.surface},
            {"source", d->scale_limits.source},
            {"mask", d->scale_limits.mask},
            {"adjustment", d->scale_limits.adjustment},
            {"rop", d->scale_limits.rop},
            {"blackonwhite", d->scale_limits.blackonwhite},
            {"whiteonblack", d->scale_limits.whiteonblack},
            {"halftone", d->scale_limits.halftone},
            {"other", d->scale_limits.other},
            {"extent", d->scale_limits.extent},
            {"snapshot", d->scale_limits.snapshot},
        };
        for (unsigned i = 0; i < sizeof limits / sizeof *limits; ++i)
            if (limits[i].value) fprintf(stderr, "RS-SCALE limit=%s count=%llu\n", limits[i].name,
                                         (unsigned long long)limits[i].value);
        for (unsigned flip = 0; flip < 2; ++flip) {
            for (unsigned rows = 0; rows < 2; ++rows) {
                uint64_t n = d->dib_uploads[flip][rows];
                if (n) fprintf(stderr, "RS-DIB %s %s=%llu\n", flip ? "bottom-up" : "top-down",
                               rows ? "rows" : "range", (unsigned long long)n);
            }
        }
        if (d->dib_batches)
            fprintf(stderr, "RS-DIB top-down batches=%llu\n", (unsigned long long)d->dib_batches);
        if (d->dd_stretch_blits)
            fprintf(stderr, "RS-DD stretch=%llu\n", (unsigned long long)d->dd_stretch_blits);
        if (d->dd_keyed_blits)
            fprintf(stderr, "RS-DD source-key=%llu\n", (unsigned long long)d->dd_keyed_blits);
        if (d->dd_dual_blits)
            fprintf(stderr, "RS-DD dual-key=%llu\n", (unsigned long long)d->dd_dual_blits);
        if (d->dd_dest_blits)
            fprintf(stderr, "RS-DD dest-key=%llu\n", (unsigned long long)d->dd_dest_blits);
        for (unsigned i = 1; i < sizeof d->gdi_calls / sizeof d->gdi_calls[0]; ++i) {
            if (d->gdi_calls[i].accepted || d->gdi_calls[i].declined)
                fprintf(stderr, "RS-GDI op=%u accepted=%llu declined=%llu\n", i,
                        (unsigned long long)d->gdi_calls[i].accepted,
                        (unsigned long long)d->gdi_calls[i].declined);
        }
    }
    if (d->track_gdi && (d->output_calls.accepted || d->output_calls.declined))
        fprintf(stderr, "RS-OUTPUT accepted=%llu declined=%llu\n",
                (unsigned long long)d->output_calls.accepted,
                (unsigned long long)d->output_calls.declined);
    if (d->stats_starts && getenv("NP2A_RS_STATS"))
        fprintf(stderr, "RS8 Glide counters starts=%u reads=%u\n", d->stats_starts, d->stats_reads);
    if ((d->yuy2_blits || d->uyvy_blits) && getenv("NP2A_RS_STATS"))
        fprintf(stderr, "RS8 YUV yuy2=%u uyvy=%u linear=%u\n", d->yuy2_blits, d->uyvy_blits, d->yuv_linear);
    free(d->gpu);
    free(d->banks9);
    free(d->banks4);
    free(d->banks8);
    free(d->scratch);
    free(d->pixels);
    free(d->vram);
    free(d->shape);
    free(d->output);
    free(d->ramp);
    *d = (ND2){0};
}

bool nd2_valid(const ND2State *s)
{
    // Pending register writes do not describe the live scanout.
    return ((s->active <= 1 && s->mode < DESKTOP_COUNT) ||
            (nd2_paged(s->active) && paged_mode(s->mode))) && s->status <= UNSUPPORTED &&
           modes[s->mode].width * modes[s->mode].height <= ND2_SIZE / 4;
}

// Keep the extra virtual address range out of ordinary desktops,
// D3D MSAA and two-sample Glide. Only written pages need backing.
bool nd2_reserve_samples4(ND2 *d)
{
    if (!d->gpu || !d->banks9 || d->gpu_capacity < 9) return false;
    if (!d->banks4) d->banks4 = calloc(1, sizeof *d->banks4);
    return d->banks4 != NULL;
}

bool nd2_reserve_samples8(ND2 *d)
{
    if (!nd2_reserve_samples4(d)) return false;
    if (!d->banks8) d->banks8 = calloc(1, sizeof *d->banks8);
    return d->banks8 != NULL;
}

// The primary page below the DirectDraw heap is always at byte zero.
// A paired Glide chain stores complete 16-bit or 32-bit primary pages.
// After mode changes the largest written page survives until reset.
bool nd2_primary_banks_valid(const uint64_t *bits, bool primary)
{
    unsigned pages = 0;
    for (unsigned i = 0; i < ND2_DD_FIRST / ND2_PAGE; ++i) {
        if (!(bits[i/64] & (UINT64_C(1) << (i%64)))) continue;
        if (!primary || pages != i) return false;
        ++pages;
    }
    if (!primary) return !pages;
    for (unsigned i = 0; i < MODE_COUNT; ++i) {
        unsigned w = modes[i].width, h = modes[i].height;
        if (!paged_mode(i) || w > ND2_GPU_PITCH || h > ND2_GPU_ROWS) continue;
        for (unsigned bytes = 2; bytes <= 4; bytes += 2)
            if (pages == (w * h * bytes + ND2_PAGE - 1) / ND2_PAGE) return true;
    }
    return false;
}

bool nd2_scan_valid(const ND2State *s, uint32_t offset)
{
    // A flip can select the primary or one complete, aligned page in
    // the miniport's private DirectDraw heap. Ignore pending geometry.
    if (!nd2_paged(s->active) || !nd2_valid(s)) return false;
    Size m = modes[s->mode];
    return !offset || (!(offset & 3) && offset >= ND2_DD_FIRST &&
                       offset <= ND2_DD_END - m.width * m.height * (s->active == ND2_RGB565 ? 2 : 4));
}

static bool distinct_pages(const ND2State *s, uint32_t a, uint32_t b)
{
    if (!nd2_scan_valid(s, a) || !nd2_scan_valid(s, b)) return false;
    Size m = modes[s->mode];
    unsigned bytes = m.width * m.height * (s->active == ND2_RGB565 ? 2 : 4);
    return a + bytes <= b || b + bytes <= a;
}

bool nd2_swap_valid(const ND2State *s, uint32_t visible, ND2Swap swap)
{
    return distinct_pages(s, visible, swap.target) &&
           (swap.request & (ND2_RASTER_VALID | ND2_VBLANK)) == ND2_RASTER_VALID &&
           (swap.request & ND2_LINE) < modes[s->mode].height;
}

bool nd2_lfb_active_valid(const ND2 *d, const ND2State *s, uint32_t visible, bool argb1555, const ND2Lfb *p)
{
    if (!nd2_scan_valid(s, visible)) return false;
    Size m = modes[s->mode];
    unsigned limit = nd2_texture_end(d);
    if (s->active == ND2_XRGB) return !argb1555 && nd2_lfb_valid32(p, m.width, m.height, visible, limit);
    return nd2_lfb_valid_h5(p, m.width, m.height, visible, argb1555, limit, d->gpu && d->output);
}

bool nd2_geometry(const ND2 *d, unsigned *width, unsigned *height)
{
    if (!d->pixels || !d->state.active || !nd2_valid(&d->state)) return false;
    if (nd2_paged(d->state.active) && (!d->output || !nd2_scan_valid(&d->state, d->scan_base)))
        return false;
    *width = modes[d->state.mode].width;
    *height = modes[d->state.mode].height;
    return true;
}

static void select_mode(ND2 *d, unsigned i, unsigned kind)
{
    const Size size = modes[i];
    if (d->display_event) d->display_event(d, ND2_DISPLAY_MODE, 0);
    bool reset_pointer = nd2_paged(kind) || nd2_paged(d->state.active);
    d->state.mode = i;
    d->state.active = kind;
    d->smooth = d->argb1555 = false;
    d->recording_swaps = false;
    d->counting_pixels = false;
    d->stipple = (ND2Stipple){0};
    d->lfb = (ND2Lfb){0};
    d->overlay = (ND2Overlay){0};
    d->scan_base = 0;
    d->swap = (ND2Swap){0};
    free(d->ramp);
    d->ramp = NULL;
    d->composited = false;
    if (reset_pointer) {
        free(d->shape);
        d->shape = NULL;
        d->cursor = (ND2Pointer){0};
    }
    d->state.width = size.width;
    d->state.height = size.height;
    d->state.depth = kind == ND2_RGB565 ? 16 : 32;
    d->state.stride = size.width * (d->state.depth / 8);
    d->dirty = d->resized = true;
}

// A command packet fits in one page but its start may be unaligned.
// Resolve both halves before committing a reply. These spans are valid
// only during the synchronous MMIO transaction.
typedef struct { uint8_t *a, *b; unsigned first, last; } Span;

static bool map(ND2 *d, Span *span, uint32_t addr, unsigned n, bool write)
{
    if (!addr || !n || n > ND2_PAGE || n - 1 > UINT32_MAX - addr || !d->page) return false;
    uint32_t offset = addr & (ND2_PAGE - 1);
    uint8_t *a = d->page(d->context, addr - offset, write);
    if (!a) return false;
    unsigned first = ND2_PAGE - offset;
    if (n <= first) {
        *span = (Span){a + offset, NULL, n, 0};
        return true;
    }
    uint8_t *b = d->page(d->context, addr + first, write);
    if (!b) return false;
    *span = (Span){a + offset, b, first, n - first};
    return true;
}

static void receive(Span s, void *buffer)
{
    memcpy(buffer, s.a, s.first);
    if (s.last) memcpy((uint8_t *)buffer + s.first, s.b, s.last);
}

static void reply(Span s, const void *buffer)
{
    memcpy(s.a, buffer, s.first);
    if (s.last) memcpy(s.b, (const uint8_t *)buffer + s.first, s.last);
}

static bool fetch(ND2 *d, uint32_t addr, void *buffer, unsigned size)
{
    Span span;
    if (!map(d, &span, addr, size, false)) return false;
    receive(span, buffer);
    return true;
}

typedef struct { int32_t left, top, right, bottom; } Rect;
typedef struct { int32_t x, y; } Point;
typedef struct {
    uint32_t version, size, command, flags;
    uint32_t dst, src, mask, clip, translate;
    uint32_t rect, point, mask_point, brush, brush_point, rop;
    Point dst_origin, src_origin;
    uint32_t clip_type, count;
    Rect bounds;
} Blit;
typedef struct {
    uint32_t handles[4];
    int32_t width, height;
    uint32_t bytes, bits, scan0;
    int32_t stride;
    uint32_t unique, format;
    uint16_t type, flags;
} Bitmap;
_Static_assert(sizeof(Blit) == 100 && sizeof(Bitmap) == 52, "review NPDISP guest ABI");

static bool reserve(ND2 *d, unsigned pixels)
{
    if (pixels > ND2_SIZE / 4) return false;
    if (pixels > d->capacity) {
        uint32_t *p = realloc(d->scratch, 4 * pixels);
        if (!p) return false;
        d->scratch = p;
        d->capacity = pixels;
    }
    return true;
}

// NPDISP 0.4 can wrap a driver-owned bitmap in an ordinary SURFOBJ.
// Validate its ordinary guest view even when it also carries a VRAM offset.
static bool ddb_valid(const Bitmap *b)
{
    if (!b->handles[0] || (b->type != 0 && b->type != 3) || b->format != 6 ||
        !b->scan0 || b->width <= 0 || b->height <= 0 || b->stride / 4 < b->width)
        return false;
    uint64_t bytes = (uint64_t)b->stride * b->height;
    return bytes <= 16u * 1024 * 1024 && bytes <= b->bytes &&
           bytes - 1 <= UINT32_MAX - b->scan0;
}

// Offset is relative to the aperture, never to guest RAM. The whole
// allocation, including row padding, has to fit in the reserved tail.
static bool vram_valid(const Bitmap *b, unsigned base)
{
    return base >= ND2_DDB_FIRST && base < ND2_APERTURE && !(base & (ND2_PAGE - 1)) &&
           !(b->stride & 3) && (uint64_t)b->stride * b->height <= ND2_APERTURE - base;
}

static bool bitmap_view(ND2 *d, uint32_t address, Bitmap *b, int64_t x, int64_t y,
                        unsigned w, unsigned h, bool ddb)
{
    return fetch(d, address, b, sizeof(*b)) && (ddb ? ddb_valid(b) : !b->type && b->format == 6) &&
           b->scan0 && b->stride && x >= 0 && y >= 0 && x + w <= b->width && y + h <= b->height;
}

// Each page stays mapped for this MMIO transaction. A page may cover
// several scanlines, but the next command must walk it again.
static bool map_upload(ND2 *d, uint8_t **pages, uint32_t first, uint32_t last)
{
    if (d->read_pages && first / ND2_PAGE != last / ND2_PAGE) {
        unsigned n = last / ND2_PAGE - first / ND2_PAGE + 1;
        return d->read_pages(d->context, first & ~(ND2_PAGE - 1u), n, pages);
    }
    for (unsigned i = first / ND2_PAGE; i <= last / ND2_PAGE; ++i) {
        *pages = d->page(d->context, i * ND2_PAGE, false);
        if (!*pages) return false;
        ++pages;
    }
    return true;
}

static void copy_span(uint8_t *out, uint8_t *const *src, unsigned offset, unsigned bytes)
{
    for (unsigned left = bytes; left; offset = 0) {
        unsigned n = ND2_PAGE - offset;
        if (n > left) n = left;
        memcpy(out, *src++ + offset, n);
        out += n;
        left -= n;
    }
}

// Only the issuing thread walks guest memory. The validated page list
// is immutable until all four disjoint output ranges have been copied.
enum { UPLOAD_PARTS = 4 };
typedef struct {
    uint8_t *dst, **pages;
    unsigned offset, bytes;
} Upload;

static void upload_part(void *context, size_t i)
{
    const Upload *u = context;
    unsigned first = u->bytes / UPLOAD_PARTS * i;
    unsigned pos = u->offset + first;
    copy_span(u->dst + first, u->pages + pos / ND2_PAGE, pos % ND2_PAGE, u->bytes / UPLOAD_PARTS);
}

// A screen SRCCOPY can read ordinary RAM directly. The callback exposes
// no VRAM. Validate both ends of the signed stride in wide arithmetic
// and resolve every source page before changing a single pixel.
static bool upload_bitmap(ND2 *d, const Bitmap *b, int64_t x, int64_t y,
                          unsigned w, unsigned h, uint32_t *dst, unsigned pitch)
{
    unsigned bytes = w * 4;
    int64_t stride = b->stride;
    int64_t start = (int64_t)b->scan0 + y * stride + 4 * x;
    int64_t end = start + (h - 1) * stride;
    int64_t lo = stride < 0 ? end : start;
    int64_t hi = (stride < 0 ? start : end) + bytes - 1;
    if (lo <= 0 || hi > UINT32_MAX || !d->page) return false;
    if (w == pitch && stride == bytes) {
        bytes *= h;
        h = 1;
    }

    // A gap shorter than one page cannot hide an unmapped page.
    // With larger gaps, allocate a separate slice for each row and
    // never probe any page that contains only padding.
    unsigned base = (uint32_t)lo / ND2_PAGE;
    unsigned count = (uint32_t)hi / ND2_PAGE - base + 1;
    unsigned slots = 0;
    if (h > 1 && (stride < 0 ? -stride : stride) >= bytes + ND2_PAGE) {
        slots = (bytes + 2 * (ND2_PAGE - 1)) / ND2_PAGE;
        count = slots * h;
    }
    if (!reserve(d, count * (sizeof(uint8_t *) / 4))) return false;
    uint8_t **pages = (uint8_t **)d->scratch;
    if (slots) {
        for (unsigned row = 0; row < h; ++row) {
            uint32_t a = (uint32_t)(start + row * stride);
            if (!map_upload(d, pages + row * slots, a, a + (bytes - 1))) return false;
        }
    } else if (!map_upload(d, pages, (uint32_t)lo, (uint32_t)hi)) return false;

    // A packed row contains complete 32-bit pixels. Keep short and
    // strided requests serial, as well as hosts without a helper pool.
    Upload upload = {(uint8_t *)dst, pages, (uint32_t)start % ND2_PAGE, bytes};
    if (h == 1 && bytes >= 1024 * 1024 && !(bytes % (4 * UPLOAD_PARTS)) &&
        d->upload_jobs && d->upload_jobs(UPLOAD_PARTS, &upload, upload_part)) {
        if (d->track_gdi) ++d->dib_batches;
    } else {
        for (unsigned row = 0; row < h; ++row) {
            uint32_t a = (uint32_t)(start + row * stride);
            uint8_t **src = pages + (slots ? row * slots : a / ND2_PAGE - base);
            copy_span((uint8_t *)(dst + row * pitch), src, a % ND2_PAGE, bytes);
        }
    }
    if (d->track_gdi) ++d->dib_uploads[stride < 0][slots != 0];
    return true;
}

// Copy only visible source pixels, including bottom-up bitmaps. No
// destination byte is changed when a later source row cannot be mapped.
static bool bitmap(ND2 *d, uint32_t address, int64_t x, int64_t y, unsigned w, unsigned h,
                   unsigned offset, bool ddb, unsigned vram)
{
    Bitmap b;
    if (!bitmap_view(d, address, &b, x, y, w, h, ddb) || !reserve(d, offset + w * h)) return false;
    if (vram) {
        if (!d->vram || !ddb || !vram_valid(&b, vram)) return false;
        const uint8_t *src = (const uint8_t *)d->pixels + vram + y * b.stride + 4 * x;
        for (unsigned i = 0; i < h; ++i)
            memcpy(d->scratch + offset + w * i, src + i * b.stride, 4 * w);
        return true;
    }
    for (unsigned i = 0; i < h; ++i) {
        int64_t p = (int64_t)b.scan0 + (y + i) * b.stride + 4 * x;
        if (p <= 0 || p > UINT32_MAX - (4 * w - 1)) return false;
        for (unsigned off = 0; off < w; off += ND2_PAGE / 4) {
            unsigned n = w - off;
            if (n > ND2_PAGE / 4) n = ND2_PAGE / 4;
            if (!fetch(d, (uint32_t)p + 4 * off, d->scratch + offset + w * i + off, 4 * n)) return false;
        }
    }
    return true;
}

static void touched(ND2 *d, unsigned start, unsigned end)
{
    d->texture_epoch = 0;
    if (end > d->written) d->written = end;
    if (start < d->changed_start) d->changed_start = start;
    if (end > d->changed_end) d->changed_end = end;
    d->dirty = true;
}

// A lock texture, unlike its colour and depth destinations, may use
// sparse pages. Seeding a lock or reflecting a readback must mark them
// without recursively feeding the lock's own pixel pipeline.
static void nd2_record_write(ND2 *d, unsigned off, unsigned end)
{
    if (end > ND2_SIZE) {
        if (off < ND2_TEXTURE_END) d->texture_epoch = 0;
        nd2_mark_vram(d, off < ND2_SIZE ? ND2_SIZE : off, end);
        if (off >= ND2_SIZE) return;
        end = ND2_SIZE;
    }
    touched(d, off, end);
}

#include "nd2_lfb_store.h"

static void stored(ND2 *d, unsigned off, unsigned end)
{
    nd2_record_write(d, off, end);
    if (d->lfb.window) nd2_lfb_store(d, off, end);
}

bool nd2_copy_forward(ND2 *d, uint32_t addr, const uint8_t *source, unsigned bytes)
{
    uint32_t off = addr - ND2_BASE;
    if (!d->pixels || !source || !bytes || bytes > ND2_PAGE || ((bytes | off) & 3) ||
        off > nd2_texture_end(d) - bytes || (off & (ND2_PAGE - 1)) > ND2_PAGE - bytes) return false;
    uint8_t *out = (uint8_t *)d->pixels + off;
    // Forward MOVS into its own source repeats the preceding pattern.
    // Never turn that case into a memmove.
    if ((uintptr_t)out > (uintptr_t)source && (uintptr_t)out - (uintptr_t)source < bytes) return false;
    // A fragment can affect a subsequent source read on the same bus.
    // Preserve that ordering for VRAM-to-window copies via scalar MMIO.
    if (d->lfb.window && (uintptr_t)source - (uintptr_t)d->pixels < nd2_texture_end(d) &&
        nd2_lfb_overlap(&d->lfb, off, off + bytes)) return false;
    nd2_sync(d); // either end can alias a pending copy
    memmove(out, source, bytes);
    stored(d, off, off + bytes);
    return true;
}

// Repeated nibbles in ROP3 describe a Boolean function of S and D
// independent of the brush. Dispatch once per line so the compiler can
// vectorize the common cases. No source pixel is overwritten before use.
static void source_row(uint32_t *dst, const uint32_t *src, unsigned w, unsigned rop)
{
    switch (rop) {
    case 0x11: for (unsigned x = 0; x < w; ++x) dst[x] = ~(src[x] | dst[x]); break;
    case 0x22: for (unsigned x = 0; x < w; ++x) dst[x] &= ~src[x]; break;
    case 0x33: for (unsigned x = 0; x < w; ++x) dst[x] = ~src[x]; break;
    case 0x44: for (unsigned x = 0; x < w; ++x) dst[x] = src[x] & ~dst[x]; break;
    case 0x66: for (unsigned x = 0; x < w; ++x) dst[x] ^= src[x]; break;
    case 0x77: for (unsigned x = 0; x < w; ++x) dst[x] = ~(src[x] & dst[x]); break;
    case 0x88: for (unsigned x = 0; x < w; ++x) dst[x] &= src[x]; break;
    case 0x99: for (unsigned x = 0; x < w; ++x) dst[x] = ~(src[x] ^ dst[x]); break;
    case 0xbb: for (unsigned x = 0; x < w; ++x) dst[x] |= ~src[x]; break;
    case 0xcc: memmove(dst, src, 4 * w); break;
    case 0xdd: for (unsigned x = 0; x < w; ++x) dst[x] = src[x] | ~dst[x]; break;
    case 0xee: for (unsigned x = 0; x < w; ++x) dst[x] |= src[x]; break;
    }
}

static int clamp_axis(int64_t p, unsigned limit)
{
    return p <= 0 ? 0 : p >= limit ? (int)limit : (int)p;
}

static Rect visible(Rect r, Point offset, unsigned w, unsigned h)
{
    return (Rect){clamp_axis((int64_t)r.left + offset.x, w),
                  clamp_axis((int64_t)r.top + offset.y, h),
                  clamp_axis((int64_t)r.right + offset.x, w),
                  clamp_axis((int64_t)r.bottom + offset.y, h)};
}

static bool intersect(Rect a, Rect b, Rect *out)
{
    *out = (Rect){a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top,
                  a.right < b.right ? a.right : b.right, a.bottom < b.bottom ? a.bottom : b.bottom};
    return out->left < out->right && out->top < out->bottom;
}

enum { MAX_CLIPS = 64 };

// The guest supplies disjoint visible rectangles. Clip in 64-bit coordinates
// and check disjointness before allocating scratch space or changing VRAM.
static bool regions(Rect *boxes, unsigned *count, Point origin, Rect target, unsigned w, unsigned h)
{
    unsigned n = 0;
    for (unsigned i = 0; i < *count; ++i) {
        Rect box, overlap;
        if (!intersect(target, visible(boxes[i], origin, w, h), &box)) continue;
        for (unsigned j = 0; j < n; ++j) {
            if (intersect(boxes[j], box, &overlap)) return false;
        }
        boxes[n++] = box;
    }
    *count = n;
    return true;
}

// Reverse the rows for a downward scroll. An in-place logical operation
// moving right within a scanline needs the old row.
static unsigned screen_copy(ND2 *d, Rect box, const uint32_t *src, unsigned sx, unsigned sy,
                            unsigned width, unsigned rop)
{
    unsigned w = box.right - box.left, h = box.bottom - box.top;
    unsigned top = box.top, left = box.left;
    uint32_t *dst = d->pixels + top * width + left;
    bool snapshot = rop != 0xcc && sy == top && sx < left && sx + w > left;
    if (snapshot && !reserve(d, w)) return UNSUPPORTED;
    for (unsigned i = 0; i < h; ++i) {
        unsigned row = (sy < top ? h - 1 - i : i) * width;
        if (snapshot) memcpy(d->scratch, src + row, 4 * w);
        source_row(dst + row, snapshot ? d->scratch : src + row, w, rop);
    }
    touched(d, top * width * 4, (unsigned)box.bottom * width * 4);
    return OK;
}

// Pin only the guest pages touched by the clipped outputs, for the
// lifetime of a single synchronous request. Keep old destinations until
// every source, destination and clip has been read. The second pass
// cannot fault or consult page tables modified by an earlier write.
static bool ddb_rows(ND2 *d, const Bitmap *b, const Rect *boxes, unsigned count,
                     uint8_t **pages, uint32_t *pixels, bool commit)
{
    uint8_t *p = (uint8_t *)pixels;
    for (unsigned i = 0; i < count; ++i) {
        Rect box = boxes[i];
        for (int y = box.top; y < box.bottom; ++y) {
            uint32_t addr = b->scan0 + y * b->stride + 4 * box.left;
            unsigned left = 4 * (box.right - box.left);
            while (left) {
                unsigned base = addr & ~(ND2_PAGE - 1u), offset = addr - base;
                unsigned slot = base / ND2_PAGE - b->scan0 / ND2_PAGE;
                unsigned size = ND2_PAGE - offset;
                if (size > left) size = left;
                if (commit) {
                    memcpy(pages[slot] + offset, p, size);
                } else {
                    if (!pages[slot]) pages[slot] = d->page(d->context, base, true);
                    if (!pages[slot]) return false;
                    memcpy(p, pages[slot] + offset, size);
                }
                addr += size;
                left -= size;
                p += size;
            }
        }
    }
    return true;
}

// The driver replays an unsupported request in software. Stage all reads
// before the first write, even if only the last rectangle is inaccessible.
static unsigned blit(ND2 *d)
{
    unsigned width, height;
    if (!d->accelerate || !nd2_geometry(d, &width, &height)) return UNSUPPORTED;
    Blit q;
    if (!fetch(d, d->state.address, &q, sizeof(q))) return INVALID;
    if (q.version != COMMAND_VERSION || q.command != BLIT || q.size < sizeof(q) ||
        q.size - 1 > UINT32_MAX - d->state.address || !q.dst ||
        (q.flags & ~0xffu) || q.mask || q.clip_type > 2 ||
        q.rop > 0xffff || (q.rop >> 8) != (q.rop & 255))
        return UNSUPPORTED;
    unsigned screen_width = width, screen_height = height;
    bool dst_ddb = q.flags & DST_DDB, src_ddb = q.flags & SRC_DDB;
    // The VRAM flags repurpose OriginX. Remove the offsets before
    // clipping so they can never be mistaken for screen coordinates.
    unsigned dst_base = 0, src_base = 0;
    if (q.flags & DST_VRAM) {
        if (!d->vram || !dst_ddb || !q.dst_origin.x) return UNSUPPORTED;
        dst_base = q.dst_origin.x;
        q.dst_origin.x = 0;
    }
    if (q.flags & SRC_VRAM) {
        if (!d->vram || !src_ddb || !q.src_origin.x) return UNSUPPORTED;
        src_base = q.src_origin.x;
        q.src_origin.x = 0;
    }
    bool dst_ram = dst_ddb && !dst_base;
    Bitmap dst = {0};
    if (dst_ddb || src_ddb) {
        if (!d->ddb || nd2_paged(d->state.active) || (q.flags & MASK_SCREEN) ||
            (src_ddb && ((q.flags & SRC_SCREEN) || !q.src || q.src_origin.x || q.src_origin.y)))
            return UNSUPPORTED;
    }
    if (dst_ddb) {
        if ((q.flags & DST_SCREEN) || q.dst_origin.x || q.dst_origin.y ||
            !fetch(d, q.dst, &dst, sizeof(dst)) || !ddb_valid(&dst) ||
            (dst_base && !vram_valid(&dst, dst_base))) return UNSUPPORTED;
        width = dst.width;
        height = dst.height;
    } else if (!(q.flags & DST_SCREEN)) return UNSUPPORTED;
    Rect rect, clip[MAX_CLIPS];
    if (!fetch(d, q.rect, &rect, sizeof(rect))) return INVALID;
    int64_t x = (int64_t)q.dst_origin.x + rect.left, y = (int64_t)q.dst_origin.y + rect.top;
    unsigned count = 1;
    if (q.clip_type == 1 && !intersect(rect, q.bounds, &rect)) return OK;
    Rect target = visible(rect, q.dst_origin, width, height);
    if (q.clip_type == 2) {
        if (!d->regions || !q.count || q.count > MAX_CLIPS ||
            q.size - sizeof(q) < q.count * sizeof(Rect)) return UNSUPPORTED;
        count = q.count;
        if (!fetch(d, d->state.address + sizeof(q), clip, count * sizeof(Rect))) return INVALID;
        if (!regions(clip, &count, q.dst_origin, target, width, height)) return UNSUPPORTED;
        if (!count) return OK;
    } else {
        if (target.left >= target.right || target.top >= target.bottom) return OK;
        clip[0] = target;
    }
    unsigned rop = q.rop & 255;
    // The clips are disjoint and bounded by one screen or one 16 MiB DDB.
    unsigned total = 0;
    if (dst_ddb || count > 1) {
        for (unsigned i = 0; i < count; ++i)
            total += (clip[i].right - clip[i].left) * (clip[i].bottom - clip[i].top);
    }
    uint32_t color = 0;
    switch (rop) {
    case 0xaa: return OK;
    case 0x00: case 0xff: case 0x55: break;
    case 0xf0: case 0x5a:
        if (!fetch(d, q.brush, &color, sizeof(color)) || color == UINT32_MAX) return UNSUPPORTED;
        break;
    default: {
        Point origin;
        if ((rop >> 4) != (rop & 15) || !(q.flags & TRIVIAL_XLATE) || !q.src ||
            !fetch(d, q.point, &origin, sizeof(origin))) return UNSUPPORTED;
        unsigned used = 0;
        if (total && !reserve(d, dst_ram ? 2 * total : total)) return UNSUPPORTED;
        for (unsigned i = 0; i < count; ++i) {
            Rect box = clip[i];
            unsigned w = box.right - box.left, h = box.bottom - box.top;
            int64_t sx = (int64_t)origin.x + box.left - x, sy = (int64_t)origin.y + box.top - y;
            if (q.flags & SRC_SCREEN) {
                sx += q.src_origin.x;
                sy += q.src_origin.y;
                if (sx < 0 || sy < 0 || sx + w > screen_width || sy + h > screen_height) return UNSUPPORTED;
                const uint32_t *src = d->pixels + sy * screen_width + sx;
                if (!dst_ddb && count == 1)
                    return screen_copy(d, box, src, (unsigned)sx, (unsigned)sy, screen_width, rop);
                // The source can straddle the gap and include pixels
                // that another rectangle is about to overwrite.
                for (unsigned row = 0; row < h; ++row)
                    memcpy(d->scratch + used + row*w, src + row*screen_width, w*4);
            } else if (!dst_ddb && !src_ddb && count == 1 && rop == 0xcc && 4 * w >= sizeof(Span)) {
                Bitmap b;
                uint32_t *dst = d->pixels + box.top * width + box.left;
                if (!bitmap_view(d, q.src, &b, sx, sy, w, h, false) ||
                    !upload_bitmap(d, &b, sx, sy, w, h, dst, width)) return UNSUPPORTED;
                touched(d, box.top * width * 4, box.bottom * width * 4);
                return OK;
            } else if (!bitmap(d, q.src, sx, sy, w, h, used, src_ddb, src_base)) return UNSUPPORTED;
            used += w*h;
        }
        break;
    }
    }
    uint8_t *small[16] = {0}, **pages = small;
    if (dst_ram) {
        if (!reserve(d, total * 2)) return UNSUPPORTED;
        unsigned n = ((dst.scan0 % ND2_PAGE) + dst.stride * dst.height + ND2_PAGE - 1) / ND2_PAGE;
        if (n > sizeof small / sizeof *small && !(pages = calloc(n, sizeof *pages))) return UNSUPPORTED;
        if (!ddb_rows(d, &dst, clip, count, pages, d->scratch + total, false)) {
            if (pages != small) free(pages);
            return UNSUPPORTED;
        }
    }
    unsigned offset = 0;
    unsigned pitch = dst_base ? (unsigned)dst.stride / 4 : width;
    for (unsigned k = 0; k < count; ++k) {
        Rect box = clip[k];
        unsigned w = box.right - box.left;
        for (int y = box.top; y < box.bottom; ++y, offset += w) {
            unsigned at = dst_base / 4 + y * pitch + box.left;
            uint32_t *out = dst_ram ? d->scratch + total + offset : d->pixels + at;
            if (dst_base) nd2_mark_vram(d, 4 * at, 4 * (at + w));
            switch (rop) {
            case 0x00: case 0xff: memset(out, rop, 4 * w); break;
            default: source_row(out, d->scratch + offset, w, rop); break;
            case 0xf0:
                for (unsigned j = 0; j < w; ++j) out[j] = color;
                break;
            case 0x55: case 0x5a: {
                uint32_t mask = rop == 0x55 ? UINT32_MAX : color;
                for (unsigned j = 0; j < w; ++j) out[j] ^= mask;
                break;
            }
            }
        }
        if (!dst_ddb) touched(d, box.top * width * 4, box.bottom * width * 4);
    }
    if (dst_ram) {
        ddb_rows(d, &dst, clip, count, pages, d->scratch + total, true);
        if (pages != small) free(pages);
    }
    return OK;
}

// NPDISP 0.3 forwards DrvTextOut after Windows has positioned the
// glyphs. Use only the shapes supplied by the guest. All incoming
// addresses and structure sizes below refer to the 32-bit guest ABI.
typedef struct {
    uint32_t version, size, command, operation, surfaces;
    Point dst_origin, src_origin;
    uint32_t clip_type, count, offset;
    Rect bounds;
    uint32_t arg[12], value[8], extra, glyphs, stride;
} Gdi;
typedef struct { uint32_t handle, definition; Point pos; } GlyphPos;
typedef struct { Point origin; int32_t width, height; } GlyphBits;
typedef struct { int64_t x, y; unsigned width, height, offset; } Glyph;
_Static_assert(sizeof(Gdi) == 156 && sizeof(GlyphPos) == 16 && sizeof(GlyphBits) == 16,
               "review NPDISP text ABI");

static bool packet_part(const Gdi *q, uint32_t off, unsigned bytes)
{
    return off >= sizeof(*q) && off <= q->size && bytes <= q->size - off;
}

enum { TEXT_BITMAP_LIMIT = 1024 * 1024 };

static unsigned glyph_bytes(const Glyph *g)
{
    return ((g->width + 7) / 8) * g->height;
}

// Stage every bitmap before touching the surface. If a later glyph
// cannot be read, GDI may redraw the entire request in software.
static bool stage_glyph(ND2 *d, Glyph *g, GlyphPos p, Point origin, unsigned *used)
{
    GlyphBits shape;
    uint32_t base;
    if (!fetch(d, p.definition, &base, 4) || !fetch(d, base, &shape, sizeof(shape)) ||
        (unsigned)shape.width > 256 || (unsigned)shape.height > 256) return false;
    *g = (Glyph){(int64_t)p.pos.x + shape.origin.x + origin.x,
                 (int64_t)p.pos.y + shape.origin.y + origin.y,
                 (unsigned)shape.width, (unsigned)shape.height, *used};
    unsigned n = glyph_bytes(g);
    if (!n) return true;
    if (sizeof(shape) + n - 1 > UINT32_MAX - base || n > TEXT_BITMAP_LIMIT - *used) return false;
    unsigned words = (*used + n + 3) / 4;
    if (words > d->capacity && !reserve(d, words > 2*d->capacity ? words : 2*d->capacity)) return false;
    for (unsigned i = 0; i < n; i += ND2_PAGE) {
        unsigned size = n - i < ND2_PAGE ? n - i : ND2_PAGE;
        if (!fetch(d, base + (uint32_t)sizeof(shape) + i, (uint8_t *)d->scratch + *used + i, size))
            return false;
    }
    *used += n;
    return true;
}

#include "nd2_effects.h"
#include "nd2_output.h"

static bool stage_text(ND2 *d, Glyph *glyphs, const GlyphPos *pos, unsigned count, Point origin)
{
    unsigned used = 0;
    if (count == 1) return stage_glyph(d, glyphs, pos[0], origin, &used);
    // One GLYPHPOS batch can point to the same GLYPHDEF many
    // times. Reuse only our staged bits, never a guest mapping.
    // Neither handles nor definitions identify a glyph in later calls.
    uint16_t recent[64] = {0};
    for (unsigned i = 0; i < count; ++i) {
        uint32_t ref = pos[i].definition;
        unsigned slot = ((ref >> 3) ^ (ref >> 9)) & 63;
        unsigned prev = recent[slot];
        if (!prev || pos[prev-1].definition != ref) {
            if (!stage_glyph(d, &glyphs[i], pos[i], origin, &used)) return false;
            recent[slot] = (uint16_t)(i + 1);
            continue;
        }
        unsigned j = prev - 1;
        glyphs[i] = glyphs[j];
        glyphs[i].x += (int64_t)pos[i].pos.x - pos[j].pos.x;
        glyphs[i].y += (int64_t)pos[i].pos.y - pos[j].pos.y;
        // Keep the same work bound for a string of large glyphs.
        unsigned n = glyph_bytes(&glyphs[i]);
        if (n > TEXT_BITMAP_LIMIT - used) return false;
        used += n;
    }
    return true;
}

// In this optional direct layout GDI may leave either coordinate
// undefined after the first glyph. Work only on our private copy.
static bool text_positions(GlyphPos *pos, unsigned count, unsigned flags, uint32_t increment)
{
    bool horizontal = (flags & ND2_TEXT_HORIZONTAL) != 0;
    bool vertical = (flags & ND2_TEXT_VERTICAL) != 0;
    if (!count || (flags & ~(ND2_TEXT_HORIZONTAL | ND2_TEXT_VERTICAL | ND2_TEXT_REVERSED)) ||
        (horizontal && vertical) || (increment && !horizontal && !vertical)) return false;
    int64_t step = increment;
    if (flags & ND2_TEXT_REVERSED) step = -step;
    for (unsigned i = 1; i < count; ++i) {
        if (horizontal) pos[i].pos.y = pos[0].pos.y;
        if (vertical) pos[i].pos.x = pos[0].pos.x;
        if (step) {
            // At most 256 glyphs, including when ulCharInc is UINT32_MAX.
            int64_t next = (horizontal ? pos[0].pos.x : pos[0].pos.y) + step*i;
            if (next < INT32_MIN || next > INT32_MAX) return false;
            if (horizontal) pos[i].pos.x = (int32_t)next;
            else pos[i].pos.y = (int32_t)next;
        }
    }
    return true;
}

static unsigned gdi(ND2 *d, unsigned *operation)
{
    enum { MAX_GLYPHS = 256, COPY_PEN = 13 };
    unsigned w, h;
    if ((!d->text && !d->effects && !d->scale) || !nd2_geometry(d, &w, &h)) return UNSUPPORTED;
    uint32_t address = d->state.address;
    Gdi q;
    if (!fetch(d, address, &q, sizeof(q)) || q.version != COMMAND_VERSION || q.command != GDI ||
        q.size < sizeof(q) || q.size > 0x1000000 || q.size - 1 > UINT32_MAX - address) return INVALID;
    *operation = q.operation;
    if (!(q.surfaces & 1) || q.clip_type > 2) return UNSUPPORTED;
    if (q.operation == 1) {
        // Solid COPY_PEN on the screen, with an optional opaque background.
        if (!d->text || q.arg[3] || (q.value[0] & 255) != COPY_PEN ||
            q.value[2] == UINT32_MAX || (q.arg[4] && q.value[3] == UINT32_MAX) ||
            (q.value[4] > 1 && !(d->gpu && q.glyphs && q.value[4] == ND2_TEXT_POSITIONED)) ||
            q.glyphs > MAX_GLYPHS || q.glyphs != q.value[1] ||
            q.stride != sizeof(GlyphPos)) return UNSUPPORTED;
    } else if (q.operation == STRETCH_BLT || q.operation == STRETCH_ROP) {
        if (!d->scale || !q.arg[0]) return UNSUPPORTED;
    } else if (!d->effects || !q.arg[0] ||
               (q.operation != LINE_TO && q.operation != GRADIENT &&
                q.operation != OVAL_ROWS && q.operation != OVAL_MIX &&
                q.operation != COLOR_KEY && q.operation != ALPHA_BLEND))
        return UNSUPPORTED;
    Rect clip[MAX_CLIPS], opaque = {0};
    unsigned count = 1;
    if (!q.clip_type) clip[0] = (Rect){0, 0, (int)w, (int)h};
    else if (q.clip_type == 1) clip[0] = visible(q.bounds, q.dst_origin, w, h);
    else {
        if (!q.count) return OK;
        if (q.count > MAX_CLIPS) return UNSUPPORTED;
        unsigned bytes = q.count * sizeof(Rect);
        if (!packet_part(&q, q.offset, bytes) || !fetch(d, address + q.offset, clip, bytes)) return INVALID;
        count = q.count;
        if (!regions(clip, &count, q.dst_origin, (Rect){0, 0, (int)w, (int)h}, w, h)) return UNSUPPORTED;
        if (!count) return OK;
    }
    if (q.operation == STRETCH_BLT || q.operation == STRETCH_ROP)
        return stretch(d, &q, w, h, clip, count);
    if (q.operation == OVAL_ROWS || q.operation == OVAL_MIX) return oval(d, &q, w, clip, count);
    if (q.operation == LINE_TO) return solid_line(d, &q, w, clip, count);
    if (q.operation == GRADIENT) return gradient(d, &q, w, h, clip, count);
    if (q.operation != 1) return composite(d, &q, w, h, clip, count);
    if (q.arg[4]) {
        if (!fetch(d, q.arg[4], &opaque, sizeof(opaque))) return INVALID;
        opaque = visible(opaque, q.dst_origin, w, h);
    }
    GlyphPos pos[MAX_GLYPHS];
    Glyph glyphs[MAX_GLYPHS];
    unsigned bytes = q.glyphs * sizeof(GlyphPos);
    if (bytes) {
        if (!q.value[4] && !packet_part(&q, q.extra, bytes)) return INVALID;
        if (!fetch(d, q.value[4] ? q.arg[10] : address + q.extra, pos, bytes)) return INVALID;
        if (q.value[4] == ND2_TEXT_POSITIONED &&
            !text_positions(pos, q.glyphs, q.value[5], q.value[6])) return UNSUPPORTED;
        if (!stage_text(d, glyphs, pos, q.glyphs, q.dst_origin)) return UNSUPPORTED;
    }

    for (unsigned i = 0; i < count; ++i) {
        Rect box;
        if (intersect(clip[i], opaque, &box)) {
            for (int y = box.top; y < box.bottom; ++y) {
                uint32_t *row = d->pixels + y*w;
                for (int x = box.left; x < box.right; ++x) row[x] = q.value[3];
            }
            touched(d, box.top * w * 4, box.bottom * w * 4);
        }
        for (unsigned j = 0; j < q.glyphs; ++j) {
            const Glyph *g = &glyphs[j];
            Rect r = {clamp_axis(g->x, w), clamp_axis(g->y, h),
                      clamp_axis(g->x + g->width, w), clamp_axis(g->y + g->height, h)};
            if (!intersect(clip[i], r, &box)) continue;
            unsigned stride = (g->width + 7) / 8;
            unsigned first = (unsigned)(box.left - g->x), end = (unsigned)(box.right - g->x);
            if (end == first + 1) {
                const uint8_t *p = (const uint8_t *)d->scratch + g->offset + (first >> 3);
                unsigned mask = 128u >> (first & 7);
                for (int y = box.top; y < box.bottom; ++y)
                    if (p[(y - g->y)*stride] & mask) d->pixels[y*w+box.left] = q.value[2];
                touched(d, box.top * w * 4, box.bottom * w * 4);
                continue;
            }
            unsigned start = first >> 3, last = (end - 1) >> 3;
            unsigned head = 255u >> (first & 7), tail = 255u << (7 - ((end - 1) & 7));
            for (int y = box.top; y < box.bottom; ++y) {
                const uint8_t *bits = (const uint8_t *)d->scratch + g->offset + (y - g->y)*stride;
                uint32_t *row = d->pixels + y*w;
                // Monochrome GDI rows are MSB first and byte aligned.
                // Visit only inked pixels inside this clip, including
                // when the first and last masks apply to the same byte.
                for (unsigned i = start; i <= last; ++i) {
                    unsigned mask = bits[i];
                    if (i == start) mask &= head;
                    if (i == last) mask &= tail;
                    if (mask == 255) {
                        unsigned x = box.left + (i*8 - first);
                        for (unsigned k = 0; k < 8; ++k) row[x+k] = q.value[2];
                        continue;
                    }
                    while (mask) {
                        unsigned bit = i*8 + 7 - (unsigned)__builtin_ctz(mask);
                        row[box.left + (bit - first)] = q.value[2];
                        mask &= mask - 1;
                    }
                }
            }
            touched(d, box.top * w * 4, box.bottom * w * 4);
        }
    }
    return OK;
}

bool nd2_request(ND2 *d, void *packet, unsigned bytes)
{
    return packet && fetch(d, d->state.address, packet, bytes);
}

static bool plane_bounds(const ND2 *d, const ND2Plane *p, const ND2Rect *r,
                         unsigned w, unsigned h, bool texture)
{
    bool fp = r->version == ND2_RECT_FLOAT;
    unsigned step = fp ? rs8_target_bytes(r->bits) : r->bits / 8;
    if (!step || ((fp || texture) && p->base < ND2_DD_FIRST)) return false;
    bool hidden = p->base >= ND2_DD_FIRST && nd2_paged(d->state.active);
    unsigned width = texture ? RS8_TEXTURE_MAX :
                     hidden && nd2_large_targets(d) ? ND2_GPU_LARGE_EDGE : ND2_GPU_PITCH;
    unsigned rows = width > ND2_GPU_PITCH ? width :
                    hidden && nd2_tall_targets(d) ? ND2_GPU_MAX_ROWS : ND2_GPU_ROWS;
    unsigned pitch = width * (texture ? (step > 4 ? step : 4) : fp ? step : 4);
    unsigned align = texture ? step - 1 : 3;
    if (!p->width || !p->height || p->width > width || p->height > rows ||
        p->pitch < p->width * step || p->pitch > pitch || ((p->pitch | p->base) & align) ||
        p->x >= p->width || p->y >= p->height || r->width > p->width - p->x ||
        r->height > p->height - p->y) return false;
    if (!p->base) return p->width == w && p->height == h && p->pitch == w * step;
    unsigned span = p->pitch * p->height;
    unsigned limit = texture ? nd2_texture_end(d) : ND2_DD_END;
    if (p->base < ND2_DD_FIRST || span > limit || p->base > limit - span) return false;
    // Pending flips have already drained. A hidden texture or floating target
    // can have a greater pixel size than the current scan page.
    unsigned visible = w*h*(d->state.active == ND2_RGB565 ? 2 : 4);
    return (!texture && !fp) || p->base + span <= d->scan_base || p->base >= d->scan_base + visible;
}

// Sample at destination pixel centres. Keep the exact fractional part
// in units of 1/(2*dest) and clamp to the source rectangle, including
// its half-texel border. A one-pixel crop never reads the next pixel.
typedef struct { uint16_t first, second, weight; } ScaleTap;
static ScaleTap scale_tap(unsigned i, unsigned src, unsigned dest, bool linear)
{
    unsigned n = (2*i + 1)*src, d = 2*dest;
    if (!linear) return (ScaleTap){n/d, n/d, 0};
    if (n <= dest) return (ScaleTap){0, 0, 0};
    n -= dest;
    unsigned x = n/d;
    if (x >= src-1) return (ScaleTap){src-1, src-1, 0};
    return (ScaleTap){x, x+1, n%d};
}

// Packed 4:2:2 shares Cb/Cr between an even and an odd source pixel.
// Locate the pair in the original row before applying the crop. Use
// studio-range BT.601 and round once before RGB filtering.
static inline unsigned yuv_pixel(const uint8_t *row, unsigned x, unsigned version)
{
    unsigned pair;
    memcpy(&pair, row + (x & ~1u)*2, sizeof pair);
    return rs8_422_color(pair, x, version == ND2_RECT_UYVY);
}

static inline unsigned scale_pixel(const uint8_t *row, unsigned x, unsigned bytes, const ND2Rect *q)
{
    if (nd2_rect_yuv(q->version)) return yuv_pixel(row, q->source.x + x, q->version);
    unsigned v = 0;
    memcpy(&v, row + x*bytes, bytes);
    return v;
}

// A point copy preserves all stored bits. For linear interpolation,
// skip a zero-weight neighbour, including when it holds NaN or infinity.
static float fp_lerp(float a, const uint8_t *next, unsigned size, unsigned n, unsigned d)
{
    if (!n) return a;
    // Double intermediates avoid overflowing two finite FP32 endpoints.
    return (float)(((double)a * (d - n) + (double)rs8_read_channel(next, size) * n) / d);
}

// Round once per native lane. Two 16-bit lanes or 10:10:10:2 fit a
// word. A 16-bit lane times the area of the filter needs 64 bits.
static void unorm_scale(uint8_t *dst, const uint8_t *a, const uint8_t *b, const ND2Rect *q,
                        ScaleTap s, ScaleTap t, unsigned step)
{
    unsigned dx = 2*q->width, dy = 2*q->height;
    for (unsigned k = 0; k < step; k += 4) {
        uint32_t p, r, u, z, packed = 0;
        memcpy(&p, a + s.first*step + k, 4);
        memcpy(&r, a + s.second*step + k, 4);
        memcpy(&u, b + s.first*step + k, 4);
        memcpy(&z, b + s.second*step + k, 4);
        unsigned n = rs8_unorm_word_channels(q->bits);
        for (unsigned i = 0; i < n; ++i) {
            unsigned mask = rs8_unorm_limit(q->bits, i), shift = rs8_unorm_shift(q->bits, i);
            uint64_t top = ((p>>shift)&mask)*(dx-s.weight) + ((r>>shift)&mask)*s.weight;
            uint64_t bot = ((u>>shift)&mask)*(dx-s.weight) + ((z>>shift)&mask)*s.weight;
            packed |= (uint32_t)((top*(dy-t.weight) + bot*t.weight + dx*dy/2) / (dx*dy)) << shift;
        }
        memcpy(dst + k, &packed, 4);
    }
}

static void extended_fill(uint8_t *pixel, unsigned step, unsigned f, unsigned color)
{
    if (rs8_target_565(f)) {
        uint16_t rgb = ((color >> 8) & 0xf800) | ((color >> 5) & 0x7e0) | ((color >> 3) & 31);
        memcpy(pixel, &rgb, 2);
        return;
    }
    if (rs8_unorm_target(f)) {
        uint32_t words[2] = {0};
        for (unsigned i = 0; i < (f == RS8_G16R16 ? 2u : 4u); ++i) {
            unsigned s = i == 3 ? 24 : 16 - 8*i, shift = rs8_unorm_shift(f, i);
            unsigned v = (((color >> s) & 255) * rs8_unorm_limit(f, i) + 127) / 255;
            words[shift / 32] |= v << (shift & 31);
        }
        memcpy(pixel, words, step);
        return;
    }
    unsigned size = f >= RS8_R32F ? 4 : 2;
    for (unsigned i = 0; i < step / size; ++i) {
        unsigned shift = i == 3 ? 24 : 16 - 8*i;
        rs8_write_channel(pixel + i*size, size, ((color >> shift) & 255) * (1.f / 255.f));
    }
}

static void extended_scale(uint8_t *dst, const uint8_t *a, const uint8_t *b, const ND2Rect *q,
                     ScaleTap s, ScaleTap t, unsigned step)
{
    const uint8_t *first = a + s.first * step;
    if (!s.weight && !t.weight) {
        memcpy(dst, first, step);
        return;
    }
    if (rs8_unorm_target(q->bits)) {
        unorm_scale(dst, a, b, q, s, t, step);
        return;
    }
    unsigned size = q->bits >= RS8_R32F ? 4 : 2;
    for (unsigned k = 0; k < step; k += size) {
        float v = fp_lerp(rs8_read_channel(first+k,size), a+s.second*step+k, size, s.weight, 2*q->width);
        if (t.weight) {
            float u = fp_lerp(rs8_read_channel(b+s.first*step+k,size), b+s.second*step+k, size, s.weight, 2*q->width);
            v = (float)(((double)v * (2*q->height - t.weight) + (double)u * t.weight) / (2*q->height));
        }
        rs8_write_channel(dst+k, size, v);
    }
}

static inline unsigned scale_packed(unsigned p, unsigned r, unsigned u, unsigned z,
                                    unsigned sx, unsigned sy, unsigned dx, unsigned dy, unsigned bits)
{
    unsigned v = 0;
    // (255 + 0.5) * (2*2048)^2 fits in a DWORD. Round once
    // per channel, in the source's native 565 or XRGB range.
    for (unsigned k = 0; k < bits;) {
        unsigned width = bits == 32 ? 8 : k == 5 ? 6 : 5, mask = (1u << width) - 1;
        unsigned top = ((p>>k)&mask)*(dx-sx) + ((r>>k)&mask)*sx;
        unsigned bot = ((u>>k)&mask)*(dx-sx) + ((z>>k)&mask)*sx;
        v |= ((top*(dy-sy) + bot*sy + dx*dy/2) / (dx*dy)) << k;
        k += width;
    }
    return v;
}

static void scale_rect(uint8_t *dst, const uint8_t *src, const ND2Rect *q,
                       unsigned sw, unsigned sh, unsigned alpha_mask)
{
    bool linear = q->operation == ND2_RECT_LINEAR;
    bool fp = q->version == ND2_RECT_FLOAT;
    unsigned bytes = fp ? rs8_target_bytes(q->bits) : q->bits / 8, dx = 2*q->width, dy = 2*q->height;
    bool yuv = nd2_rect_yuv(q->version);
    // Keep the ordinary packed 5:6:5 interpolation for offscreen copies too.
    bool rgb565 = fp && rs8_target_565(q->bits);
    unsigned bits = yuv ? 32 : rgb565 ? 16 : q->bits;
    ScaleTap column[ND2_GPU_LARGE_EDGE];
    for (unsigned x = 0; x < q->width; ++x) column[x] = scale_tap(x, sw, q->width, linear);
    for (unsigned y = 0; y < q->height; ++y) {
        ScaleTap t = scale_tap(y, sh, q->height, linear);
        const uint8_t *a = src + t.first*q->source.pitch;
        const uint8_t *b = src + t.second*q->source.pitch;
        uint8_t *out = dst + y*q->target.pitch;
        for (unsigned x = 0; x < q->width; ++x) {
            ScaleTap s = column[x];
            if (fp && !rgb565) {
                extended_scale(out + x*bytes, a, b, q, s, t, bytes);
                continue;
            }
            unsigned v = scale_pixel(a, s.first, bytes, q);
            if (s.weight || t.weight) {
                unsigned p = v, r = scale_pixel(a, s.second, bytes, q);
                unsigned u = scale_pixel(b, s.first, bytes, q), z = scale_pixel(b, s.second, bytes, q);
                v = scale_packed(p, r, u, z, s.weight, t.weight, dx, dy, bits);
            }
            v |= alpha_mask;
            if (yuv && bytes == 2) v = ((v >> 8) & 0xf800) | ((v >> 5) & 0x7e0) | ((v >> 3) & 31);
            memcpy(out + x*bytes, &v, bytes);
        }
    }
}

#include "nd2_overlay.h"
#include "nd2_cursor.h"

// DirectDraw's display and off-screen surfaces share one local heap.
// A depth surface has one plane per sample, without a resolved
// colour page. Validate the whole allocation before copying any row.
static bool depth_allocation(const ND2 *d, const ND2Plane *p, const ND2Rect *q,
                             unsigned w, unsigned h, unsigned *end)
{
    if (p->base < ND2_DD_FIRST || p->width != q->width || p->height != q->height ||
        !plane_bounds(d, p, q, w, h, false)) return false;
    unsigned size = p->pitch * p->height * (q->color == 9 ? 3 : q->color);
    if (size > ND2_DD_END - p->base) return false;
    *end = p->base + size;
    unsigned visible = w*h*(d->state.active == ND2_RGB565 ? 2 : 4);
    return *end <= d->scan_base || p->base >= d->scan_base + visible;
}

static unsigned depth_copy(ND2 *d, const ND2Rect *q, unsigned w, unsigned h)
{
    if (!d->gpu || q->operation != ND2_RECT_COPY || (q->bits != 16 && q->bits != 32) ||
        (q->color != 1 && (q->width > ND2_GPU_PITCH || q->height > ND2_GPU_ROWS ||
         (q->color != 2 && q->color != 4 && !(q->color == 9 && d->banks9 && d->gpu_capacity >= 9))))) return INVALID;
    ND2Plane src = q->source, dst = q->target;
    unsigned fromEnd, toEnd;
    if (!depth_allocation(d, &src, q, w, h, &fromEnd) ||
        !depth_allocation(d, &dst, q, w, h, &toEnd) ||
        (src.base < toEnd && dst.base < fromEnd)) return INVALID;
    // Depth and stencil fields are opaque. Never copy the row padding.
    unsigned banks = q->color == 9 ? 3 : 1;
    unsigned rows = q->height * (q->color / banks), bytes = q->width * (q->bits / 8);
    for (unsigned i = 0; i < banks; ++i) {
        uint8_t *ram = i ? d->banks9->data[i-1] : (uint8_t *)d->pixels;
        if (src.pitch == bytes && dst.pitch == bytes)
            memcpy(ram + dst.base, ram + src.base, rows * bytes);
        else for (unsigned y = 0; y < rows; ++y)
            memcpy(ram + dst.base + y*dst.pitch, ram + src.base + y*src.pitch, bytes);
    }
    unsigned end = toEnd - dst.pitch + bytes;
    if (banks == 3) nd2_mark_banks9(d->banks9, dst.base, end);
    if (end > d->written) d->written = end;
    d->texture_epoch = 0;
    return OK;
}

// A source key protects matching pixels. A destination key permits
// writes only on a match. Test RGB and copy the entire source pixel.
enum { DD_PLAIN, DD_SOURCE_KEY, DD_DEST_KEY, DD_BOTH_KEYS = DD_SOURCE_KEY | DD_DEST_KEY };
typedef struct { unsigned src, dst; } DDColors;

static inline void dd_pixel(uint8_t *dst, const uint8_t *src, unsigned step,
                            unsigned mode, uint32_t mask, DDColors keys)
{
    if (mode & DD_DEST_KEY) {
        uint32_t old = 0;
        memcpy(&old, dst, step);
        if ((old & mask) != keys.dst) return;
    }
    uint32_t value = 0;
    memcpy(&value, src, step);
    if (!(mode & DD_SOURCE_KEY) || (value & mask) != keys.src) memcpy(dst, &value, step);
}

#if defined(__aarch64__) && !defined(RS_NO_NEON)
static inline uint8x16_t dd_match(uint8x16_t pixels, unsigned step, uint32_t key)
{
    if (step == 2)
        return vreinterpretq_u8_u16(vceqq_u16(vreinterpretq_u16_u8(pixels), vdupq_n_u16((uint16_t)key)));
    uint32x4_t rgb = vandq_u32(vreinterpretq_u32_u8(pixels), vdupq_n_u32(0xffffffu));
    return vreinterpretq_u8_u32(vceqq_u32(rgb, vdupq_n_u32(key)));
}
#endif

// A rightward shift within one row must consume the last pixel first.
static inline void copy_keyed(uint8_t *dst, const uint8_t *src, unsigned count,
                              unsigned step, unsigned mode, DDColors keys, bool backwards)
{
    unsigned i = 0;
#if defined(__aarch64__) && !defined(RS_NO_NEON)
    // Read both blocks before writing, even when the shift is one pixel.
    unsigned lanes = 16 / step, blocks = count / lanes;
    for (unsigned b = 0; b < blocks; ++b) {
        unsigned offset = backwards ? (count - (b+1)*lanes)*step : b*16;
        uint8x16_t s = vld1q_u8(src + offset);
        uint8x16_t d = vld1q_u8(dst + offset);
        uint8x16_t write = mode & DD_DEST_KEY ? dd_match(d, step, keys.dst) : vdupq_n_u8(255);
        if (mode & DD_SOURCE_KEY) write = vbicq_u8(write, dd_match(s, step, keys.src));
        vst1q_u8(dst + offset, vbslq_u8(write, s, d));
    }
    i = blocks * lanes;
#endif
    uint32_t mask = step == 2 ? 0xffffu : 0xffffffu;
    for (; i < count; ++i) {
        unsigned offset = (backwards ? count - i - 1 : i) * step;
        dd_pixel(dst + offset, src + offset, step, mode, mask, keys);
    }
}

// Keep step and mode constant in the pixel loops. In particular, the
// short tail of a 16-bit blit must not need variable-sized memcpy calls.
static void keyed_row(uint8_t *dst, const uint8_t *src, unsigned width, bool packed,
                      bool backwards, unsigned mode, DDColors keys)
{
    if (mode == DD_SOURCE_KEY) {
        if (packed) copy_keyed(dst, src, width, 2, DD_SOURCE_KEY, keys, backwards);
        else copy_keyed(dst, src, width, 4, DD_SOURCE_KEY, keys, backwards);
    } else if (mode == DD_DEST_KEY) {
        if (packed) copy_keyed(dst, src, width, 2, DD_DEST_KEY, keys, backwards);
        else copy_keyed(dst, src, width, 4, DD_DEST_KEY, keys, backwards);
    } else {
        if (packed) copy_keyed(dst, src, width, 2, DD_BOTH_KEYS, keys, backwards);
        else copy_keyed(dst, src, width, 4, DD_BOTH_KEYS, keys, backwards);
    }
}

// The caller has validated both crops and ruled out overlap. Reverse
// whole pixels, keeping the X byte on copies and ignoring it for keys.
static inline void mirror_row(uint8_t *dst, const uint8_t *src, const ND2Rect *q,
                              unsigned step, unsigned mode, DDColors keys)
{
    uint32_t mask = step == 2 ? 0xffffu : 0xffffffu;
    for (unsigned x = 0; x < q->width; ++x) {
        dd_pixel(dst + x * step, src + (q->width - 1 - x) * step, step, mode, mask, keys);
    }
}

static void dd_stretch(uint8_t *out, const uint8_t *in, const ND2Rect *q,
                       unsigned sw, unsigned sh, unsigned mirror, unsigned mode, unsigned step, DDColors keys)
{
    // plane_bounds limits both axes to 2048 pixels. Cache the byte
    // offsets once per rectangle, including non-integral reductions.
    uint16_t offsets[ND2_GPU_LARGE_EDGE];
    uint32_t mask = step == 2 ? 0xffffu : 0xffffffu;
    for (unsigned x = 0; x < q->width; ++x) {
        unsigned dx = mirror & ND2_RECT_MIRROR_X ? q->width - 1 - x : x;
        offsets[dx] = (uint16_t)(step * nd2_dd_sample(x, sw, q->width, mirror != 0, true));
    }
    for (unsigned y = 0; y < q->height; ++y) {
        unsigned dy = mirror & ND2_RECT_MIRROR_Y ? q->height - 1 - y : y;
        uint8_t *dst = out + dy * q->target.pitch;
        const uint8_t *src = in + nd2_dd_sample(y, sh, q->height, mirror != 0, false) * q->source.pitch;
        for (unsigned x = 0; x < q->width; ++x) {
            dd_pixel(dst + x * step, src + offsets[x], step, mode, mask, keys);
        }
    }
}

// Validate the whole request before writing. Distinct allocations must
// not alias, but a scroll within a single surface is well-defined.
static unsigned dd_rectangle(ND2 *d)
{
    unsigned w, h;
    if (!d->accelerate || !nd2_geometry(d, &w, &h)) return UNSUPPORTED;
    bool packed = d->state.active == ND2_RGB565;
    if (!nd2_paged(d->state.active) && (w != 1024 || h != 768)) return UNSUPPORTED;
    ND2Rect q;
    if (!nd2_request(d, &q, sizeof q)) return INVALID;
    unsigned mask = packed ? 0xffffu : 0xffffffu;
    DDColors keys = {q.color & mask, q.color & mask};
    bool dual = nd2_dual_key(q.version);
    if (dual) {
        // The extra word may cross a guest page. Fetch only after the
        // size check and require the same prefix in the full snapshot.
        ND2DualRect pair;
        if (q.size != sizeof pair || !nd2_request(d, &pair, sizeof pair) ||
            memcmp(&pair.rect, &q, sizeof q)) return INVALID;
        keys.dst = pair.dest_color & mask;
    } else if (q.size != sizeof q) return INVALID;
    if (q.version == ND2_RECT_DEPTH) return depth_copy(d, &q, w, h);
    bool stretch = q.version == ND2_RECT_DD_SCALE || q.version == ND2_RECT_DD_SCALE_KEYED ||
                   q.version == ND2_RECT_DD_SCALE_DEST || q.version == ND2_RECT_DD_SCALE_DUAL;
    unsigned keyed = dual ? DD_BOTH_KEYS : DD_PLAIN;
    if (q.version == ND2_RECT_KEYED || q.version == ND2_RECT_DD_SCALE_KEYED) keyed = DD_SOURCE_KEY;
    if (q.version == ND2_RECT_DEST_KEYED || q.version == ND2_RECT_DD_SCALE_DEST) keyed = DD_DEST_KEY;
    unsigned mirror = q.operation & (ND2_RECT_MIRROR_X | ND2_RECT_MIRROR_Y);
    unsigned sw = 0, sh = 0;
    if (stretch) {
        if (!d->gpu || q.operation != (ND2_RECT_POINT | mirror)) return INVALID;
        sw = q.width >> 16;
        sh = q.height >> 16;
        q.width &= 65535;
        q.height &= 65535;
        if (!sw || !sh || (sw == q.width && sh == q.height)) return INVALID;
        q.operation = ND2_RECT_POINT;
        q.version = ND2_RECT_VERSION;
    } else if (mirror) {
        if (!d->gpu || (!keyed && q.version != ND2_RECT_VERSION) ||
            q.operation != (ND2_RECT_COPY | mirror)) return INVALID;
        q.operation = ND2_RECT_COPY;
    }
    if (keyed && !stretch) {
        if (!d->gpu || q.operation != ND2_RECT_COPY) return INVALID;
        q.version = ND2_RECT_VERSION;
    }
    unsigned banks = q.operation & (ND2_RECT_REPEAT9 | ND2_RECT_PAIR9);
    q.operation &= ~banks;
    bool paired = banks == ND2_RECT_PAIR9;
    if (banks) {
        if (!d->gpu || !d->banks9 || d->gpu_capacity < 9 || !nd2_paged(d->state.active) ||
            q.target.base < ND2_DD_FIRST || q.target.width > ND2_GPU_PITCH ||
            q.target.height > ND2_GPU_ROWS || q.operation == ND2_RECT_PROBE) return INVALID;
        // Only R5G6B5 has multisample planes among the typed attachments.
        if ((q.version == ND2_RECT_FLOAT || q.version == ND2_RECT_FLOAT_TEXTURE) &&
            (!rs8_target_565(q.bits) || d->state.active != ND2_XRGB)) return INVALID;
        if (paired) {
            // Each source bank must be a surface. Texture sources have
            // a single image and can only be broadcast to all banks.
            if (q.operation != ND2_RECT_COPY || q.source.base < ND2_DD_FIRST ||
                q.source.width > ND2_GPU_PITCH || q.source.height > ND2_GPU_ROWS ||
                (q.version != ND2_RECT_VERSION && q.version != ND2_RECT_OPAQUE &&
                 q.version != ND2_RECT_FLOAT)) return INVALID;
        } else if (banks != ND2_RECT_REPEAT9) return INVALID;
    }
    bool texture = q.version == ND2_RECT_TEXTURE || q.version == ND2_RECT_FLOAT_TEXTURE ||
                   q.version == ND2_RECT_OPAQUE_TEXTURE;
    bool opaque = q.version == ND2_RECT_OPAQUE || q.version == ND2_RECT_OPAQUE_TEXTURE;
    if (opaque && (q.bits != 32 || q.source.base == q.target.base)) return INVALID;
    if (texture || opaque) {
        if (!d->gpu || (q.operation != ND2_RECT_COPY && q.operation != ND2_RECT_POINT &&
                        q.operation != ND2_RECT_LINEAR)) return INVALID;
        q.version = q.version == ND2_RECT_FLOAT_TEXTURE ? ND2_RECT_FLOAT : ND2_RECT_VERSION;
    }
    bool fp = q.version == ND2_RECT_FLOAT;
    bool yuv = nd2_rect_yuv(q.version);
    if (yuv) {
        if (!d->gpu || (q.operation != ND2_RECT_POINT && q.operation != ND2_RECT_LINEAR)) return INVALID;
    } else if (fp ? !d->gpu || !rs8_target_bytes(q.bits) : q.version != ND2_RECT_VERSION) return INVALID;
    if (q.operation == ND2_RECT_PROBE) return OK;
    if ((!fp && q.bits != (packed ? 16u : 32u)) || !q.width || !q.height ||
        !plane_bounds(d, &q.target, &q, w, h, false)) return INVALID;
    ND2Plane dst = q.target, src = q.source;
    unsigned step = fp ? rs8_target_bytes(q.bits) : q.bits / 8, span = q.width * step;
    unsigned top = dst.base + dst.y * dst.pitch + dst.x * step;
    unsigned end = top + (q.height - 1) * dst.pitch + span;
    uint8_t *ram = (uint8_t *)d->pixels;
    if (stretch) {
        ND2Rect crop = q;
        crop.width = sw;
        crop.height = sh;
        if (q.width > ND2_GPU_LARGE_EDGE || !plane_bounds(d, &src, &crop, w, h, false)) return INVALID;
        if (src.base == dst.base) {
            if (src.pitch != dst.pitch || src.width != dst.width || src.height != dst.height ||
                (src.x < dst.x + q.width && dst.x < src.x + sw &&
                 src.y < dst.y + q.height && dst.y < src.y + sh)) return INVALID;
        } else if (src.base < dst.base + dst.pitch * dst.height &&
                   dst.base < src.base + src.pitch * src.height) return INVALID;
        unsigned from = src.base + src.y * src.pitch + src.x * step;
        if (packed) dd_stretch(ram + top, ram + from, &q, sw, sh, mirror, keyed, 2, keys);
        else dd_stretch(ram + top, ram + from, &q, sw, sh, mirror, keyed, 4, keys);
        if (d->track_gdi) ++d->dd_stretch_blits;
    } else if (q.operation == ND2_RECT_COPY) {
        if (!plane_bounds(d, &src, &q, w, h, texture)) return INVALID;
        if (src.base == dst.base) {
            if (texture || src.pitch != dst.pitch || src.width != dst.width || src.height != dst.height)
                return INVALID;
            if (mirror && src.x < dst.x + q.width && dst.x < src.x + q.width &&
                src.y < dst.y + q.height && dst.y < src.y + q.height) return INVALID;
        } else if (src.base < dst.base + dst.pitch * dst.height &&
                   dst.base < src.base + src.pitch * src.height) return INVALID;
        bool reverse = dst.base == src.base && dst.y > src.y;
        unsigned from = src.base + src.y * src.pitch + src.x * step;
        if (keyed && !(mirror & ND2_RECT_MIRROR_X)) {
            bool backwards = src.base == dst.base && src.y == dst.y && dst.x > src.x;
            for (unsigned i = 0; i < q.height; ++i) {
                unsigned y = reverse ? q.height - i - 1 : i;
                unsigned sy = (mirror & ND2_RECT_MIRROR_Y) ? q.height - y - 1 : y;
                keyed_row(ram + top + y*dst.pitch, ram + from + sy*src.pitch,
                          q.width, packed, backwards, keyed, keys);
            }
        } else for (unsigned i = 0; i < q.height; ++i) {
            unsigned y = reverse ? q.height - i - 1 : i;
            unsigned sy = (mirror & ND2_RECT_MIRROR_Y) ? q.height - y - 1 : y;
            for (unsigned k = 0; k < (paired ? 3u : 1u); ++k) {
                uint8_t *page = k ? d->banks9->data[k-1] : ram;
                uint8_t *target = page + top + y * dst.pitch;
                const uint8_t *source = page + from + sy * src.pitch;
                if (mirror & ND2_RECT_MIRROR_X) {
                    if (packed) mirror_row(target, source, &q, 2, keyed, keys);
                    else mirror_row(target, source, &q, 4, keyed, keys);
                } else if (opaque) {
                    // Both rows are DWORD aligned and the allocations are disjoint.
                    const uint32_t *in = (const uint32_t *)source;
                    uint32_t *out = (uint32_t *)target;
                    for (unsigned x = 0; x < q.width; ++x) out[x] = in[x] | 0xff000000u;
                } else memmove(target, source, span);
            }
        }
    } else if (q.operation == ND2_RECT_POINT || q.operation == ND2_RECT_LINEAR) {
        ND2Rect crop = q;
        crop.width = q.color & 65535;
        crop.height = q.color >> 16;
        if (yuv) {
            if (src.base < ND2_DD_FIRST || (src.width & 1)) return INVALID;
            crop.bits = 16;
        }
        if (!crop.width || !crop.height || !plane_bounds(d, &src, &crop, w, h, texture) ||
            (src.base < dst.base + dst.pitch * dst.height && dst.base < src.base + src.pitch * src.height))
            return INVALID;
        if (yuv && src.base < d->scan_base + w*h*step && d->scan_base < src.base + src.pitch*src.height)
            return INVALID;
        unsigned from = src.base + src.y * src.pitch + (yuv ? 0 : src.x * step);
        scale_rect(ram + top, ram + from, &q, crop.width, crop.height, opaque ? 0xff000000u : 0);
        if (yuv) {
            if (q.version == ND2_RECT_YUY2) ++d->yuy2_blits;
            else ++d->uyvy_blits;
            if (q.operation == ND2_RECT_LINEAR) ++d->yuv_linear;
        }
    } else if (q.operation == ND2_RECT_FILL && fp) {
        uint8_t pixel[16];
        extended_fill(pixel, step, q.bits, q.color);
        for (unsigned y = 0; y < q.height; ++y) for (unsigned x = 0; x < q.width; ++x)
            memcpy(ram + top + y*dst.pitch + x*step, pixel, step);
    } else if (q.operation == ND2_RECT_FILL) {
        for (unsigned y = 0; y < q.height; ++y) {
            uint8_t *row = ram + top + y * dst.pitch;
            if (packed) {
                for (unsigned x = 0; x < q.width; ++x) memcpy(row + 2*x, &q.color, 2);
            } else {
                for (unsigned x = 0; x < q.width; ++x) memcpy(row + 4*x, &q.color, 4);
            }
        }
    } else return UNSUPPORTED;
    if (banks) {
        if (!paired) {
            // A fill, converted image or resolved source has the same
            // value in all banks. Copy only the rectangle, not padding.
            for (unsigned y = 0; y < q.height; ++y) {
                unsigned at = top + y * dst.pitch;
                memcpy(d->banks9->data[0] + at, ram + at, span);
                memcpy(d->banks9->data[1] + at, ram + at, span);
            }
        }
        nd2_mark_banks9(d->banks9, top, end);
    }
    if (!fp && !mirror && !keyed && d->display_event && q.operation == ND2_RECT_COPY && top == d->scan_base &&
        q.width == w && q.height == h && span == dst.pitch && src.base != dst.base &&
        !src.x && !src.y && src.pitch == span)
        d->display_event(d, ND2_DISPLAY_COPY, src.base);
    if (keyed && d->track_gdi) {
        if (keyed == DD_BOTH_KEYS) ++d->dd_dual_blits;
        else if (keyed == DD_DEST_KEY) ++d->dd_dest_blits;
        else ++d->dd_keyed_blits;
    }
    // An off-screen DirectDraw allocation may also contain texels.
    d->texture_epoch = 0;
    if (!fp && end > d->scan_base && top < d->scan_base + w*h*step) touched(d, top, end);
    else if (end > d->written) d->written = end;
    return OK;
}

static unsigned set_ramp(ND2 *d)
{
    if (!d->gpu || !d->output || !nd2_paged(d->state.active)) return UNSUPPORTED;
    uint16_t data[3][256];
    if (!nd2_request(d, data, sizeof data)) return INVALID;
    ND2Ramp ramp;
    // On Windows 2000 both D3D8 and D3D9 return 0..255 WORDs for
    // the initial table. Treat only this exact triplet as a restore.
    // Truncating its high bytes would turn the entire screen black.
    bool identity = true, nt5_default = true;
    for (unsigned i = 0; i < 256; ++i) {
        if (data[0][i] != i || data[1][i] != i || data[2][i] != i) nt5_default = false;
        ramp.red[i] = data[0][i] >> 8;
        ramp.green[i] = data[1][i] >> 8;
        ramp.blue[i] = data[2][i] >> 8;
        if (ramp.red[i] != i || ramp.green[i] != i || ramp.blue[i] != i) identity = false;
    }
    if (identity || nt5_default) {
        if (!d->ramp) return OK;
        free(d->ramp);
        d->ramp = NULL;
    } else {
        if (!d->ramp) {
            d->ramp = malloc(sizeof ramp);
            if (!d->ramp) return INVALID;
        } else if (!memcmp(d->ramp, &ramp, sizeof ramp)) return OK;
        *d->ramp = ramp;
    }
    // The framebuffer itself need not have changed. Invalidate all
    // expanded pixels, including those outside the last dirty strip.
    d->composited = false;
    d->dirty = true;
    return OK;
}

static unsigned command(ND2 *d, unsigned op)
{
    if (d->swap.request) {
        nd2_check_swap(d);
        // The driver waits before reusing the front/back pair. A raw
        // submission must not race the scheduled page or its render ID.
        if (d->swap.request && (op == ND2_RECT || op == BLIT || op == GDI || op == OUTPUT))
            return INVALID;
    }
    if (op == ND2_SET_POINTER) {
        // A pointer packet lives in guest RAM. It does not read or write
        // the page still owned by an in-flight draw.
        if (!d->gpu || !d->output || !nd2_paged(d->state.active)) return UNSUPPORTED;
        return pointer_command(d, op);
    }
    if (op == ND2_SET_OVERLAY || op == ND2_HIDE_OVERLAY) return overlay_command(d, op);
    if (op == ND2_SET_RAMP) return set_ramp(d);
    if (op == ND2_FILTER_ON || op == ND2_FILTER_OFF || op == ND2_1555_ON || op == ND2_1555_OFF) {
        if (!d->gpu || !d->output || d->state.active != ND2_RGB565) return UNSUPPORTED;
        bool enabled = op == ND2_FILTER_ON || op == ND2_1555_ON;
        bool *flag = op == ND2_FILTER_ON || op == ND2_FILTER_OFF ? &d->smooth : &d->argb1555;
        if (enabled != *flag) {
            if (flag == &d->argb1555 && (d->lfb.window || (enabled && (d->swap.request || d->overlay.format)))) return INVALID;
            nd2_sync(d);
            *flag = enabled;
            d->composited = false;
            d->dirty = true;
        }
        return OK;
    }
    if (op == ND2_LFB_BEGIN || op == ND2_LFB_END) return nd2_lfb_command(d, op);
    if (op == OUTPUT && !output_enabled(d) && !box_enabled(d)) return UNSUPPORTED;
    if (op == ND2_RECT || op == SELECT || op == POINTER || op == BLIT || op == GDI || op == OUTPUT)
        nd2_sync(d);
    if (op == ND2_RECT) return dd_rectangle(d);
    if (nd2_paged(d->state.active) && (op == POINTER ||
        ((op == BLIT || op == GDI) && (d->state.active == ND2_RGB565 || d->scan_base))))
        return UNSUPPORTED;
    if (op == BLIT) return blit(d);
    if (op == GDI) {
        // Count complete packets at the host boundary. A Windows call can
        // issue several packets or fall back without sending one at all.
        unsigned operation = 0;
        unsigned result = gdi(d, &operation);
        if (d->track_gdi && operation && operation < sizeof d->gdi_calls / sizeof d->gdi_calls[0]) {
            if (result == OK) ++d->gdi_calls[operation].accepted;
            else ++d->gdi_calls[operation].declined;
        }
        return result;
    }
    if (op == OUTPUT) {
        unsigned result = output_rect(d);
        if (d->track_gdi) {
            if (result == OK) ++d->output_calls.accepted;
            else ++d->output_calls.declined;
        }
        return result;
    }
    if (op == POINTER) return pointer_command(d, op);
    unsigned size;
    switch (op) {
    case TEST: size = 20; break;
    case INFO: size = 16; break;
    case MODE: size = 52; break;
    case SELECT: size = 12; break;
    default: return d->extension && !d->swap.request ? d->extension(d, op) : UNSUPPORTED;
    }
    uint32_t data[13];
    Span packet;
    if (!map(d, &packet, d->state.address, size, op != SELECT)) return INVALID;
    receive(packet, data);
    if (data[0] != COMMAND_VERSION || data[1] != size) return INVALID;
    if (op == TEST) {
        Span other;
        uint32_t pair[2];
        if (!map(d, &other, data[4], sizeof(pair), true)) return INVALID;
        receive(other, pair);
        // The driver's standard transport self-test.
        data[3] = data[2] ^ 0xa5a55a5au;
        pair[1] = pair[0] ^ 0xa5a55a5au;
        reply(packet, data);
        reply(other, pair);
        return OK;
    }
    if (op == INFO) {
        // Keep the public NPDISP desktop list and its indices unchanged.
        data[2] = DESKTOP_COUNT;
        data[3] = d->state.mode < DESKTOP_COUNT ? d->state.mode : 0;
    } else {
        unsigned i = data[2];
        if (i >= DESKTOP_COUNT || modes[i].width * modes[i].height > ND2_SIZE / 4) return INVALID;
        if (op == SELECT) {
            select_mode(d, i, 1);
            return OK;
        }
        const uint32_t format[] = {modes[i].width, modes[i].height, 32, modes[i].width * 4,
                                   0xff0000, 0xff00, 0xff, 8, 8, 8};
        memcpy(data + 3, format, sizeof(format));
    }
    reply(packet, data);
    return OK;
}

static uint32_t raster_clock(const ND2 *d, bool poll, unsigned *column, uint32_t *retrace)
{
    const ND2State *s = &d->state;
    if (!d->gpu || !d->display_clock || !nd2_paged(s->active) || !paged_mode(s->mode)) return 0;
    static const Size timings[MODE_COUNT] = {
        {800, 525}, {1056, 628}, {1344, 806},
#define GAME_TOTAL(i,id,w,h,ht,vt) [DESKTOP_COUNT + (i)] = {ht, vt},
        ND2_EXTRA_MODES(GAME_TOTAL)
#undef GAME_TOTAL
    };
    Size total = timings[s->mode];
    uint32_t hz = 0;
    uint64_t ticks = d->display_clock(&hz, poll ? 10000 : 0);
    if (!hz) return 0;
    // Split before multiplying, even for machines left on for years.
    uint64_t scaled = ticks % hz * 60;
    uint32_t frame = (uint32_t)(ticks / hz) * 60u + (uint32_t)(scaled / hz);
    uint64_t phase = scaled % hz * total.height;
    unsigned line = (unsigned)(phase / hz);
    if (column) *column = (unsigned)(phase % hz * total.width / hz);
    // Count the start of blanking, not line zero. Keep all 32 bits so
    // a pause across a 16-bit raster counter wrap cannot look immediate.
    if (retrace) *retrace = frame + (line >= modes[s->mode].height);
    return (frame << 16) | ND2_RASTER_VALID | line |
           (line >= modes[s->mode].height ? ND2_VBLANK : 0);
}

static uint32_t raster(const ND2 *d, bool poll, unsigned *column)
{
    return raster_clock(d, poll, column, NULL);
}

// Voodoo2 fbiSwapHistory, section 5.40. Immediate, queued and deferred
// image flips all arrive here when the new page is ready for display.
void nd2_record_flip(ND2 *d)
{
    uint32_t now;
    if (!raster_clock(d, false, NULL, &now)) {
        d->recording_swaps = false;
        return;
    }
    uint32_t elapsed = now - d->history.retrace;
    d->history.retrace = now;
    d->history.packed = (d->history.packed << 4) | (elapsed < 15 ? elapsed : 15u);
}

static void show_page(ND2 *d, uint32_t base)
{
    d->swap = (ND2Swap){0};
    d->scan_base = base;
    if (d->display_event) d->display_event(d, ND2_DISPLAY_FLIP, base);
    d->composited = false;
    d->dirty = true;
    nd2_present_flip(d);
}

// The next sample may miss blanking altogether. Line zero starts a new
// period, including at the 16-bit counter wrap. A lost clock must never
// leave the old page locked indefinitely.
static void check_edge(ND2 *d, uint32_t sample)
{
    if ((sample & (ND2_RASTER_VALID | ND2_VBLANK)) == ND2_RASTER_VALID &&
        (sample >> 16) == (d->swap.request >> 16)) return;
    show_page(d, d->swap.target);
}

void nd2_check_swap(ND2 *d)
{
    if (d->swap.request) check_edge(d, raster(d, false, NULL));
}

// The public NPDISP 0.4 transport shares the desktop register page
// with RS-GPU. Paged modes always retain their original scan register.
static bool submitting(const ND2 *d)
{
    return d->submit && !nd2_paged(d->state.active);
}

static bool drawing_ports(const ND2 *d)
{
    return d->gpu && d->accelerate;
}

static uint32_t reg_read(const ND2 *d, unsigned offset)
{
    const ND2State *s = &d->state;
    switch (offset) {
    case 0x00: return 0x3244504e;
    case 0x04: return 0x10003;
    case 0x08: return s->active ? modes[s->mode].width : s->width;
    case 0x0c: return s->active ? modes[s->mode].height : s->height;
    case 0x10: return !s->active ? s->depth : s->active == ND2_RGB565 ? 16 : 32;
    case 0x14: return !s->active ? s->stride : modes[s->mode].width * (s->active == ND2_RGB565 ? 2 : 4);
    case ND2_QUEUE_FLIP: return d->gpu && d->display_clock && d->output ? ND2_QUEUE_V1 : 0;
    case ND2_SCAN:
        if (submitting(d)) return d->submit_status;
        return d->swap.request ? d->swap.target : d->scan_base;
    case ND2_HAS_GPU: return d->gpu ? ND2_GPU_V1 : 0;
    case ND2_SWAP_CONTROL: return d->recording_swaps ? ND2_HISTORY_START : 0;
    case ND2_SWAP_HISTORY: return d->recording_swaps ? d->history.packed : 0;
    case ND2_STIPPLE_CONTROL: return d->counting_pixels ? ND2_STIPPLE_TAG | d->stipple.mode : 0;
    case ND2_STIPPLE_DATA: return d->counting_pixels ? d->stipple.word : 0;
    case ND2_STATS_CONTROL: return d->counting_pixels ? ND2_STATS_START : 0;
    case ND2_PIXELS_IN: return d->counting_pixels ? d->stats.input : 0;
    case ND2_CHROMA_FAIL: return d->counting_pixels ? d->stats.chroma : 0;
    case ND2_Z_FAIL: return d->counting_pixels ? d->stats.depth : 0;
    case ND2_ALPHA_FAIL: return d->counting_pixels ? d->stats.alpha : 0;
    case ND2_PIXELS_OUT: return d->counting_pixels ? d->stats.output : 0;
    case ND2_BLIT_PORT:
    case ND2_OUTPUT_PORT:
    case ND2_GDI_PORT:
    case ND2_RECT_PORT:
        // Reuse the ordinary status. A guest resumed on an older
        // core must not mistake an earlier success for this reply.
        return drawing_ports(d) ? ND2_GDI_RESULT | s->status : 0;
    case ND2_GPU_FEATURES9: return d->gpu ? ND2_FEATURE_TAG9 | ND2_GLIDE_EYE_FOG | ND2_MRT_SRGB |
                                           (d->effects ? ND2_GDI_LINE_MIX : 0) |
                                           (oval_enabled(d) ? ND2_GDI_BOX_MIX | ND2_GDI_OVAL_MIX : 0) |
                                           (d->accelerate && d->output ? ND2_DD_OVERLAY : 0) |
                                           (d->gpu_capacity >= 4 ? ND2_OFFSCREEN_565_MS : 0) : 0;
    case ND2_GPU_FEATURES8: return d->gpu ? ND2_FEATURE_TAG8 | ND2_D32 | ND2_D32_SHADOW |
                                           ND2_GLIDE_WINDOW_PIPE | ND2_GLIDE_WINDOW565 | ND2_SIGNED_VOLUMES | ND2_AUTOGEN_16 |
                                           ND2_AUTOGEN_CHANNELS | ND2_AUTOGEN_UNORM | ND2_AUTOGEN_FLOAT | ND2_AUTOGEN_SIGNED |
                                           ND2_OFFSCREEN_565 |
                                           (d->accelerate ? ND2_DD_DEST_KEY | ND2_DD_DUAL_KEY | ND2_GDI_SUBMIT | ND2_DD_REPLY : 0) |
                                           (d->gpu_capacity >= 4 ? ND2_D24FS8_MS : 0) : 0;
    case ND2_GPU_FEATURES7: return d->gpu ? ND2_FEATURE_TAG7 | ND2_DEPTH_TEXTURES | ND2_GLIDE_RAW32 |
                                           ND2_GLIDE_RAW_Z32 | ND2_D15S1 | ND2_PACKED_SHADOWS |
                                           ND2_FLOAT_DEPTH | ND2_FLOAT_SHADOW | ND2_D24FS8 | ND2_D24FS8_SHADOW |
                                           (oval_enabled(d) ? ND2_OVAL_ROWS | ND2_BOX_STROKE : 0) |
                                           (d->accelerate ? ND2_DD_SOURCE_KEY | ND2_DD_SUBMIT |
                                                            ND2_DD_MIRROR | ND2_DD_STRETCH : 0) |
                                           (d->text ? ND2_TEXT_ADVANCE : 0) : 0;
    case ND2_GPU_FEATURES6: {
        unsigned bits = (nd2_tall_targets(d) ? ND2_TALL_TARGETS : 0) |
                        (nd2_large_targets(d) ? ND2_LARGE_TARGETS : 0) |
                        (nd2_gpu_time(d) ? ND2_QUERY_TIME : 0) |
                        (d->gpu ? ND2_INDEX32 | ND2_UNORM_TARGETS | ND2_VERTEX_CXV8U8 : 0) |
                        (d->gpu && d->output ? ND2_GLIDE_1555 | ND2_GLIDE_EQ : 0) |
                        (d->gpu && d->banks9 && d->gpu_capacity >= 9 ?
                            ND2_MULTISAMPLE9 | ND2_GLIDE_SS2 | ND2_GLIDE_SS2A8 | ND2_GLIDE_SS4 | ND2_GLIDE_SS8 |
                            (d->output ? ND2_GLIDE_SS2A1 : 0) : 0) |
                        (d->gpu && d->accelerate ? ND2_OPAQUE_BLIT : 0) |
                        (nd2_texture_end(d) > ND2_SIZE ? ND2_TEXTURE_HEAP : 0);
        return bits ? ND2_FEATURE_TAG6 | bits : 0;
    }
    case ND2_GPU_FEATURES5: return d->gpu ? ND2_FEATURE_TAG5 | ND2_CUBE_ANISOTROPY | ND2_VOLUME_ANISOTROPY |
                                          ND2_COORD_WRAP | ND2_COORD_WRAP_SM3 | ND2_GLIDE_COMBINE |
                                          ND2_FIXED8 | ND2_TEXTURE_422 | ND2_PACKED_RGB | ND2_SRGB_CHANNELS |
                                          ND2_FRONT_8888 | ND2_GLIDE_Z24 | ND2_GLIDE_PREFOG |
                                          ND2_GLIDE_LFB32 | ND2_D24X4S4 | ND2_GLIDE_BIG |
                                          ND2_DEPTH_COPY : 0;
    case ND2_GPU_FEATURES4:
        return d->gpu ? ND2_FEATURE_TAG4 | ND2_GLIDE_AUX_ALPHA | ND2_MATRIX_PALETTE |
                        ND2_VERTEX_TWEEN | ND2_TEXTURE_BLEND | ND2_TEXTURE_INPUTS |
                        ND2_PREMODULATE | ND2_WIDE_UNORM | ND2_WIDE_SNORM | ND2_GLIDE_RANGE | ND2_CXV8U8 |
                        ND2_TEXTURE_PALETTE | ND2_VOLUME_NPOT | ND2_CUBE_NPOT |
                        (d->accelerate ? ND2_YUV_BLIT : 0) |
                        (d->output ? ND2_GLIDE_STATS : 0) |
                        (d->output && d->display_clock ? ND2_GLIDE_HISTORY : 0) : 0;
    case ND2_GPU_FEATURES3: return d->gpu ? ND2_FEATURE_TAG3 | ND2_PS2A | ND2_PS2_STATIC |
                                          ND2_PS2_DYNAMIC | ND2_ANISOTROPY16 | ND2_TEXTURE_4K | ND2_PROJECTED | ND2_SM30 |
                                          ND2_FLOAT_TEXTURES | ND2_FLOAT_TARGETS | ND2_MIXED_TARGETS | ND2_GLIDE_DITHER | ND2_LINES | ND2_POLYGON_FILL | ND2_SMOOTH_LINES |
                                          (d->output ? ND2_SMOOTH_565 : 0) |
                                          (d->output && d->pointer ? ND2_PAGE_CURSOR : 0) : 0;
    case ND2_GPU_FEATURES2:
        return d->gpu ? ND2_FEATURE_TAG2 | ND2_VERTEX_FORMATS | ND2_MRT | ND2_PIXEL_PIPE | ND2_LFB_READBACK |
                        ND2_VOLUME | ND2_GLIDE_TMU | ND2_AUTOGEN | ND2_VOLUME_FORMATS | ND2_VS2X | ND2_GLIDE_FOG |
                        ND2_TABLE_FOG | ND2_PS2B |
                        (d->output && d->display_clock ? ND2_GAME_MODES : 0) |
                        (d->gpu_capacity >= 4 ? ND2_MULTISAMPLE : 0) |
                        (d->gpu_finish ? ND2_QUERY_EVENT | ND2_QUERY_OCCLUSION : 0) : 0;
    case ND2_GPU_FEATURES:
        return d->gpu ? ND2_FEATURE_TAG | ND2_D24S8 | ND2_ARGB_TARGET |
                        ND2_SEPARATE_ALPHA | ND2_TWO_SIDED | ND2_ADDRESS_MODES | ND2_GLIDE_DEPTH |
                        ND2_CHANNEL_TEXTURES | ND2_SRGB | ND2_SAMPLER_LOD | ND2_GLIDE_MIPS |
                        ND2_ANISOTROPY | ND2_USER_CLIP | ND2_FRONT_565 | (d->output ? ND2_DISPLAY_RAMP : 0) |
                        (d->display_clock ? ND2_RASTER | ND2_WAIT_FLIP : 0) : 0;
    case ND2_HAS_XRGB: return d->output ? ND2_XRGB : 0;
    case ND2_HAS_565: return d->output ? ND2_RGB565 : 0;
    case 0x28:
        if (s->active == ND2_RGB565) return PRESENT | ENABLED | MODES;
        return PRESENT | HOSTCALL | MODES | (s->active ? ENABLED : 0) |
                      (submitting(d) ? HOST_SUBMIT : 0) |
                      (output_enabled(d) ? HOST_OUTPUT | HOST_GEOMETRIC : 0) |
                      (d->accelerate ? BITBLT : 0) | (d->text ? TEXT : 0) | (d->scale ? STRETCH : 0) |
                      (d->ddb && d->page && d->accelerate && !nd2_paged(s->active) ?
                       HOST_DDB | (d->vram ? HOST_DDB_VRAM : 0) : 0) |
                      (d->effects ? EFFECTS | LINES : 0) | (d->pointer && s->active != ND2_XRGB ? HOST_POINTER | HOST_ALPHA : 0);
    case 0x2c: return ND2_BASE;
    case 0x30: return d->vram ? ND2_APERTURE : ND2_SIZE;
    case 0x34: return s->address;
    case 0x3c: return s->status;
    case 0x40: return 1;
    default: return 0;
    }
}

static void reg_write(ND2 *d, unsigned offset, uint32_t value)
{
    ND2State *s = &d->state;
    if (offset == 0x18 && d->counting_pixels && d->gpu_finish) d->gpu_finish();
    if (offset >= 0x08 && offset <= 0x18) nd2_sync(d);
    switch (offset) {
    case 0x08: s->width = value; break;
    case 0x0c: s->height = value; break;
    case 0x10: s->depth = value; break;
    case 0x14: s->stride = value; break;
    case 0x18:
        if (value == 2) {
            if (d->display_event) d->display_event(d, ND2_DISPLAY_MODE, 0);
            if (nd2_paged(s->active)) {
                free(d->shape);
                d->shape = NULL;
                d->cursor = (ND2Pointer){0};
            }
            s->active = 0;
            d->smooth = d->argb1555 = false;
            d->recording_swaps = false;
            d->counting_pixels = false;
            d->stipple = (ND2Stipple){0};
            if (s->mode >= DESKTOP_COUNT) s->mode = 0;
            d->lfb = (ND2Lfb){0};
            d->overlay = (ND2Overlay){0};
            d->scan_base = 0;
            d->swap = (ND2Swap){0};
            free(d->ramp);
            d->ramp = NULL;
            d->composited = false;
            d->resized = d->dirty = true;
        } else if ((value == 1 && s->depth == 32) ||
                   (value == ND2_XRGB && d->output && s->depth == 32) ||
                   (value == ND2_RGB565 && d->output && s->depth == 16)) {
            for (unsigned i = 0; i < MODE_COUNT; ++i) {
                if (modes[i].width == s->width && modes[i].height == s->height &&
                    modes[i].width * (s->depth / 8) == s->stride &&
                    (nd2_paged(value) ? paged_mode(i) : i < DESKTOP_COUNT) &&
                    (i < DESKTOP_COUNT || (d->gpu && d->display_clock))) {
                    select_mode(d, i, value);
                    break;
                }
            }
        }
        break;
    case ND2_STIPPLE_CONTROL:
    case ND2_STIPPLE_DATA:
        if (!d->counting_pixels || d->lfb.window) break;
        if (offset == ND2_STIPPLE_CONTROL) {
            unsigned mode = value ^ ND2_STIPPLE_TAG;
            if (mode && !nd2_stipple_valid(mode)) break;
            if (d->gpu_finish) d->gpu_finish();
            d->stipple.mode = mode;
            if (!mode) d->stipple.word = 0;
        } else if (d->stipple.mode) {
            // The same word may deliberately restart the sequence.
            if (d->gpu_finish) d->gpu_finish();
            d->stipple.word = value;
        }
        break;
    case ND2_STATS_CONTROL:
        if (value != ND2_STATS_START && value != ND2_STATS_STOP) break;
        // Complete work from the previous interval, including staged
        // draws without a display fence. Never present just to measure.
        if (d->gpu_finish) d->gpu_finish();
        d->counting_pixels = value == ND2_STATS_START && nd2_paged(s->active) &&
                             d->gpu && d->output && !d->fence;
        d->stats = (ND2PixelStats){0};
        if (d->counting_pixels) ++d->stats_starts;
        else d->stipple = (ND2Stipple){0};
        break;
    case ND2_SWAP_CONTROL: {
        uint32_t now;
        if (value != ND2_HISTORY_START && value != ND2_HISTORY_STOP) break;
        // A rejected restart must not acknowledge a previous context.
        d->recording_swaps = false;
        if (value == ND2_HISTORY_START && d->output &&
            !d->swap.request && !(d->fence && d->fence->flipped) && raster_clock(d, false, NULL, &now)) {
            d->history = (ND2History){.retrace=now};
            d->recording_swaps = true;
        }
        break;
    }
    case ND2_QUEUE_FLIP: {
        if (!d->gpu || !d->display_clock || !d->output || d->swap.request || d->lfb.window ||
            (d->fence && d->fence->flipped) || !distinct_pages(s, d->scan_base, value) ||
            (d->overlay.format && !nd2_overlay_valid(s, value, &d->overlay))) break;
        uint32_t sample = raster(d, false, NULL);
        if (!(sample & ND2_RASTER_VALID)) break;
        // If the edge fell between the driver's sample and this write,
        // switch now. Never hold both a transfer and a scheduled switch.
        nd2_sync(d);
        if (sample & ND2_VBLANK) show_page(d, value);
        else d->swap = (ND2Swap){value, sample};
        break;
    }
    case ND2_SCAN:
        if (!d->lfb.window && nd2_scan_valid(s, value) &&
            (!d->overlay.format || nd2_overlay_valid(s, value, &d->overlay))) {
            // Explicit immediate switches (including return to GDI)
            // supersede a queued request, even to the old front.
            d->swap = (ND2Swap){0};
            if (value == d->scan_base) break;
            ND2Fence *f = d->fence;
            bool defer = f && f->image && !f->flipped && f->base == value;
            if (defer) {
                f->previous = d->scan_base;
                f->flipped = true;
                d->scan_base = value;
                break; // The old page remains visible until the copy completes.
            }
            nd2_sync(d);
            show_page(d, value);
        }
        break;
    case 0x34: s->address = value; s->status = 0; break;
    case 0x38: s->status = command(d, value); break;
    }
}

uint32_t nd2_read(ND2 *d, uint32_t addr, unsigned n)
{
    if (!d->pixels || (n != 1 && n != 2 && n != 4)) return UINT32_MAX;
    uint32_t off = addr - ND2_BASE, value = 0;
    if (off <= ND2_SIZE - n || (d->vram && off <= ND2_APERTURE - n)) {
        nd2_sync(d);
        memcpy(&value, (uint8_t *)d->pixels + off, n);
        return value;
    }
    off = addr - ND2_CONTROL;
    if (off > ND2_PAGE - n) return UINT32_MAX;
    if (n == 4 && off == ND2_SWAP_HISTORY && d->recording_swaps && d->swap.request)
        nd2_check_swap(d);
    if (n == 4 && !(off & 3) && d->counting_pixels &&
        ((off >= ND2_PIXELS_IN && off <= ND2_PIXELS_OUT) || off == ND2_STIPPLE_DATA)) {
        if (d->gpu_finish) d->gpu_finish();
        if (off == ND2_PIXELS_IN) ++d->stats_reads;
    }
    // Only aligned words read the timer. The driver fences at the
    // command boundary and samples high/low/high. No latch to steal
    // from a second CPU, and polling the time never drains a draw.
    if (n == 4 && !(off & 3) && off >= ND2_STAMP_LO && off <= ND2_EPOCH_HI) {
        if (!nd2_gpu_time(d)) return 0;
        uint64_t t = off >= ND2_EPOCH_LO ? d->gpu_epoch : d->gpu_clock() - d->gpu_epoch;
        return (uint32_t)((off == ND2_STAMP_HI || off == ND2_EPOCH_HI) ? t >> 32 : t);
    }
    if (n == 4 && off == ND2_GPU_WAIT && d->gpu && d->gpu_finish) {
        // A query can end inside a scene. Include staged draws without
        // an ND2 fence, and commit (or replay) an outstanding submission.
        // Do not present or advance the scanout to the next blank.
        d->gpu_finish();
        return d->fence ? 0 : ND2_GPU_IDLE;
    }
    if (n == 4 && (off == ND2_RASTER_STATUS || off == ND2_RASTER_POLL || off == ND2_RASTER_POSITION)) {
        unsigned x = 0;
        bool position = off == ND2_RASTER_POSITION;
        uint32_t sample = raster(d, off == ND2_RASTER_POLL, position ? &x : NULL);
        if (d->swap.request) check_edge(d, sample);
        if (position) return (x << 16) | (sample & 65535u);
        return sample;
    }
    if (n == 4 && !(off & 3) && off >= MIX_ID && off < MIX_LIMIT && d->audio) {
        if (d->submit && off < MIX_VOICES) {
            if (off < MIX_ALT_ID) return 0;
            off -= MIX_ALT_ID - MIX_ID;
        }
        return d->audio(off, false, 0);
    }
    if ((off == ND2_GPU_STATE || off == ND2_FLIP_POLL) && n == 4 && d->swap.request) {
        nd2_check_swap(d);
        if (!d->swap.request) return 0;
        if (off == ND2_FLIP_POLL) {
            uint32_t hz;
            d->display_clock(&hz, 10000);
        }
        return ND2_GPU_FLIP;
    }
    if ((off == ND2_GPU_STATE || off == ND2_FLIP_POLL) && n == 4 && d->fence) {
        ND2Fence *f = d->fence;
        bool poll = off == ND2_FLIP_POLL;
        if (poll && (!d->display_clock || !d->gpu || !f->flipped)) return 0;
        // In deterministic runs the host GPU's scheduling must not
        // decide which path the guest takes. Keep submission async,
        // then fence on a status read, just as for a VRAM read.
        if (!d->sync_status && f->busy && f->busy()) {
            if (poll) {
                // The driver has one bounded poll loop for the entire
                // flip. Model 150 ns per pass in the dependency, within
                // the current CPU budget. A status check never idles.
                uint32_t hz;
                d->display_clock(&hz, 150u * (1u + f->extra_passes));
                f->polled = true;
            }
            if (f->flipped) return ND2_GPU_FLIP;
            return f->image ? ND2_GPU_IMAGE | f->base : ND2_GPU_DRAW;
        }
        // A completed or failed pass must still commit (or replay)
        // its copies and notify scanout before we report idle.
        nd2_sync(d);
        return 0;
    }
    if (n == 4 && !(off & 3)) return reg_read(d, off);
    for (unsigned i = 0; i < n; ++i) {
        uint32_t reg = reg_read(d, (off + i) & ~3u);
        value |= (uint32_t)(uint8_t)(reg >> (8 * ((off + i) & 3))) << (8 * i);
    }
    return value;
}

_Static_assert((unsigned)MIX_ID == SUBMIT_BASE && (unsigned)MIX_ALT_ID >= SUBMIT_END &&
               MIX_ALT_ID + MIX_MUTE - MIX_ID < MIX_VOICES, "NPDISP submit and audio windows");

void nd2_write(ND2 *d, uint32_t addr, unsigned n, uint32_t value)
{
    if (!d->pixels || (n != 1 && n != 2 && n != 4)) return;
    uint32_t off = addr - ND2_BASE;
    if (off <= ND2_SIZE - n || (d->vram && off <= ND2_APERTURE - n)) {
        nd2_sync(d);
        memcpy((uint8_t *)d->pixels + off, &value, n);
        stored(d, off, off + n);
        return;
    }
    off = addr - ND2_CONTROL;
    if (off > ND2_PAGE - n) return;
    if (n == 4 && !(off & 3)) {
        // A negotiated, aligned store replaces the two address and
        // command writes. Keep the same status, mapping, draw fence
        // and queued-flip checks, including a later driver fallback.
        if (off >= ND2_BLIT_PORT && off <= ND2_RECT_PORT) {
            if (drawing_ports(d)) {
                static const unsigned ops[] = { BLIT, OUTPUT, GDI, ND2_RECT };
                _Static_assert(ND2_OUTPUT_PORT == ND2_BLIT_PORT + 4 &&
                               ND2_GDI_PORT == ND2_BLIT_PORT + 8 &&
                               ND2_RECT_PORT == ND2_BLIT_PORT + 12, "RS-GPU register order");
                reg_write(d, 0x34, value);
                reg_write(d, 0x38, ops[(off - ND2_BLIT_PORT) / 4]);
            }
            return;
        }
        if (off == ND2_RECT_SUBMIT) {
            if (d->gpu) {
                reg_write(d, 0x34, value);
                reg_write(d, 0x38, ND2_RECT);
            }
            return;
        }
        // Never infer the destination from a gain or a guest pointer.
        // In submit mode all 32 slots belong to the public transport.
        // Only aligned full stores execute. Reads of +48 still identify
        // RGB565 support, writes move the cursor without changing status.
        if (d->submit && ((off >= SUBMIT_BASE && off < SUBMIT_END) || off == ND2_HAS_565)) {
            if (submitting(d)) {
                unsigned op = off == ND2_HAS_565 ? POINTER : (off - SUBMIT_BASE) / 4;
                uint32_t previous = d->state.address;
                d->state.address = value;
                unsigned status = command(d, op);
                d->state.address = previous;
                if (off != ND2_HAS_565) d->submit_status = status;
            }
            return;
        }
        if (off >= MIX_ID && off < MIX_LIMIT && d->audio) {
            if (d->submit && off < MIX_VOICES) off -= MIX_ALT_ID - MIX_ID;
            d->audio(off, true, value);
            return;
        }
        reg_write(d, off, value);
        return;
    }
    for (unsigned i = 0; i < n; ++i) {
        unsigned index = (off + i) & ~3u;
        // A byte lane cannot launch a command or switch scanout.
        if (index == 0x18 || index == 0x38 || index == ND2_SCAN || index == ND2_QUEUE_FLIP ||
            index == ND2_RECT_SUBMIT || (index >= ND2_BLIT_PORT && index <= ND2_RECT_PORT) ||
            index == ND2_SWAP_CONTROL || index == ND2_STATS_CONTROL ||
            index == ND2_STIPPLE_CONTROL || index == ND2_STIPPLE_DATA) continue;
        unsigned shift = 8 * ((off + i) & 3);
        uint32_t next = (uint32_t)(uint8_t)(value >> (8 * i));
        reg_write(d, index, (reg_read(d, index) & ~(255u << shift)) | (next << shift));
    }
}
