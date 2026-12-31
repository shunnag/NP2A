// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The monitor cable selects either the regular 2D adapter or the primary
// Voodoo2. Both the CPU screenshot and the Metal presenter observe the same
// live pages, but each consumes its own dirty indication.
#ifndef RS_V2_OUTPUT_H
#define RS_V2_OUTPUT_H

typedef struct {
    unsigned width, height, stride, words, front, step;
    uint64_t generation[2];
} V2Stamp;

static V2Stamp v2_bgrx, v2_raw;
static uint32_t *v2_pixels;
static bool v2_visible;

void rs_v2_invalidate(void)
{
    memset(&v2_raw, 0, sizeof v2_raw);
    memset(&v2_bgrx, 0, sizeof v2_bgrx);
}

static bool v2_output(V2Stamp *last, np2a_rgb565 *frame)
{
    const V2Card *a = v2_chip;
    V2Surface s;
    if (!a || !a->enabled || !(a->reg[V2_INIT0/4] & V2_3D) ||
        (a->reg[V2_INIT1/4] & (V2_OUTPUT | V2_VIDEO_RESET | V2_VIDEO_BLANK)) != V2_OUTPUT ||
        !v2_surface(a, &s) || s.height > 768 ||
        (s.step == 2 && (rs_v2_count != 2 || (a[1].reg[V2_INIT1/4] & V2_OUTPUT) ||
                         !v2_linked(a, a + 1)))) return false;
    frame->width = s.width;
    frame->height = s.height;
    frame->pitch = s.stride;
    unsigned start = v2_index(&s, a->front, 0, 0);
    frame->primary = a->frame + start;
    frame->odd = s.step == 2 ? a[1].frame + start : NULL;
    frame->size_changed = last->width != s.width || last->height != s.height;
    frame->dirty = frame->size_changed || last->step != s.step || last->stride != s.stride ||
                   last->front != a->front || last->words != s.words;
    for (unsigned i = 0; i < s.step; ++i) {
        uint64_t current = a[i].generation[a->front];
        if (last->generation[i] != current) frame->dirty = true;
        last->generation[i] = current;
    }
    last->width = s.width;
    last->height = s.height;
    last->front = a->front;
    last->stride = s.stride;
    last->words = s.words;
    last->step = s.step;
    v2_visible = true;
    return true;
}

bool rs_v2_planes(np2a_rgb565 *frame)
{
    return v2_output(&v2_raw, frame);
}

// 1 for 3D, -1 for the first frame after switching back to 2D, 0 otherwise.
int rs_v2_display(np2a_framebuffer *fb)
{
    np2a_rgb565 frame;
    if (!v2_output(&v2_bgrx, &frame)) {
        if (!v2_visible) return 0;
        v2_visible = false;
        rs_v2_invalidate();
        return -1;
    }
    if (!v2_pixels) {
        v2_pixels = malloc(1024 * 768 * sizeof *v2_pixels);
        if (!v2_pixels) {
            rs_v2_invalidate();
            return -1;
        }
    }
    if (frame.dirty) for (int y = 0; y < frame.height; ++y) {
        const uint16_t *src = frame.odd && (y & 1) ? frame.odd : frame.primary;
        src += (frame.odd ? y / 2 : y) * frame.pitch;
        uint32_t *dst = v2_pixels + y * frame.width;
        for (int x = 0; x < frame.width; ++x) {
            unsigned r = src[x] >> 11, g = (src[x] >> 5) & 63, b = src[x] & 31;
            dst[x] = (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) |
                     (b << 3) | (b >> 2);
        }
    }
    fb->pixels = (const uint8_t *)v2_pixels;
    fb->width = frame.width;
    fb->height = frame.height;
    fb->bytes_per_row = frame.width * 4;
    fb->format = NP2A_PIXEL_FORMAT_BGRX8888;
    fb->dirty = frame.dirty;
    fb->size_changed = frame.size_changed;
    return 1;
}

#endif
