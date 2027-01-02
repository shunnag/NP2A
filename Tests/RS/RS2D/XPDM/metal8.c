// CPU vs real Metal. Compare all VRAM, both auxiliary planes and every
// counter, including mixed draw order and a simulated failed submission.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <assert.h>
#include <dispatch/dispatch.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "voodoo2/raster.h"
#include "voodoo2/metal.h"
#define RS8_DEFER
#include "voodoo2/transfer.h"
#include "voodoo2/gpu8.h"

static bool v2_unavailable;
static bool fail, failed;
static unsigned submissions, tiled, last_shift, rendered;
static bool checked(const RS8Region *r, uint32_t *stats)
{
    ++submissions;
    rendered += !!(r->features & RS8_RENDER);
    tiled += !!r->tiled;
    last_shift = r->tiled;
    assert(rs8_metal_run(r, stats));
    if (fail) {
        failed = true;
        RS8Workspace w;
        assert(rs8_metal_map(&w));
        memset(w.plane, 0x5a, r->width * r->height * 4);
        if (r->mask) {
            uint32_t *extra = rs8_metal_outputs(r);
            assert(extra);
            memset(extra, 0xe8, rs8_output_bytes(r));
        }
        memset(stats, 0xcd, RS8_METRICS * sizeof *stats);
    }
    return !fail;
}
static bool mesh_error, lose_mesh_cache;
static bool checked_mesh(const RS8MeshDraw *draw, unsigned count, const RS8Region *r)
{
    if (lose_mesh_cache) {
        assert(count == 1 && draw->needs_cache && !mesh_error);
        assert(!rs8_metal_mesh_run(draw, count, r));
        return false;
    }
    assert(rs8_metal_mesh_run(draw, count, r));
    if (mesh_error) {
        RS8Workspace w;
        assert(rs8_metal_map(&w));
        memset(w.plane, 0x9a, 2 * RS8_PIXELS * sizeof(uint32_t));
    }
    return !mesh_error;
}
static bool compute_only;
#define rs8_metal_triangles(r) (!compute_only && rs8_metal_triangles(r))
#define rs8_metal_mesh_run checked_mesh
#define RS8_METAL
#define rs8_metal_run checked
#include "voodoo2/draw8.h"
#undef rs8_metal_run
#undef rs8_metal_triangles
#undef rs8_metal_mesh_run

static uint32_t state = 47;
static uint32_t random_word(void)
{
    state = 1664525u * state + 1013904223u;
    return state;
}

static void board(V2Card *pair, unsigned cards, unsigned w, unsigned h)
{
    unsigned tiles = w / 64;
    for (unsigned i = 0; i < cards; ++i) {
        V2Card *c = pair + i;
        c->enabled = 1;
        c->base = 0xd0000000u + (i << 24);
        c->pci = V2_PCI_INIT | (i ? V2_PCI_SNOOP | V2_PCI_SLAVE | pair->base : 0);
        c->reg[V2_INIT1/4] = ((tiles & 15) << 4) | ((tiles >> 4) << 24) | (cards == 2 ? V2_SLI : 0);
        c->reg[V2_INIT2/4] = ((w * h / cards / 2048) << 11) | V2_SYNC;
        c->reg[V2_INIT6/4] = i ? 0 : V2_MASTER;
        c->reg[V2_DIM/4] = (h << 16) | (w - 1);
        c->reg[V2_LFB_MODE/4] = 64;
        for (unsigned j = 0; j < V2_WORDS; ++j) c->frame[j] = random_word() >> 16;
    }
}

static void same(const V2Card *cpu, const V2Card *gpu, unsigned cards, unsigned step)
{
    if (!memcmp(cpu, gpu, cards * sizeof *cpu)) return;
    for (unsigned i = 0; i < cards; ++i) {
        unsigned errors = 0;
        for (unsigned j = 0; j < V2_WORDS; ++j) if (cpu[i].frame[j] != gpu[i].frame[j]) {
            if (errors++ < 3) fprintf(stderr, "board %u word %u CPU %04x GPU %04x\n",
                                     i, j, cpu[i].frame[j], gpu[i].frame[j]);
        }
        fprintf(stderr, "step %u board %u errors=%u written=%" PRIu64 "/%" PRIu64
                " rejected=%" PRIu64 "/%" PRIu64 "\n", step, i, errors, cpu[i].fragments,
                gpu[i].fragments, cpu[i].rejected, gpu[i].rejected);
    }
    abort();
}

static void texture(RS8Image *t, uint8_t *ram, unsigned format, unsigned levels)
{
    if (!format) {
        *t = (RS8Image){0};
        return;
    }
    unsigned block = rs8_block_bytes(format);
    unsigned offset = XPDM_HEAP + (block ? 4 : rs8_pixel_bytes(format));
    *t = (RS8Image){.width = 256, .height = levels == 1 ? 256 : 128, .format = format, .levels = levels};
    for (unsigned i = 0; i < levels; ++i) {
        unsigned height = t->height >> i;
        t->offset[i] = offset;
        t->pitch[i] = ((t->width >> i) + (levels > 1 ? 1 : 0)) * rs8_pixel_bytes(format);
        if (block) t->pitch[i] = (((t->width >> i) + 3) / 4 + 1) * block;
        unsigned bytes = t->pitch[i] * rs8_rows(format, height ? height : 1);
        for (unsigned j = 0; j < bytes; ++j) ram[offset + j] = random_word() >> 24;
        offset += bytes;
    }
}

static void quad(RS8Vertex v[6], float x, float y, float w, float h, float repeat)
{
    static const unsigned corners[6] = {0, 1, 2, 2, 1, 3};
    for (unsigned i = 0; i < 6; ++i) {
        float u = (float)(corners[i] & 1), t = (float)(corners[i] >> 1);
        v[i] = (RS8Vertex){x + w * u, y + h * t, .15f + .5f * u + .3f * t, .375f,
                           random_word(), random_word(), (u - .2f) * repeat, (t - .2f) * repeat, t * .75f, u * .25f,
                           (1.f - u) * repeat, .25f + t, .fog = 0.f};
    }
}

// Cover the last pixel of the last tile and both sides of the old
// 768-row limit. Compare the complete allocation, including guard space.
static void tall_plane(bool wide, bool packed, bool compute, bool replay, unsigned side, bool fine)
{
    unsigned before = submissions, draws = rendered, saved = state;
    unsigned capacity = side == 2048 ? 6 : 2, bytes = capacity * ND2_GPU_BYTES;
    ND2 d = {.pixels=calloc(1,XPDM_BYTES), .gpu_capacity=capacity, .gpu_layout=nd2_layout(side, side)};
    d.state.active = wide ? ND2_XRGB : ND2_RGB565;
    RS8Packet q = {.version=wide ? RS8_VERSION_XRGB : RS8_VERSION, .cards=1,
        .op=RS8_DRAW | (packed ? RS8_D24S8 : 0), .size=sizeof q,
        .width=side, .height=side, .count=2, .primitive=RS8_SINGLE,
        .style={.z=1, .compare_z=8, .write_z=1, .cull=1, .shade=2, .stage={.color=2,.alpha=2}}};
    RS8Target ref, test;
    uint16_t *cpu = d.gpu = malloc(bytes);
    assert(cpu && d.pixels && rs8_target(&ref, NULL, 1, &d, &q));
    d.gpu = malloc(bytes);
    assert(d.gpu && rs8_target(&test, NULL, 1, &d, &q));
    memset(cpu, 0x93, bytes);
    memset(d.gpu, 0x93, bytes);
    assert(!compute_only && !fail && !rs8_pending());
    compute_only = compute;
    for (unsigned i = 0; i < (fine ? 256u : 67u); ++i) {
        RS8Vertex v[6];
        float x = i ? i == 1 ? side-8 : (i * 71) % 1000 : 0;
        float y = i ? i == 1 ? side-8 : i <= 3 ? 764 : 769 + (i * 23) % 240 : 0;
        // The last tile in a narrow subregion still uses absolute
        // columns, but the packed depth offset only needs 1M words.
        if (fine && i != 1) { x += 1031; y += 1025; }
        quad(v, x-.5f, y-.5f, 8, 8, 1);
        for (unsigned k = 0; k < 6; ++k) {
            v[k].z = .25f;
            v[k].diffuse = 0xff1188ff;
        }
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v+3);
        assert(rs8_enqueue(&test, v));
        if (side == 2048 && !i && !fine) {
            // The first small rectangle fits in the native texture,
            // but the whole queue must retain the large compute layout.
            d.gpu_finish = rs8_flush;
            assert(!rs8_submit_end(&d) && !d.fence);
            d.gpu_finish = NULL;
        }
    }
    assert(memcmp(cpu, d.gpu, bytes));
    fail = replay;
    failed = false;
    rs8_flush();
    fail = compute_only = false;
    assert(failed == replay && submissions == before + 1 && !rs8_pending());
    bool raster = !compute && side == 1024;
    assert(rendered == draws + raster && (raster || last_shift == (fine ? 3 : 4)));
    assert(!memcmp(cpu, d.gpu, bytes));
    unsigned last = side*side - 1;
    if (wide) assert((test.view[0].xrgb[last] & 0xffffff) == 0x1188ff);
    else assert(test.view[0].color[last] != 0x9393);
    if (packed) assert(test.view[0].d24s8[last] == 0x40000093);
    else assert(test.view[0].depth[last] == 0x4000);
    free(cpu);
    free(d.gpu);
    free(d.pixels);
    state = saved;
}

static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW); }

// A stream of textured sprites can consist entirely of two-triangle
// packets. Vary the texture in place and destroy the caller's vertex
// memory after each packet. Repeat after forcing a late GPU failure.
static void sprite_stream(bool wide, bool replay)
{
    enum { count = 191, w = 640, h = 480, side = 32 };
    uint32_t saved = state;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES)};
    uint16_t *cpu = malloc(ND2_GPU_BYTES);
    assert(d.pixels && cpu);
    RS8Packet q = {.version = wide ? RS8_VERSION_XRGB : RS8_VERSION,
        .size = sizeof q, .cards = 1, .width = w, .height = h, .count = 2,
        .style = {.z = 1, .compare_z = 4, .write_z = 1, .cull = 1, .shade = 2,
                  .test = 1, .compare = 5, .reference = 74, .blend = 1, .source = 5, .destination = 6,
                  .stage = {.color = 4, .color1 = 2, .color2 = 0, .alpha = 2, .alpha1 = 2,
                            .u = 1, .v = 1, .mag = 1, .min = 1, .mip = 1}},
        .image = {.width = side, .height = side, .levels = 1, .format = RS8_1555,
                  .offset = {XPDM_HEAP}, .pitch = {2 * side}}};
    RS8Target ref, test;
    d.gpu = cpu;
    assert(rs8_target(&ref, NULL, 1, &d, &q));
    d.gpu = malloc(ND2_GPU_BYTES);
    assert(d.gpu && rs8_target(&test, NULL, 1, &d, &q));
    memset(cpu, 0xff, ND2_GPU_BYTES);
    memset(d.gpu, 0xff, ND2_GPU_BYTES);
    unsigned before = submissions;
    uint16_t *pixels = (uint16_t *)(d.pixels + XPDM_HEAP / 4);
    assert(!rs8_pending() && rs8_style_ok(&q, XPDM_BYTES));
    for (unsigned i = 0; i < count; ++i) {
        for (unsigned k = 0; k < side * side; ++k) pixels[k] = random_word() >> 16;
        q.style.stage.mag = q.style.stage.min = 1 + (i & 1);
        RS8Vertex v[6];
        quad(v, (float)(i * 41 % w) - 4.5f, (float)(i * 17 % h) + .25f, 37, 29, .75f);
        if (!i) {
            v2_unavailable = true;
            assert(!rs8_enqueue(&test, v) && !rs8_pending());
            v2_unavailable = false;
        }
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        memset(v, 0xa5, sizeof v);
    }
    assert(rs8_queue.materials == count && rs8_queue.region.faces == count * 2);
    memset(pixels, 0, 2 * side * side);
    assert(memcmp(cpu, d.gpu, ND2_GPU_BYTES));
    failed = false;
    fail = replay;
    rs8_flush();
    fail = false;
    assert(failed == replay && submissions == before + 1 && !rs8_pending());
    assert(!memcmp(cpu, d.gpu, ND2_GPU_BYTES));
    free(cpu);
    free(d.gpu);
    free(d.pixels);
    state = saved;
}

// Feed the same plane, draw list and textures to both pipelines. Compare
// before touching card state. Timings include the command and wait, not
// restoration of the input or readback checks. No time-based pass gate.
static int earlier(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

// The two board buffers below hold the alternating rows of a
// single frame. Pack the same initial values into the integrated
// GPU's RG32Uint target and verify both render pipelines against
// the compute result before restoring the queue.
static void check_projected_fill(const RS8Queue *a, const uint32_t *ref)
{
    extern unsigned rs8_metal_face_entries(bool);
    enum { PAIRS = 4 };
    uint64_t times[2][2*PAIRS];
    uint32_t stats[RS8_METRICS];
    RS8Queue *packed = malloc(sizeof *packed);
    assert(packed);
    *packed = *a;
    packed->region.features |= RS8_RENDER;
    RS8Region r = packed->region;
    r.cards = 1;
    assert(r.width == 1024 && r.height == 768 && r.faces == 128);
    for (unsigned i = 0; i <= PAIRS; ++i) {
        for (unsigned j = 0; j < 4; ++j) {
            bool uniform = j == 1 || j == 2;
            unsigned start = rs8_metal_face_entries(!uniform);
            rs8_plane(packed, false);
            uint64_t t = now();
            assert(rs8_metal_run(&r, stats));
            if (i) times[uniform][2*(i-1) + j/2] = now() - t;
            assert(rs8_metal_face_entries(false) == start + (unsigned)uniform);
            for (unsigned k = 0; k < r.width*r.height; ++k) {
                assert((uint16_t)a->map.plane[2*k] == (uint16_t)ref[k]);
                assert((uint16_t)a->map.plane[2*k+1] == ref[k] >> 16);
            }
        }
    }
    free(packed);
    for (unsigned i = 0; i < 2; ++i) {
        qsort(times[i], 2 * PAIRS, sizeof(uint64_t), earlier);
        printf("RS-GPU projected %s median (%u runs) %.3f ms\n",
               i ? "uniform" : "indexed", 2 * PAIRS,
               (times[i][PAIRS - 1] + times[i][PAIRS]) / 2.e6);
    }
}

static void check_base(const RS8Queue *a)
{
    const RS8Region *r = &a->region;
    assert(!(r->features & ~(RS8_NEEDS_LAYERS | RS8_NON_565)) && !r->tiled);
    const char *path = "base";
    if (r->features & RS8_NEEDS_LAYERS)
        path = (r->features & RS8_NON_565) ? "mixed layers" : "565 layers";
    else assert(r->faces == 128);
    size_t size = r->width * r->height * sizeof(*a->map.plane);
    uint32_t *ref = malloc(size), stats[RS8_METRICS], expected[RS8_METRICS];
    assert(ref);
    enum { PAIRS = 10 };
    uint64_t times[2][2 * PAIRS];
    // Warm up once, then reverse every other pair.
    for (unsigned i = 0; i <= PAIRS; ++i) {
        for (unsigned j = 0; j < 4; ++j) {
            unsigned base = j == 1 || j == 2;
            RS8Region region = *r;
            if (!base) region.features |= RS8_NEEDS_LEVELS;
            rs8_plane(a, false);
            uint64_t start = now();
            assert(rs8_metal_run(&region, stats));
            if (i) times[base][2 * (i - 1) + j / 2] = now() - start;
            if (!i && !j) {
                memcpy(ref, a->map.plane, size);
                memcpy(expected, stats, sizeof stats);
            } else {
                assert(!memcmp(ref, a->map.plane, size));
                assert(!memcmp(expected, stats, sizeof stats));
            }
        }
    }
    if (!(r->features & RS8_NEEDS_LAYERS)) check_projected_fill(a, ref);
    free(ref);
    for (unsigned i = 0; i < 2; ++i) {
        qsort(times[i], 2 * PAIRS, sizeof(uint64_t), earlier);
        printf("RS3D %s median (%u runs) %.3f ms\n", i ? path : "general", 2 * PAIRS,
               (times[i][PAIRS - 1] + times[i][PAIRS]) / 2.e6);
    }
}

// Exercise level zero with multiple active stages, including perspective,
// additive and source-alpha blending. A late request for mips on either
// additional stage must switch the whole batch back to the general path.
static void check_layers(unsigned variant)
{
    unsigned mipped = variant < 3 ? variant : 0;
    enum { width = 640, height = 480, layers = 20 };
    V2Card *cpu = calloc(2, sizeof *cpu), *gpu = calloc(2, sizeof *gpu);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    assert(cpu && gpu && ram);
    board(cpu, 2, width, height);
    memcpy(gpu, cpu, 2 * sizeof *cpu);
    ND2 d = {.pixels = (uint32_t *)ram};
    RS8Stage stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 1, .v = 1, .mag = 2, .min = 2, .mip = 1};
    RS8Packet q = {.version = RS8_VERSION, .size = sizeof q, .cards = 2, .width = width, .height = height,
                   .count = 2, .style = {.cull = 1, .shade = 2, .stage = stage, .blend = 1,
                                         .source = 2, .destination = 2}};
    RS8Target ref, test;
    assert(rs8_target(&ref, cpu, 2, &d, &q) && rs8_target(&test, gpu, 2, &d, &q));
    texture(&q.image, ram, RS8_565, 1);
    for (unsigned slot = 1; slot <= 2; ++slot) {
        RS8Layer *layer = slot == 1 ? &ref.next : &ref.third;
        layer->stage = stage;
        layer->stage.color = 7;
        layer->stage.color2 = 1;
        layer->stage.alpha1 = 1;
        unsigned offset = slot * 512 * 1024;
        texture(&layer->image, ram + offset, RS8_565, slot == mipped ? RS8_LODS : 1);
        for (unsigned i = 0; i < layer->image.levels; ++i) layer->image.offset[i] += offset;
    }
    unsigned count = mipped ? 3 : layers;
    for (unsigned j = 0; j < count; ++j) {
        RS8Vertex v[6];
        quad(v, 0, 0, width, height, 1 + j * .125f);
        for (unsigned k = 0; k < 6; ++k) {
            v[k].rw += v[k].x / (2 * width);
            v[k].u1 *= 32;
            v[k].v2 *= 8;
        }
        if (variant == 3 && j + 1 == count) texture(&q.image, ram, RS8_8888, 1);
        // Mix both Glide matrices with untagged D3D style in the
        // same queue, including the alpha and additive blends.
        static const unsigned modes[] = {0, 1, RS8_GLIDE_2X2, RS8_GLIDE_4X4};
        q.style.dither = modes[j & 3];
        q.style.stage.color = j % 3 ? 2 : 4;
        q.style.source = j % 3 ? 2 : 5;
        q.style.destination = j % 3 ? 2 : 6;
        if (j + 1 == count && mipped)
            (mipped == 1 ? &ref.next : &ref.third)->stage.mip = 3;
        test.next = ref.next;
        test.third = ref.third;
        assert(rs8_style_ok(&q, XPDM_BYTES) && rs8_layer_ok(&ref.next.image, &ref.next.stage, XPDM_BYTES) &&
               rs8_layer_ok(&ref.third.image, &ref.third.stage, XPDM_BYTES));
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        unsigned features = RS8_NEEDS_LAYERS | (mipped && j + 1 == count ? RS8_NEEDS_LEVELS : 0);
        if (variant == 3 && j + 1 == count) features |= RS8_NON_565;
        assert(rs8_queue.region.features == features);
    }
    assert(rs8_queue.region.faces == count * 2);
    if (!mipped) check_base(&rs8_queue);
    rs8_flush();
    same(cpu, gpu, 2, mipped);
    free(cpu);
    free(gpu);
    free(ram);
}

static void exercise(unsigned cards, bool fill)
{
    unsigned w = fill ? 1024 : 640, h = fill ? 768 : 480;
    V2Card *cpu = calloc(cards, sizeof *cpu), *gpu = calloc(cards, sizeof *gpu);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    assert(cpu && gpu && ram);
    board(cpu, cards, w, h);
    memcpy(gpu, cpu, cards * sizeof *cpu);
    ND2 d = {.pixels = (uint32_t *)ram};
    RS8Packet q = {.version = RS8_VERSION, .size = sizeof q, .cards = cards, .width = w, .height = h, .count = 2};
    RS8Target ref, test;
    assert(rs8_target(&ref, cpu, cards, &d, &q));
    assert(rs8_target(&test, gpu, cards, &d, &q));
    unsigned before = submissions;
    uint64_t cpu_time = 0, gpu_time = 0;
    unsigned required = 0;
    for (unsigned j = 0; j < (fill ? 64 : 32); ++j) {
        RS8Vertex v[6];
        if (fill) quad(v, 0, 0, w, h, 1);
        else if (j == 4 || j == 12 || j == 20 || j == 22) {
            // Span the old and new guard bands. The doubled areas exceed
            // UINT32_MAX, and the slanted edge has a nonzero remainder.
            if (j == 4) quad(v, -256, -256, 1536, 1280, 1);
            else if (j == 20) quad(v, -512, -512, 2047, 2047, 1);
            else quad(v, -1280, -1280, 3583, 3583, 1);
            v[0].x += 1.f/256;
            v[0].y += 3.f/256;
            v[5].x -= 5.f/256;
            v[5].y -= 7.f/256;
        }
        else quad(v, j & 1 ? -1.5f : 23.125f, 13.25f, 427.5f, 351.25f, j % 5 ? 9.25f : .5f);
        if (fill || (j & 1)) {
            for (unsigned k = 0; k < 6; ++k)
                v[k].rw = 1.1f + (k + 1) * .17293f + j * .00451f;
        }
        // Make the corners non-rectangular and vary edge equality.
        if (!fill && (j & 2)) v[0].y += 19.125f;
        // Unchanged, then a one-byte in-place edit at the end of the
        // same allocation. Only the first pair may share a snapshot.
        if (fill && j == 2) ram[q.image.offset[0] + 256 * 1024 - 1] ^= 0xff;
        else if (!fill || j != 1) texture(&q.image, ram, fill ? RS8_8888 : j % 7, fill ? 1 : RS8_LODS);
        static const unsigned weights[] = {1, 2, 3, 4, 5, 6, 9, 10};
        q.style = (RS8Style){
            .cull = 1, .shade = 1 + (j & 1), .z = !fill && j % 3, .compare_z = 1 + j % 8,
            .write_z = j & 1, .bias = j - 12, .test = !fill && j % 4, .compare = 8 - j % 8, .reference = 123,
            .blend = 1, .source = fill ? 5 : weights[j & 7], .destination = fill ? 6 : weights[7 - (j & 7)],
            .fog = !fill && (j & 2), .fog_color = random_word(), .specular = !fill && (j & 4),
            .factor = random_word(), .dither = j & 1,
            .stage = {.color = fill ? 4 : 2 + (j / 3) % 7, .color1 = 2, .color2 = j & 1 ? 0 : 0x33,
                      .alpha = fill ? 2 : j % 9, .alpha1 = 2, .alpha2 = 0, .u = 1, .v = j & 1 ? 3 : 1,
                      .mag = 2, .min = 1 + (j & 1), .mip = j % 4}
        };
        if (!fill && j >= 24) {
            static const unsigned ops[] = {9, 10, 11, RS8_DOT3};
            q.style.stage.color = ops[j % 4];
            q.style.stage.alpha = ops[(j + 1) % 4];
            if (j >= 28) q.style.stage.color2 = q.style.stage.alpha2 = 4;
        }
        assert(rs8_style_ok(&q, XPDM_BYTES));
        uint64_t start = now();
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        uint64_t mid = now();
        cpu_time += mid - start;
        assert(rs8_enqueue(&test, v));
        // A single image can still select a minification filter at
        // level zero. Once any draw samples mips the whole queue must.
        if (!fill && j % 7 && j % 4 >= 2) required |= RS8_NEEDS_LEVELS;
        if (fill || j % 7 > 1) required |= RS8_NON_565;
        assert(rs8_queue.region.features == required);
        if (fill && j < 3) assert(rs8_queue.used == (1u + (j == 2)) * 256 * 1024);
        gpu_time += now() - mid;
        if (!fill) {
            memset(v, 0xcc, sizeof v);
            memset(ram + XPDM_HEAP, 0xde, 512 * 1024);
        }
        if (fill ? j == 63 : j < 16 || (j & 3) == 3) {
            if (fill) check_base(&rs8_queue);
            fail = !fill && j == 23;
            start = now();
            rs8_flush();
            gpu_time += now() - start;
            fail = false;
            assert(!rs8_pending());
            same(cpu, gpu, cards, j);
            required = 0;
        }
    }
    assert(submissions - before == (fill ? 1 : 20));
    if (fill) assert(gpu[0].fragments + gpu[1].fragments == 64u * w * h);
    else assert(failed);
    printf("RS3D Metal %ux%u cards=%u batches=%u CPU=%.2fms Metal=%.2fms VRAM, Z, counters exact\n",
           w, h, cards, submissions - before, cpu_time / 1.e6, gpu_time / 1.e6);
    free(cpu);
    free(gpu);
    free(ram);
}

// Reject an oversized *next* packet without losing the pending work.
// Its prefix has already used the bounds scratch when we hit RS8_REFS.
static void reject_large(RS8Target *test, RS8Packet *q, RS8Vertex *v)
{
    assert(q->width == 1024 && q->height == 768 && rs8_pending());
    unsigned saved = q->count, refs = rs8_queue.refs;
    q->count = RS8_GROUP + 1;
    assert(!rs8_enqueue(test, v));
    q->count = (RS8_REFS / (RS8_COLUMNS * (q->height / 16)) + 2) & ~1u;
    assert(q->count <= saved);
    for (unsigned i = 0; i < q->count; i += 2) quad(v + 3*i, 0, 0, 1024, 768, 1);
    assert(!rs8_enqueue(test, v));
    assert(rs8_queue.region.faces == RS8_GROUP && rs8_queue.refs == refs);
    q->count = saved;
}

static void tiny_uv(void)
{
    RS8Vertex v[3] = {{.rw=1,.u=0x1p-68f}, {.rw=1,.v2=-0x1p-36f}, {.rw=1}};
    assert(rs8_small_coordinates(v, 1u << 29));
    assert(!rs8_small_coordinates(v, 1ull << 37));
    v[0].u = -0x1p-69f;
    assert(!rs8_small_coordinates(v, 1u << 29));
    v[0].u = 0;
    v[2].rw = 0x1p20f;
    v[1].rw = 0x1p-20f;
    assert(!rs8_small_coordinates(v, 1u << 29));
    v[1].v2 = 0x1p-28f;
    assert(rs8_small_coordinates(v, 1u << 29));
    assert(!rs8_small_coordinates(v, 1ull << 37));
    v[1].v2 = 0x1p-20f;
    assert(rs8_small_coordinates(v, 1ull << 37));
}

// Match the signed, reduced Metal equation at the extreme pixels of
// the screen, including all 2x/4x sample shifts and exclusive edges.
static void guard_edges(void)
{
    RS8Packet q = {.width=1024, .height=1024};
    const int edge[] = {-1280, 2303};
    for (unsigned i = 0; i < 4; ++i) {
        RS8Vertex v[3] = {0};
        for (unsigned j = 0; j < 3; ++j) {
            unsigned n = i ^ j;
            v[j].x = edge[n & 1];
            v[j].y = edge[n >> 1];
        }
        RS8Bounds bounds;
        unsigned refs = 0;
        int l=1024, t=1024, r=0, b=0;
        assert(rs8_bounds(&q,v,96,&bounds,&refs,&l,&t,&r,&b));
        assert(bounds.area == 3583ull*3583*256*256);
        q.primitive = RS8_LINES;
        assert(!rs8_bounds(&q,v,0,&bounds,&refs,&l,&t,&r,&b));
        q.primitive = RS8_SINGLE;
        q.image.levels = 1;
        v[0].rw = 0x1p-20f; v[1].rw = 0x1p20f; v[2].rw = 1.f;
        // Exactly the old fast-path cutoff. This face requires a tighter check.
        v[0].u = 0x1p-19f;
        assert(!rs8_bounds(&q,v,0,&bounds,&refs,&l,&t,&r,&b));
        v[0].u = 0x1p-17f;
        assert(rs8_bounds(&q,v,0,&bounds,&refs,&l,&t,&r,&b));
        q.image.levels = 0;
        for (unsigned a = 0; a < 7; ++a) {
            RS8Offset off = rs8_offset(a);
            V2Point p[3];
            for (unsigned j = 0; j < 3; ++j)
                p[j] = (V2Point){(int)v[j].x*256-off.x, (int)v[j].y*256-off.y};
            RS8Edges e = rs8_edges(p,false);
            for (unsigned j = 0; j < 3; ++j) for (unsigned k = 0; k < 4; ++k) {
                V2Point a=p[(j+1)%3], b=p[(j+2)%3];
                int x=(k&1)?1023:0, y=(k&2)?1023:0;
                int64_t delta = (int64_t)(b.x-a.x)*y - (int64_t)(b.y-a.y)*x;
                assert(INT32_MIN <= delta && delta <= INT32_MAX);
                int64_t reduced = delta + e.offset[j];
                assert(INT32_MIN <= reduced && reduced <= INT32_MAX);
                int hi = (b.x-a.x)*y - (b.y-a.y)*x + e.offset[j];
                unsigned tail = (e.remainder >> (9*j)) & 511u;
                int64_t full = v2_side(a,b,(V2Point){256*x,256*y});
                assert((int64_t)hi*256+tail == full);
                bool open = a.y < b.y || (a.y == b.y && a.x >= b.x);
                assert((hi >= 0) == (full > 0 || (!full && !open)));
            }
        }
        for (unsigned axis = 0; axis < 2; ++axis) {
            float *component = axis ? &v[0].y : &v[0].x;
            float original = *component;
            *component += original < 0 ? -1.f/256 : 1.f/256;
            assert(!rs8_bounds(&q,v,0,&bounds,&refs,&l,&t,&r,&b));
            *component = original;
        }
    }
}

// The CPU scan converter applies its half-pixel bias before computing
// spans. Prove both list sizes retain every such sample, including at
// a clipped edge, either diagonal and a non-tile-aligned origin.
static void subpixel_tiles(void)
{
    RS8Packet q = {.width = 48, .height = 48};
    unsigned empty = 0, covered = 0;
    for (unsigned i = 0; i < 16384; ++i) {
        int grid = i % 2 ? 16 : 256;
        int x = (int)((i % 7) * 8) * grid, y = (int)(((i / 7) % 7) * 8) * grid;
        int n = i % 3 ? grid + 1 : 3 * grid + 1;
        V2Point p[3];
        for (unsigned j = 0; j < 3; ++j) {
            p[j].x = x - n / 2 + (int)((random_word() >> 8) % (unsigned)n);
            p[j].y = y - n / 2 + (int)((random_word() >> 8) % (unsigned)n);
        }
        int64_t area = v2_side(p[0], p[1], p[2]);
        if (!area) continue;
        if (area < 0) { V2Point a = p[0]; p[0] = p[1]; p[1] = a; }
        RS8Vertex v[3] = {0};
        for (unsigned j = 0; j < 3; ++j) {
            v[j].x = p[j].x / (float)grid;
            v[j].y = p[j].y / (float)grid;
        }
        unsigned refs = 0;
        int l = 48, t = 48, r = 0, b = 0;
        RS8Bounds bounds;
        bool ok = rs8_bounds(&q, v, 0, &bounds, &refs, &l, &t, &r, &b);
        if (ok && !refs) ++empty;
        for (unsigned row = 0; row < q.height; ++row) {
            unsigned start = 0, end = q.width;
            if (!v2_span_grid(p, (V2Point){0, (int)row * grid}, grid, &start, &end)) continue;
            ++covered;
            assert(ok && refs && start >= (unsigned)l && end <= (unsigned)r &&
                   row >= (unsigned)t && row < (unsigned)b);
            RS8Tiles a = bounds.tiles;
            for (unsigned step = 8; step <= 16; step *= 2) {
                assert(a.left * step <= start && end <= a.right * step &&
                       a.top * step <= row && row < a.bottom * step);
                a = rs8_coarse(a);
            }
        }
    }
    assert(empty > 1000 && covered > 1000);
}

// Exercise the last legal bin entry without submitting half a billion
// shaded fragments. All remaining rows have empty lists.
static void full_bins(uint32_t *bins, bool fine)
{
    enum { rows = 32 };
    unsigned count = fine ? 4 * RS8_TILES : RS8_TILES;
    unsigned tiles = RS8_COLUMNS * rows * (fine ? 4 : 1), faces = RS8_REFS / tiles;
    assert(!rs8_pending() && faces * tiles == RS8_REFS);
    for (unsigned i = 0; i < faces; ++i) rs8_tiles[i] = (RS8Tiles){0, 0, 2 * RS8_COLUMNS, 2 * rows};
    rs8_bin(bins, faces, fine, false);
    assert(bins[0] == count + 1);
    for (unsigned i = 0; i < tiles; ++i) {
        assert(bins[i + 1] - bins[i] == faces);
        for (unsigned j = 0; j < faces; ++j) assert(bins[bins[i] + j] == j);
    }
    for (unsigned i = tiles; i <= count; ++i) assert(bins[i] == count + 1 + RS8_REFS);
}

// Interleaved subpixel rectangles and changing textures. Overlap each
// layer to make reordering, losing a tile edge or an extra draw visible.
enum { MIXED, SUBPIXEL, FINE, DENSE, LARGE, FORMATS };
static void geometry_test(unsigned cards, unsigned extra, bool replay, bool blocks, unsigned mode)
{
    bool integrated = !cards;
    if (integrated) cards = 1;
    bool dual = extra > 0, triple = extra == 2;
    enum { layers = 32, per_layer = 1024 };
    unsigned w = cards == 2 || integrated ? 1024 : 640, h = cards == 2 || integrated ? 768 : 480;
    V2Card *cpu = calloc(cards, sizeof *cpu), *gpu = calloc(cards, sizeof *gpu);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    RS8Vertex *v = malloc(3 * per_layer * sizeof *v);
    assert(cpu && gpu && ram && v);
    if (!integrated) {
        board(cpu, cards, w, h);
        memcpy(gpu, cpu, cards * sizeof *cpu);
    }
    ND2 d = {.pixels = (uint32_t *)ram};
    RS8Packet q = {.version = RS8_VERSION, .size = sizeof q, .cards = cards, .width = w, .height = h,
                   .count = per_layer};
    RS8Target ref, test;
    unsigned draws = rendered;
    uint16_t *base = NULL;
    if (integrated) {
        if (blocks) q.version = RS8_VERSION_XRGB;
        base = malloc(ND2_GPU_BYTES);
        d.gpu = base;
        assert(base && rs8_target(&ref, NULL, 1, &d, &q));
        memset(base, 0xc1, ND2_GPU_BYTES);
        d.gpu = malloc(ND2_GPU_BYTES);
        assert(d.gpu && rs8_target(&test, NULL, 1, &d, &q));
        memcpy(d.gpu, base, ND2_GPU_BYTES);
    } else assert(rs8_target(&ref, cpu, cards, &d, &q) && rs8_target(&test, gpu, cards, &d, &q));
    uint64_t tc = 0, tg = 0;
    unsigned before = submissions, bins = tiled;
    RS8Stats totals = rs8_stats;
    texture(&q.image, ram, RS8_8888, 1);
    if (dual) {
        // Give stage one a different format, pitch, mip layout and
        // lifetime. Never assume that both texture snapshots can share.
        texture(&ref.next.image, ram + 524288, mode == FORMATS ? RS8_8888 : blocks ? RS8_DXT5 : RS8_1555, RS8_LODS);
        for (unsigned i = 0; i < RS8_LODS; ++i) ref.next.image.offset[i] += 524288;
    }
    if (triple) {
        texture(&ref.third.image, ram + 1048576, blocks ? RS8_DXT3 : RS8_4444, RS8_LODS);
        for (unsigned i = 0; i < RS8_LODS; ++i) ref.third.image.offset[i] += 1048576;
    }
    for (unsigned j = 0; j < layers; ++j) {
        q.style = (RS8Style){
            .cull = 1, .shade = 2, .z = j & 1, .compare_z = 4, .write_z = 1, .bias = j - 10,
            .test = j & 1, .compare = 5, .reference = 101, .blend = 1, .source = 5, .destination = 6,
            .specular = j & 1, .dither = j & 1,
            .stage = {.color = 4, .color1 = 2, .color2 = 0, .alpha = 2, .alpha1 = 2, .alpha2 = 0,
                      .u = 1, .v = 1, .mag = 2, .min = 2, .mip = 1}
        };
        for (unsigned i = 0; i < per_layer / 2; ++i) {
            float x = (int)(random_word() % (w * 16)) * .0625f - 2.f;
            float y = (int)(random_word() % (h * 16)) * .0625f - 1.f;
            RS8Vertex *a = v + i * 6;
            if (mode == MIXED) quad(a, x, y, 6.0625f + i % 17, 5.3125f + i % 19, .125f);
            else {
                // An unaligned region on both axes. Alternate shared
                // edges, subpixel faces and exact integer samples.
                x = 156.1875f + (float)((random_word() >> 8) % 4096) * .0625f;
                y = 125.0625f + (float)((random_word() >> 8) % 3072) * .0625f;
                float step = mode == SUBPIXEL ? .0625f : mode == FINE ? .25f : .6875f;
                float dx = mode == LARGE ? 34.375f : (1 + i % 21) * step;
                float dy = mode == LARGE ? 32.125f : (1 + i % 25) * step;
                quad(a, x, y, dx, dy, .125f);
            }
            for (unsigned k = 0; k < 6; ++k) a[k].rw += (float)(random_word() % 1024) * .001f;
            if (integrated && !(i & 15)) {
                // Preserve signs and cancellation near a repeated texture edge.
                a[0].u = -0x1p-38f;
                a[1].u = 0x1p-38f;
                a[3].v = -0x1p-52f;
                a[4].v = 0x1p-61f;
            }
            if (dual && !(i & 63)) {
                // A distant projected corner; preserve the other two.
                a[0].u = -300000.25f;
                a[0].v = 190000.75f;
                a[5].v1 = 0x1p27f;
                if (triple) a[5].u2 = -190000.75f;
            }
        }
        if (mode == FORMATS && j % 4) {
            // Switch between ARGB, tint and DXT1 (+ ARGB) on the same
            // projected pass. Include unsupported DXT flavours as well.
            texture(&q.image, ram, j % 4 == 3 ? RS8_DXT1 : RS8_8888, RS8_LODS);
            q.style.stage.mip = j % 4 == 1 ? 3 : 2;
            if (j & 4) q.style.stage.alpha = 4;
        } else if (blocks) texture(&q.image, ram, RS8_DXT1 + j % 5, RS8_LODS);
        ram[q.image.offset[0] + 1047] ^= 63;
        if (dual) {
            if (j & 1) ram[ref.next.image.offset[RS8_LODS - 1] + 1] ^= 63;
            ref.next.stage = (RS8Stage){
                .color = 2 + j % 7, .color1 = j & 1 ? 0x12 : 2, .color2 = j % 3 ? 1 : 0,
                .alpha = 2 + j % 7, .alpha1 = j & 2 ? 2 : 1, .alpha2 = j & 4 ? 0x34 : 0x31,
                .u = 3, .v = 1, .mag = 1, .min = 1 + (j & 1), .mip = j % 4
            };
            if (j >= 16) {
                unsigned fmt = RS8_V8U8 + j % 3;
                texture(&q.image, ram, fmt, RS8_LODS);
                q.style.stage.color = fmt == RS8_V8U8 || (j & 1) ? RS8_BUMP : RS8_BUMP_LUMINANCE;
                q.style.stage.mip = j % 4;
                float bump[] = { .25f, -.5f, .3125f, -.0625f, 1.5f, -.125f };
                memcpy(test.bump, bump, sizeof bump);
                memcpy(ref.bump, bump, sizeof bump);
            }
            if (j % 5 == 1) ref.next.stage.color = RS8_DOT3;
            if (triple) {
                if (j >= 8 && j < 16) {
                    unsigned fmt = RS8_V8U8 + j % 3;
                    texture(&ref.next.image, ram + 524288, fmt, RS8_LODS);
                    for (unsigned i = 0; i < RS8_LODS; ++i) ref.next.image.offset[i] += 524288;
                    ref.next.stage.color = fmt == RS8_V8U8 ? RS8_BUMP : RS8_BUMP_LUMINANCE;
                    float bump[] = {-.12f, .75f, -.31f, .185f, .625f, .25f};
                    memcpy(test.bump, bump, sizeof bump);
                    memcpy(ref.bump, bump, sizeof bump);
                } else if (j == 16) {
                    texture(&ref.next.image, ram + 524288, RS8_1555, RS8_LODS);
                    for (unsigned i = 0; i < RS8_LODS; ++i) ref.next.image.offset[i] += 524288;
                }
                ref.third.stage = (RS8Stage){.color = j & 1 ? 7 : 4, .color1 = 2, .color2 = 1,
                    .alpha = 2, .alpha1 = 1, .u = 1, .v = 3, .mag = 2, .min = 2, .mip = j % 4};
                if (!(j % 3)) ram[ref.third.image.offset[1]] ^= 1;
                test.third = ref.third;
                assert(rs8_layer_ok(&ref.third.image, &ref.third.stage, XPDM_BYTES));
            }
            test.next = ref.next;
            assert(rs8_layer_ok(&ref.next.image, &ref.next.stage, XPDM_BYTES));
        }
        assert(rs8_style_ok(&q, XPDM_BYTES));
        uint64_t start = now();
        for (unsigned i = 0; i < per_layer; ++i) rs8_triangle(&ref, v + i * 3);
        uint64_t mid = now();
        assert(rs8_enqueue(&test, v));
        if (dual && j) {
            RS8Material *last = rs8_queue.map.materials + j;
            bool same_next = !(j & 1) && !(triple && j >= 8 && j <= 16);
            assert((last->next.image.offset[0] == last[-1].next.image.offset[0]) == same_next);
            if (triple) assert((last->third.image.offset[0] == last[-1].third.image.offset[0]) == !!(j % 3));
            assert(last->image.offset[0] != last[-1].image.offset[0]);
        }
        tg += now() - mid;
        tc += mid - start;
    }
    assert(rs8_queue.region.faces == layers * per_layer && !!(rs8_queue.region.features & RS8_NEEDS_EXTENDED) == blocks);
    assert(rs8_queue.refs <= RS8_REFS && rs8_queue.materials == layers);
    if (cards == 2) reject_large(&test, &q, v);
    memset(ram, 0xdd, XPDM_BYTES);
    failed = false;
    fail = replay;
    memset(v, 0xa5, per_layer * 3 * sizeof *v);
    uint64_t start = now();
    rs8_flush();
    tg += now() - start;
    fail = false;
    assert(failed == replay && !rs8_pending());
    assert(rs8_stats.batches == totals.batches + !replay && rs8_stats.replays == totals.replays + replay);
    assert(rs8_stats.metal == totals.metal + (replay ? 0 : layers * per_layer));
    assert(rs8_stats.replayed == totals.replayed + (replay ? layers * per_layer : 0));
    assert(rs8_stats.direct == totals.direct);
    assert(submissions == before + 1);
    if (integrated) {
        assert(rendered == draws + 1 && tiled == bins && !last_shift);
        assert(!memcmp(base, d.gpu, ND2_GPU_BYTES));
        printf("RS-GPU triangles mode=%u stages=%u %s geometry=%u CPU=%.2fms %s=%.2fms full colour and depth exact\n",
               mode, extra + 1, blocks ? "DXT XRGB" : "565", layers * per_layer, tc / 1.e6,
               replay ? "replay" : "render", tg / 1.e6);
        free(base);
        free(d.gpu);
    } else {
        assert(tiled == bins + 1 && last_shift == (mode == LARGE ? 4 : 3));
        same(cpu, gpu, cards, layers);
        printf("RS3D tiles %ux%u%s %ux%u cards=%u layers=%u geometry=%u CPU=%.2fms %s=%.2fms VRAM, Z, counters exact\n",
           1u << last_shift, 1u << last_shift, blocks ? " DXT" : "", w, h, cards, extra + 1, layers * per_layer, tc / 1.e6, replay ? "replay" : "Metal", tg / 1.e6);
    }
    free(cpu);
    free(gpu);
    free(ram);
    free(v);
}

// Two descriptions can have the same base level but address different
// lower mips. A matching stamp covers the bytes, not the layout.
// Eleven levels cannot be addressed by taking pitch[i] in the original
// 9+9-word layout. Force both tail offsets, a late change at the same
// address and relocation of the snapshot during GPU or CPU replay.
static void large_mips(unsigned cards, bool replay)
{
    enum { width = 640, height = 480 };
    V2Card *cpu = calloc(cards, sizeof *cpu), *gpu = calloc(cards, sizeof *gpu);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    assert(cpu && gpu && ram);
    board(cpu, cards, width, height);
    memcpy(gpu, cpu, cards * sizeof *cpu);
    ND2 d = {.pixels = (uint32_t *)ram};
    RS8Packet q = {.version = RS8_VERSION, .size = sizeof q, .cards = cards,
                   .width = width, .height = height, .count = 2,
                   .style = {.cull = 1, .shade = 2,
                       .stage = {.color = 2, .color1 = 2, .color2 = 1, .alpha = 2, .alpha1 = 2,
                                 .u = 1, .v = 1, .mag = 1, .min = 1, .mip = 2}}};
    RS8Target ref, test;
    assert(rs8_target(&ref, cpu, cards, &d, &q) && rs8_target(&test, gpu, cards, &d, &q));
    unsigned before = submissions;
    static const struct { unsigned width, height, levels, format; } shapes[] = {
        {512,512,10,RS8_DXT1}, {1024,1024,11,RS8_8888}, {2048,2048,12,RS8_8888},
        {772,380,10,RS8_DXT1}, {1023,641,10,RS8_8888},
        {4096,4096,13,RS8_DXT1}, {4096,1024,13,RS8_8888}
    };
    for (unsigned k = 0; k < sizeof shapes / sizeof *shapes; ++k) {
        unsigned n = shapes[k].width, rows = shapes[k].height, at = XPDM_HEAP, bytes = 0;
        bool dxt = shapes[k].format == RS8_DXT1, npot = (n & (n - 1)) != 0;
        q.style.stage.v = q.style.stage.min = q.style.stage.mag = 1;
        RS8Image *im = &q.image;
        *im = (RS8Image){.width = n, .height = rows, .format = dxt ? RS8_DXT1 : RS8_8888};
        for (unsigned w = n, h = rows; w; w >>= 1, h >>= 1) {
            unsigned pitch = dxt ? ((w + 3) / 4) * 8 : w * 4;
            if (w < 64) pitch += 16;
            unsigned size = pitch * rs8_rows(im->format, h ? h : 1);
            assert(at + size <= XPDM_BYTES && rs8_append_level(im, at, pitch));
            for (unsigned j = 0; j < size; j += 4) {
                uint32_t x = random_word();
                memcpy(ram + at + j, &x, 4);
            }
            at += size;
            bytes += size;
        }
        assert(im->levels == shapes[k].levels && rs8_style_ok(&q, XPDM_BYTES));
        rs8_track(&d);
        test.epoch = d.texture_epoch;
        for (unsigned i = 0; i <= im->levels; ++i) {
            RS8Vertex v[6];
            unsigned level = i < im->levels ? i : i - 1;
            quad(v, 22 * i, 6 * i, 256, 256, 1);
            for (unsigned j = 0; j < 6; ++j) {
                v[j].u = (v[j].x - 22 * i) * (1u << level) / n;
                v[j].v = (v[j].y - 6 * i) * (1u << level) / n;
                if (npot) {
                    // Negative repeats, taps straddling the seam and
                    // rectangular mips that shrink to a single row.
                    v[j].u = (v[j].x - 22*i + .5f) * (1u << level) / 1024 - 2;
                    v[j].v = (v[j].y - 6*i + .5f) * (1u << level) / 1024 - 1;
                }
            }
            if (npot) {
                q.style.stage.min = q.style.stage.mag = 1 + (i & 1);
                q.style.stage.v = (i & 2) ? 3 : 1;
            }
            if (i == im->levels) {
                // Change only the final offset. Keep the old surface and
                // all earlier levels identical, with a valid write epoch.
                memset(ram + at, 0x61, 24);
                rs8_assign_offset(im, level, at);
            }
            rs8_triangle(&ref, v);
            rs8_triangle(&ref, v + 3);
            assert(rs8_enqueue(&test, v));
            assert(rs8_queue.used == bytes * (1 + (i == im->levels)));
            const RS8Face *face = rs8_queue.map.faces + 2 * i;
            assert(fabsf(face->lod - level) < (npot ? .5f : .001f));
        }
        memset(ram, 0x94, XPDM_BYTES);
        failed = false;
        fail = replay;
        rs8_flush();
        fail = false;
        assert(failed == replay && submissions == before + k + 1 && !rs8_pending());
        same(cpu, gpu, cards, n);
        d.texture_epoch = 0;
    }
    puts("RS3D 512/1024/2048/4096 and 772x380/1023x641 DXT and RGBA mip tails, snapshots, VRAM and counters exact");
    free(cpu);
    free(gpu);
    free(ram);
}

// Force a GPU batch with no input texels, then put the only image
// behind a colour stage. Verify the replay copy has the same layout.
static void color_stages(unsigned cards, bool replay)
{
    V2Card *cpu = calloc(cards, sizeof *cpu), *gpu = calloc(cards, sizeof *gpu);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    assert(cpu && gpu && ram);
    board(cpu, cards, 640, 480);
    memcpy(gpu, cpu, cards * sizeof *cpu);
    ND2 d = {.pixels = (uint32_t *)ram};
    RS8Packet q = {.version = RS8_VERSION, .size = sizeof q, .cards = cards,
                   .width = 640, .height = 480, .count = 2,
                   .image = {.format = RS8_COLOR_ONLY},
                   .style = {.cull = 1, .shade = 2, .factor = 0xffff00ff,
                       .stage = {.color = 2, .color1 = 3, .alpha = 2, .alpha1 = 1,
                                 .u = 1, .v = 1, .mag = 1, .min = 1}}};
    RS8Target ref, test;
    assert(rs8_target(&ref, cpu, cards, &d, &q) && rs8_target(&test, gpu, cards, &d, &q));
    RS8Layer middle = {{1,1, RS8_8888, 1, .offset = {XPDM_HEAP}, .pitch = {4}}, q.style.stage};
    middle.stage.color = 4;
    middle.stage.color1 = 2;
    middle.stage.color2 = 1;
    RS8Layer last = {q.image, q.style.stage};
    last.stage.color1 = 17;
    unsigned before = submissions;
    for (unsigned k = 0; k < 2; ++k) {
        if (k) {
            ref.next = test.next = middle;
            ref.third = test.third = last;
            *(uint32_t *)(ram + XPDM_HEAP) = 0xffff0000;
        }
        RS8Vertex v[6];
        quad(v, 280 * k, 15, 256, 256, 1);
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        assert(rs8_queue.region.features == (k ? RS8_NEEDS_LAYERS | RS8_NON_565 : 0));
        assert(rs8_queue.used == 4 * k);
        memset(ram + XPDM_HEAP, 0, 4);
        failed = false;
        fail = replay;
        rs8_flush();
        fail = false;
        assert(failed == replay && submissions == before + k + 1 && !rs8_pending());
        same(cpu, gpu, cards, k);
    }
    puts("RS3D colour-only stages and isolated sampler CPU/Metal exact");

    uint32_t saved = state;
    q.style.factor = 0x49c81677;
    middle.stage.color1 = 16;
    middle.stage.alpha1 = 3 | 16;
    middle.stage.alpha2 = 4;
    for (unsigned a = 0; a < 2; ++a) for (unsigned k = 0; k < 9; ++k) {
        // Copy the blended alpha into RGB on the second pass. The
        // underlying 565 plane would otherwise discard it silently.
        last.stage.color1 = 1 | (a ? 32 : 0);
        middle.stage.color = 12 + k + (k >= 5);
        middle.stage.alpha = 12 + (k + 3) % 5;
        ref.next = test.next = middle;
        ref.third = test.third = last;
        *(uint32_t *)(ram + XPDM_HEAP) = 0x95416f24;
        RS8Vertex v[6];
        quad(v, 32 * k, 16 + 192 * a, 256, 256, 1);
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        assert(rs8_queue.used == 4);
        memset(ram + XPDM_HEAP, 0, 4);
        fail = replay;
        failed = false;
        rs8_flush();
        fail = false;
        assert(failed == replay && !rs8_pending());
        same(cpu, gpu, cards, 2 + 9*a + k);
    }
    assert(submissions == before + 20);
    q.style.stage.color1 = 16;
    q.style.stage.alpha1 = 0;
    rs8_set_operands(&q.style.stage, 1, 1, 5, 0);
    for (unsigned a = 0; a < 2; ++a) for (unsigned k = 0; k < 6; ++k) {
        // A real sampler used exclusively by ARG0, a TEMP read and
        // separate constants at stages 1 and 2. Compare RGB and alpha.
        middle.stage.color = 25 + (k & 1);
        middle.stage.alpha = 26 - (k & 1);
        middle.stage.color1 = 1;
        middle.stage.color2 = 6;
        middle.stage.alpha1 = 5;
        middle.stage.alpha2 = 3 | 16;
        rs8_set_operands(&middle.stage, k < 2 ? 0x12 : k < 4 ? 5 : 0x25,
                         k < 2 ? 6 : 2, k < 4 ? 1 : 5, 0xad374586);
        last.stage.color = last.stage.alpha = 26;
        last.stage.color1 = (k < 4 ? 1 : 5) | (a ? 32 : 0);
        last.stage.color2 = 6;
        last.stage.alpha1 = 5;
        last.stage.alpha2 = 1;
        rs8_set_operands(&last.stage, k < 4 ? 5 : 1, 6, 1, 0x52cd76ec);
        ref.next = test.next = middle;
        ref.third = test.third = last;
        *(uint32_t *)(ram + XPDM_HEAP) = 0x952662d4;
        RS8Vertex v[6];
        quad(v, 60 * k, 16 + 192 * a, 256, 256, 1);
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        assert(rs8_queue.used == 4);
        memset(ram + XPDM_HEAP, 0, 4);
        fail = replay;
        failed = false;
        rs8_flush();
        fail = false;
        assert(failed == replay && !rs8_pending());
        same(cpu, gpu, cards, 20 + 6*a + k);
    }
    assert(submissions == before + 32);
    puts("RS3D MULTIPLYADD and LERP with TEMP and independent constants CPU/Metal exact");
    for (unsigned a = 0; a < 2; ++a) for (unsigned k = 0; k < 6; ++k) {
        // PREMODULATE selects both ARG1s, but only modulates the
        // indicated components of CURRENT in the next stage.
        unsigned mask = 1 + k % 3;
        q.style.stage.color = mask & 1 ? 17 : 2;
        q.style.stage.alpha = mask & 2 ? 17 : 2;
        q.style.stage.color1 = 16;
        q.style.stage.alpha1 = 3;
        middle.stage = last.stage = q.style.stage;
        middle.stage.color = middle.stage.alpha = k < 3 ? 2 : 3;
        middle.stage.color1 = middle.stage.alpha1 = 1;
        middle.stage.color2 = middle.stage.alpha2 = 17;
        last.stage.color = last.stage.alpha = 2;
        last.stage.color1 = 1 | (a ? 32 : 0);
        last.stage.alpha1 = 1;
        ref.next = test.next = middle;
        ref.third = test.third = last;
        *(uint32_t *)(ram + XPDM_HEAP) = 0x956621d4;
        RS8Vertex v[6];
        quad(v, 60 * k, 16 + 192 * a, 256, 256, 1);
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        assert(rs8_queue.used == 4);
        memset(ram + XPDM_HEAP, 0, 4);
        fail = replay;
        failed = false;
        rs8_flush();
        fail = false;
        assert(failed == replay && !rs8_pending());
        same(cpu, gpu, cards, 32 + 6*a + k);
    }
    assert(submissions == before + 44);
    puts("RS3D PREMODULATE RGB and alpha across stages CPU/Metal exact");
    state = saved;
    puts("RS3D nine texture alpha blends with independent RGB and alpha CPU/Metal exact");
    free(cpu);
    free(gpu);
    free(ram);
}

static void mip_lookup(void)
{
    uint8_t ram[48] = {0}, saved[20] = {0};
    ram[28] = 0xff;
    ND2 d = {0}, second = {0};
    rs8_track(&d);
    rs8_track(&second);
    assert(d.texture_epoch && second.texture_epoch && d.texture_epoch != second.texture_epoch);
    RS8Target r = {.ram = ram, .epoch = d.texture_epoch};
    RS8Image img = {.width = 2, .height = 2, .format = RS8_8888, .levels = 2,
                    .pitch = {8, 4}, .offset = {4, 20}};
    unsigned sizes[RS8_LODS] = {16, 4};
    RS8Material m = {.image = img};
    m.image.offset[0] = 0;
    m.image.offset[1] = 16;
    RS8Image empty = {0};
    RS8Queue a = {.map = {.materials = &m, .textures = saved}};
    unsigned slot = rs8_slot(&img);
    a.recent[slot] = 1;
    rs8_origin[slot] = (RS8Origin){.epoch = r.epoch, .image = img};
    assert(rs8_recent(&a, &r, sizes, &img, &empty) == &m.image);
    img.offset[1] = 28;
    assert(!rs8_recent(&a, &r, sizes, &img, &empty));
    img.offset[1] = 20;
    img.pitch[1] = sizes[1] = 8;
    assert(!rs8_recent(&a, &r, sizes, &img, &empty));
    img.pitch[1] = sizes[1] = 4;
    ram[23] = 1;
    r.epoch = second.texture_epoch;
    assert(!rs8_recent(&a, &r, sizes, &img, &empty));
    r.epoch = 0;
    assert(!rs8_recent(&a, &r, sizes, &img, &empty));
}

// Alternate the same two surfaces between both samplers. The last byte
// of a mip changes after 32 draws. A stale snapshot, a hash-only match
// or a lost image after a flush must be visible in the result.
static void alternating(bool tracked)
{
    enum { width = 640, height = 480, bytes = 256 * 256 * 4 };
    V2Card *cpu = calloc(2, sizeof *cpu), *gpu = calloc(2, sizeof *gpu);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    assert(cpu && gpu && ram);
    board(cpu, 2, width, height);
    memcpy(gpu, cpu, 2 * sizeof *cpu);
    ND2 d = {.pixels = (uint32_t *)ram};
    RS8Stage stage = {.color = 4, .color1 = 2, .color2 = 1, .alpha = 2, .alpha1 = 2,
                       .u = 1, .v = 1, .mag = 1, .min = 1};
    RS8Packet q = {.version = RS8_VERSION, .size = sizeof q, .cards = 2, .width = width, .height = height,
                   .count = 2, .style = {.cull = 1, .shade = 2, .stage = stage, .blend = 1,
                                         .source = 5, .destination = 6}};
    RS8Target ref, test;
    assert(rs8_target(&ref, cpu, 2, &d, &q) && rs8_target(&test, gpu, 2, &d, &q));
    ref.next.stage = test.next.stage = stage;
    RS8Image image[3];
    texture(&image[0], ram, RS8_8888, 1);
    texture(&image[1], ram + 2 * bytes, RS8_8888, 1);
    image[1].offset[0] += 2 * bytes;
    assert(rs8_slot(image) != rs8_slot(image + 1));
    image[2] = image[0];
    image[2].offset[0] += 4 * bytes;
    while (rs8_slot(image + 2) != rs8_slot(image)) image[2].offset[0] += 4;
    assert(rs8_image_valid(image + 2, XPDM_HEAP, XPDM_BYTES));
    memset(ram + image[2].offset[0], 0xb1, bytes);
    unsigned first = submissions;
    for (unsigned i = 0; i < 66; ++i) {
        unsigned a = i == 64 ? 2 : (i & 1);
        q.image = image[a];
        ref.next.image = test.next.image = image[(i & 1) ^ 1];
        if (i == 32) {
            unsigned off = image[0].offset[0] + bytes - 1;
            nd2_write(&d, ND2_BASE + off, 1, ram[off] ^ 0xff);
            assert(!d.texture_epoch);
        }
        if (tracked) {
            uint64_t last = test.epoch;
            rs8_track(&d);
            assert(d.texture_epoch && (d.texture_epoch != last) == (i == 0 || i == 32));
            test.epoch = d.texture_epoch;
        }
        RS8Vertex v[6];
        quad(v, i, i, 256, 256, 1);
        assert(rs8_style_ok(&q, XPDM_BYTES) && rs8_layer_ok(&ref.next.image, &ref.next.stage, XPDM_BYTES));
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        assert(rs8_queue.region.features == (RS8_NEEDS_LAYERS | RS8_NON_565));
        unsigned copies = 2 + (i >= 32) + (i >= 64) + (i >= 65);
        assert(rs8_queue.used == copies * bytes);
    }
    memset(ram, 0x82, XPDM_BYTES);
    rs8_flush();
    assert(submissions == first + 1 && !rs8_pending());
    same(cpu, gpu, 2, 66);
    puts("RS3D 132 texture bindings, 5 snapshots, one upload batch, VRAM and counters exact");
    test.epoch = 0; // The next loop writes directly to the buffer.
    // One surface changes each time, while the other switches samplers
    // but still matches. Fill the snapshot buffer exactly and overflow by
    // one image. Both surfaces must be copied into the new batch.
    first = submissions;
    enum { capacity = RS8_SNAPSHOT / bytes };
    for (unsigned i = 0; i < capacity; ++i) {
        q.image = image[i & 1];
        ref.next.image = test.next.image = image[(i & 1) ^ 1];
        ram[image[0].offset[0] + i] ^= 0xff;
        RS8Vertex v[6];
        quad(v, i, i, 256, 256, 1);
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        assert(rs8_queue.used == (i + 1 == capacity ? 2 : i + 2) * bytes);
    }
    assert(submissions == first + 1 && rs8_queue.materials == 1);
    memset(ram, 0x47, XPDM_BYTES);
    fail = true;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed && submissions == first + 2 && !rs8_pending());
    same(cpu, gpu, 2, capacity);
    puts("RS3D cross-sampler reuse, capacity flush and failed submission replay exact");
    // Same draw, same top-level image. First share all three samplers,
    // then give only the last two a different final mip. Distinct stage
    // settings must still apply when the texels themselves are shared.
    texture(&q.image, ram, RS8_8888, 2);
    RS8Image other = q.image;
    unsigned tail = other.pitch[1] * (other.height >> 1);
    unsigned chain = other.pitch[0] * other.height + tail;
    other.offset[1] += 2 * chain;
    memset(ram + other.offset[1], 0xc4, tail);
    assert(rs8_image_valid(&other, XPDM_HEAP, XPDM_BYTES));
    ref.next.stage.min = test.next.stage.min = 2;
    ref.next.stage.mip = test.next.stage.mip = 2;
    ref.third.stage = test.third.stage = test.next.stage;
    ref.third.stage.color = test.third.stage.color = 7;
    for (unsigned i = 0; i < 3; ++i) {
        if (i == 2) {
            unsigned end = other.offset[1] + tail - 1;
            nd2_write(&d, ND2_BASE + end, 1, ram[end] ^ 0x80);
            assert(!d.texture_epoch);
        }
        if (tracked) {
            uint64_t last = test.epoch;
            rs8_track(&d);
            test.epoch = d.texture_epoch;
            assert(test.epoch && (test.epoch != last) == (i != 1));
        }
        ref.next.image = test.next.image = i ? other : q.image;
        ref.third.image = test.third.image = ref.next.image;
        RS8Vertex v[6];
        quad(v, 128 * i, 24, 256, 256, 2);
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v + 3);
        assert(rs8_enqueue(&test, v));
        assert(rs8_queue.used == (i + 1) * chain);
        const RS8Material *m = &rs8_queue.map.materials[i];
        assert(m->next.image.offset[1] == m->third.image.offset[1]);
        assert((m->image.offset[1] == m->next.image.offset[1]) == (i == 0));
    }
    memset(ram, 0x94, XPDM_BYTES);
    failed = false;
    fail = tracked;
    rs8_flush();
    fail = false;
    assert(failed == tracked && !rs8_pending());
    same(cpu, gpu, 2, 3);
    puts("RS3D shared images within a draw, distinct final mips and edits exact");
    free(cpu);
    free(gpu);
    free(ram);
}

static void geometry(unsigned cards, unsigned extra, bool replay, bool blocks)
{
    geometry_test(cards, extra, replay, blocks, MIXED);
}

static struct { uint64_t submit, copy; } rs8_time;
static bool late_error;
static unsigned reject_sample;
static bool checked_submit(const RS8MeshDraw *draw, unsigned count, const RS8Region *r)
{
    if (reject_sample && !--reject_sample) return false;
    return rs8_metal_submit(draw, count, r);
}
static bool checked_complete(void)
{
    assert(rs8_metal_complete());
    if (late_error) {
        RS8Workspace w;
        assert(rs8_metal_map(&w));
        memset(w.plane, 0x9a, 2 * RS8_PIXELS * sizeof(uint32_t));
    }
    return !late_error;
}
#define rs8_metal_complete checked_complete
#define rs8_metal_submit checked_submit
#define rs_boost_time now
#include "voodoo2/frame8.h"
#undef rs_boost_time
#undef rs8_metal_submit
#undef rs8_metal_complete
#include "test-metal-ps8.inc"
#include "test-metal-h5.inc"
#include "test-metal-fixed8.inc"
#include "test-metal-ps20.inc"
#include "test-metal-ps30.inc"
#include "test-metal-fprt.inc"
static unsigned sample_bits8(unsigned n, unsigned mask)
{
    if (n == 8) {
        assert(mask <= 255 && (mask & 15) == (mask >> 4));
        return RS8_H5_AA8 | ((mask & 15) << RS8_AA_SHIFT);
    }
    assert((n == 2 || n == 4 || n == 9) && !(mask >> n));
    if (n == 9) return RS8_AA9 | mask;
    return (n == 2 ? RS8_AA2 : RS8_AA4) | (mask << RS8_AA_SHIFT);
}

#include "test-metal-centroid.inc"
#include "test-metal-volume8.inc"
#include "test-metal-mesh8.inc"
#include "test-metal-alpha8.inc"
#include "test-metal-samples8.inc"
#include "test-metal-depth9.inc"
#include "test-metal-lod8.inc"
#include "test-metal-address8.inc"
#include "check-affine8.inc"
#include "test-metal-channels8.inc"
#include "test-metal-points8.inc"
#include "test-metal-lines8.inc"
#include "test-metal-polygon8.inc"
#include "test-metal-frame8.inc"
#include "test-metal-stats.inc"

extern dispatch_group_t rs8_metal_test_group(void);

typedef struct {
    dispatch_semaphore_t finish;
    long expired;
} WarmGate;

static void hold_build(void *context)
{
    WarmGate *gate = context;
    // Bound the test even if a regression blocks the first map.
    gate->expired = dispatch_semaphore_wait(gate->finish, dispatch_time(DISPATCH_TIME_NOW, 3*NSEC_PER_SEC));
}

// Hold a real warm-up group open even on a hot driver cache. Closing
// or opening a replacement must neither wait for that group nor publish
// its pipeline slots. Repeated cancellation must leave only the last set.
static void warm_reset(unsigned expected, RS8MetalTiming *prior)
{
    RS8MetalTiming observed = {0};
    rs8_metal_measure(&observed);
    extern unsigned rs8_metal_pipeline_count(void);
    RS8Workspace w;
    rs8_metal_warm();
    dispatch_group_t old = rs8_metal_test_group();
    assert(old);
    // Start with populated slots. The extra gate prevents publication
    // until the replacement has been requested.
    dispatch_group_wait(old, DISPATCH_TIME_FOREVER);
    assert(rs8_metal_pipeline_count() == expected);
    dispatch_retain(old);
    WarmGate gate = {.finish = dispatch_semaphore_create(0)};
    dispatch_group_async_f(old, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), &gate, hold_build);
    uint64_t t = now();
    rs8_metal_close();
    rs8_metal_close();
    uint64_t dt = now() - t;
    // The device queue can disappear before the worker returns.
    rs_v2_metal_close();
    bool mapped = false;
    for (unsigned i = 0; i < 8; ++i) {
        // The first restart reaches map without an explicit warm-up.
        if (i) rs8_metal_warm();
        mapped |= rs8_metal_map(&w);
        if (i < 7) rs8_metal_close();
    }
    dispatch_semaphore_signal(gate.finish);
    dispatch_group_wait(old, DISPATCH_TIME_FOREVER);
    dispatch_release(old);
    dispatch_release(gate.finish);
    printf("RS-GPU warm reset: mapped=%u timeout=%u %.3f ms\n", mapped, !!gate.expired, dt*1.e-6);
    assert(!mapped && !gate.expired);
    assert(observed.pending_maps == 8 && observed.first_pending && !observed.first_map);
    uint64_t pending = observed.first_pending;
    dispatch_group_t replacement = rs8_metal_test_group();
    assert(replacement);
    dispatch_group_wait(replacement, DISPATCH_TIME_FOREVER);
    assert(rs8_metal_map(&w) && rs8_metal_pipeline_count() == expected);
    assert(observed.first_map >= pending && observed.first_pending == pending);
    uint64_t first = observed.first_map;
    assert(rs8_metal_map(&w) && observed.first_map == first && observed.pending_maps == 8);
    rs8_metal_measure(prior);
    rs8_metal_close();
    assert(rs8_metal_pipeline_count() == 0);
}

extern void rs8_metal_test_gate(void (*hook)(void *, unsigned), void *context);

typedef struct {
    dispatch_semaphore_t arrived, resume;
    long expired;
    unsigned steps, next;
} WarmStages;

static void hold_stage(void *context, unsigned stage)
{
    WarmStages *s = context;
    assert(stage == s->next);
    ++s->steps;
    s->next = stage + 1;
    dispatch_semaphore_signal(s->arrived);
    s->expired |= dispatch_semaphore_wait(s->resume, dispatch_time(DISPATCH_TIME_NOW, 5*NSEC_PER_SEC));
}

static void warm_draw(RS8Workspace *w, bool reset)
{
    enum { W = 128, H = 128, N = 16*16 };
    typedef struct { float x, y, z, rw; uint32_t color; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = malloc(ND2_GPU_BYTES), .gpu_capacity = 1};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    memset(d.gpu, 0xff, ND2_GPU_BYTES);
    d.state.address = 0x100001;
    d.state.active = ND2_XRGB;
    RS8PointDraw call = {.state = {.size = 0x40400000, .maximum = 0x43800000, .sprite = 1}};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.op = RS8_DRAW, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof *q, .width = W, .height = H, .primitive = RS8_POINTS,
        .vertices = 0x101000, .count = N, .stride = sizeof(Vertex), .fvf = 0x44, .bytes = N*sizeof(Vertex),
        .style = {.cull = 1, .shade = 2, .z = 1, .write_z = 1, .compare_z = 2,
                  .stage = {.color = 1, .alpha = 1}}};
    model->tl = (RS8Transform){.width=W, .height=H, .far_z=0x3f800000};
    memcpy(input + 1, &call, sizeof call);
    Vertex *v = (Vertex *)(input + 4096);
    for (unsigned i = 0; i < N; ++i)
        v[i] = (Vertex){(i%16)*8 + 4, (i/16)*8 + 4, .5f, 1.f, 0xffcc3333};
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, q));
    RS8Stats before = rs8_stats;
    // Stop either side of the release store, even with a hot driver cache.
    WarmStages stages = {.arrived = dispatch_semaphore_create(0), .resume = dispatch_semaphore_create(0)};
    rs8_metal_test_gate(hold_stage, &stages);
    rs8_metal_warm();
    rs8_metal_warm();
    assert(!dispatch_semaphore_wait(stages.arrived, dispatch_time(DISPATCH_TIME_NOW, 60*NSEC_PER_SEC)));
    if (reset) {
        // Cancel between the generation check and publication. The late
        // store must not make either the old workspace or the next one
        // available while the replacement still needs its own join.
        rs8_metal_close();
        rs8_metal_warm();
        dispatch_semaphore_signal(stages.resume);
        assert(!dispatch_semaphore_wait(stages.arrived, dispatch_time(DISPATCH_TIME_NOW, 5*NSEC_PER_SEC)));
        assert(!rs8_metal_map(w));
        stages.next = 0;
        dispatch_semaphore_signal(stages.resume);
        assert(!dispatch_semaphore_wait(stages.arrived, dispatch_time(DISPATCH_TIME_NOW, 60*NSEC_PER_SEC)));
    }
    dispatch_group_t group = rs8_metal_test_group();
    assert(group);
    dispatch_retain(group);
    uint64_t t = now();
    assert(rs8_issue(&d, NULL, 1) == ND2_OK);
    uint64_t dt = now() - t;
    assert(!rs8_pending() && rs8_stats.direct == before.direct + 2*N);
    dispatch_semaphore_signal(stages.resume);
    assert(!dispatch_semaphore_wait(stages.arrived, dispatch_time(DISPATCH_TIME_NOW, 5*NSEC_PER_SEC)));
    RS8MeshArena arena;
    assert(rs8_metal_map(w) && !rs8_metal_mesh_map(&arena));
    assert(rs8_metal_specializing());
    RS8Region probe = {.cards = 1, .width = W, .height = H, .faces = 1};
    for (unsigned i = 0; i < 8; ++i) {
        probe.features = i;
        assert(rs8_metal_triangles(&probe));
    }
    assert(rs8_metal_pixel_pending());
    probe.features = RS8_PIXEL_PROGRAM;
    assert(!rs8_metal_triangles(&probe));
    uint32_t counters[RS8_METRICS];
    assert(!rs8_metal_run(&probe, counters));
    cube_span_path8(CUBE_PS11, 0, false, true);
    probe.features = RS8_PIXEL_PROGRAM20;
    assert(!rs8_metal_triangles(&probe));
    probe.features = RS8_POSITION_MASK;
    assert(!rs8_metal_triangles(&probe));
    probe.features = 0;
    probe.mask = 1;
    assert(!rs8_metal_triangles(&probe));
    extern unsigned rs8_metal_pipeline_count(void);
    assert(!rs8_metal_pipeline_count());
    cube_span_path8(CUBE_PS20, 0, false, true);
    // The point path must still expand sprites on the CPU. Render them
    // on Metal, keeping the depth written by the first CPU draw.
    for (unsigned i = 0; i < N; ++i) {
        v[i].z = i & 1 ? .75f : .25f;
        v[i].color = 0xff3377dd;
    }
    assert(rs8_issue(&d, NULL, 1) == ND2_OK && rs8_pending());
    rs8_flush();
    assert(rs8_stats.points == before.points && rs8_stats.metal == before.metal + 2*N &&
           rs8_stats.replays == before.replays && rs8_stats.refused == before.refused);
    for (unsigned i = 0; i < N; ++i) {
        unsigned at = (unsigned)v[i].y*r.view[0].stride + (unsigned)v[i].x;
        assert((r.view[0].xrgb[at] & 0xffffff) == (i & 1 ? 0xcc3333 : 0x3377dd));
        assert(r.view[0].depth[at] == rs8_z(i & 1 ? .5f : .25f));
    }
    dispatch_semaphore_signal(stages.resume);
    assert(!dispatch_semaphore_wait(stages.arrived, dispatch_time(DISPATCH_TIME_NOW, 60*NSEC_PER_SEC)));
    assert(!rs8_metal_pixel_pending() && rs8_metal_specializing());
    probe.mask = 0;
    probe.features = RS8_PIXEL_PROGRAM;
    assert(rs8_metal_triangles(&probe));
    probe.features = RS8_PIXEL_PROGRAM20;
    assert(!rs8_metal_triangles(&probe));
    cube_span_metal8(CUBE_PS11, 0, false);
    assert(rs8_stats.metal == before.metal + 2*N + 24);
    dispatch_semaphore_signal(stages.resume);
    assert(!dispatch_semaphore_wait(stages.arrived, dispatch_time(DISPATCH_TIME_NOW, 60*NSEC_PER_SEC)));
    assert(!rs8_metal_specializing() && !rs8_metal_mesh_map(&arena));
    probe.features = RS8_PIXEL_PROGRAM20;
    assert(rs8_metal_triangles(&probe));
    probe.features = RS8_POSITION_MASK;
    assert(rs8_metal_triangles(&probe));
    // Both projected ps_2_0 paths must be usable without mesh shaders.
    for (unsigned pass = 0; pass < 2; ++pass) {
        compute_only = pass != 0;
        cube_span_metal8(CUBE_PS20, 0, false);
        assert(rs8_stats.metal == before.metal + 2*N + 24*(pass + 2));
    }
    compute_only = false;
    if (reset) rs8_metal_close();
    dispatch_semaphore_signal(stages.resume);
    dispatch_group_wait(group, DISPATCH_TIME_FOREVER);
    dispatch_release(group);
    if (reset) {
        dispatch_group_t retiring = rs8_metal_test_group();
        if (retiring) dispatch_group_wait(retiring, DISPATCH_TIME_FOREVER);
        assert(!rs8_metal_pipeline_count());
    } else {
        // Native points must now use the same depth surface.
        assert(rs8_metal_mesh_map(&arena));
        for (unsigned i = 0; i < N; ++i) {
            v[i].z = .375f;
            v[i].color = 0xff44dd22;
        }
        assert(rs8_issue(&d, NULL, 1) == ND2_OK && rs8_pending());
        rs8_flush();
        assert(rs8_stats.points == before.points + N && rs8_stats.replays == before.replays &&
               rs8_stats.refused == before.refused);
        for (unsigned i = 0; i < N; ++i) {
            unsigned at = (unsigned)v[i].y*r.view[0].stride + (unsigned)v[i].x;
            assert((r.view[0].xrgb[at] & 0xffffff) == (i & 1 ? 0x44dd22 : 0x3377dd));
            assert(r.view[0].depth[at] == rs8_z(i & 1 ? .375f : .25f));
        }
    }
    assert(!rs8_metal_specializing());
    rs8_metal_test_gate(NULL, NULL);
    dispatch_release(stages.arrived);
    dispatch_release(stages.resume);
    printf("RS-GPU first draw: CPU to projected to %s, timeout=%u %.3f ms\n",
           reset ? "reset" : "points", !!stages.expired, dt*1.e-6);
    assert(!stages.expired && stages.steps == (reset ? 6u : 4u));
    free(input);
    free(d.pixels);
    free(d.gpu);
}

int main(void)
{
    RS8Workspace w;
    if (!rs8_metal_map(&w)) {
        fprintf(stderr, "No usable Apple GPU or RS3D Metal pipeline\n");
        return 1;
    }
    RS8MetalTiming timing = {0};
    rs8_metal_measure(&timing);
    for (enum StatsPath p = ST_CPU; p <= ST_LATE; ++p) {
        glide_pixel_stats(p, false, false);
        glide_pixel_stats(p, false, true);
        glide_pixel_stats(p, true, false);
        glide_pixel_stats(p, true, true);
    }
    glide_stipple_sequence();
    puts("Glide stipple: pattern, clipped rows, rotate, disabled phase and replay OK");
    puts("RS-GPU Glide 16/32-bit statistics: CPU, compute, both render paths, deferred and replay exact");
    // Exercise synchronous, cancelled-at-reset and asynchronous startup.
    extern unsigned rs8_metal_pipeline_count(void);
    unsigned pipelines = rs8_metal_pipeline_count();
    assert(pipelines);
    rs8_metal_close();
    warm_reset(pipelines, &timing);
    for (unsigned reset = 0; reset < 8; ++reset) {
        if (reset & 1) {
            warm_draw(&w, reset & 2);
            assert(rs8_metal_pipeline_count() == (reset & 2 ? 0 : pipelines));
        } else {
            rs8_metal_warm();
            rs8_metal_warm();
        }
        rs8_metal_close();
        dispatch_group_t retiring = rs8_metal_test_group();
        if (retiring) dispatch_group_wait(retiring, DISPATCH_TIME_FOREVER);
        assert(rs8_metal_pipeline_count() == 0);
    }
    printf("RS-GPU Metal warm-up and reset: %u pipelines, no stale slots\n", pipelines);
    for (unsigned cards = 1; cards <= 2; ++cards) {
        rs8_metal_warm();
        rs8_metal_warm();
        dispatch_group_wait(rs8_metal_test_group(), DISPATCH_TIME_FOREVER);
        failed = false;
        exercise(cards, false);
        rs8_metal_close();
    }
    exercise(2, true);
    for (unsigned i = 0; i < 16; ++i) {
        tall_plane(i & 1, i & 2, i & 4, i & 8, 1024, false);
        tall_plane(i & 1, i & 2, false, i & 8, 2048, i & 4);
    }
    puts("RS-GPU 1024/2048-square targets: render, tiled compute and replay match CPU through the last pixel");
    for (unsigned i = 0; i < 4; ++i) sprite_stream(i & 1, i & 2);
    puts("RS-GPU 191 sprite packets in one batch, 565 and XRGB, colour and depth exact including replay");
    for (unsigned i = 0; i < 4; ++i) check_layers(i);
    puts("RS3D layered level-zero images and late mip selection exact");
    for (unsigned n = 0; n < 2; ++n) {
        geometry(1, n, false, false);
        geometry(2, n, false, false);
        geometry(2, n, true, false);
    }
    geometry(1, false, false, true);
    geometry(2, true, false, true);
    geometry(2, true, true, true);
    geometry(1, 2, false, false);
    geometry(2, 2, false, false);
    geometry(2, 2, false, true);
    geometry(2, 2, true, true);
    assert(rs8_metal_map(&w));
    full_bins(w.bins, false);
    full_bins(w.bins, true);
    tiny_uv();
    guard_edges();
    subpixel_tiles();
    geometry_test(1, 0, false, false, SUBPIXEL);
    for (unsigned mode = MIXED; mode < LARGE; ++mode) {
        state = 13283;
        geometry_test(2, 0, false, false, mode);
    }
    geometry_test(2, 0, true, false, SUBPIXEL);
    geometry_test(2, 0, false, false, LARGE);
    for (unsigned mode = MIXED; mode <= LARGE; ++mode) {
        state = 13283;
        geometry_test(0, 0, false, false, mode);
    }
    geometry_test(0, 2, false, false, MIXED);
    geometry_test(0, 2, false, true, MIXED);
    geometry_test(0, 2, true, true, SUBPIXEL);
    mip_lookup();
    check_discrete_mips();
    // The legacy setting must leave pixel programs, trilinear and
    // anisotropic samples, and both Glide LOD modes unchanged.
    rs8_legacy_mips = true;
    perspective_mips(3, 2, false, false, -.25f, 0, 0, 0);
    perspective_mips(2, 3, true, false, 0, 0, 0, 0);
    perspective_mips(1, 2, false, true, .25f, 0, 0, 8);
    perspective_mips(1, 2, true, false, .25f, 0, RS8_MIP_FLOOR, 0);
    perspective_mips(0, 2, false, false, .25f, 0, RS8_MIP_DITHER, 0);
    rs8_legacy_mips = false;
    for (unsigned sampler = 0; sampler < 6; ++sampler) {
        projected_mips(sampler, 1, false, 1);
        projected_mips(sampler, 2, false, 1);
        if (sampler < 4) {
            for (unsigned path = 0; path < 3; ++path) {
                projected_mips(sampler, path, true, 1);
                if (sampler == 0 || sampler == 3)
                    projected_mips(sampler, path, true, sampler ? 4 : 2);
            }
        }
    }
    for (unsigned sampler = 0; sampler < 3; ++sampler) {
        repeat_boundary(sampler, false);
        repeat_boundary(sampler, true);
    }
    for (unsigned sampler = 0; sampler < 4; ++sampler) {
        for (unsigned mip = 1; mip <= 3; ++mip) {
            for (unsigned replay = 0; replay < 2; ++replay) {
                perspective_mips(sampler, mip, replay, false, 0, 0, 0, 0);
                perspective_mips(sampler, mip, replay, true, 0, 0, 0, 0);
                perspective_mips(sampler, mip, replay, false, 1.25f, 0, 0, 0);
                perspective_mips(sampler, mip, replay, true, -1.25f, 1, 0, 0);
                if (mip > 1) {
                    perspective_mips(sampler, mip, replay, false, 0, 0, 0, 4);
                    perspective_mips(sampler, mip, replay, true, 1.25f, 0, 0, 8);
                    perspective_mips(sampler, mip, replay, false, .25f, 0, 0, 16);
                }
                if (sampler != 2 && mip == 2) {
                    perspective_mips(sampler, mip, replay, false, .75f, 0, RS8_MIP_FLOOR, 0);
                    perspective_mips(sampler, mip, replay, false, .25f, 0, RS8_MIP_DITHER, 0);
                    perspective_mips(sampler, mip, replay, true, -.25f, 0, RS8_MIP_DITHER, 0);
                }
            }
        }
    }
    large_mips(1, false);
    large_mips(2, false);
    large_mips(2, true);
    color_stages(1, false);
    color_stages(2, false);
    color_stages(2, true);
    alternating(false);
    alternating(true);
    for (unsigned mask = 0; mask < 34; ++mask) {
        sparse_pixel_colors(mask, NULL);
        unsigned second = (mask >> 1) & 1;
        RS8PS20State storage = {0};
        RS8PSCode mov = {.size = 3, .code = {1, 0x800f0000, 0x90e40000 + second}};
        assert(rs8_ps_decode(&storage.base.program, &mov));
        sparse_pixel_colors(mask, &storage.base);
        RS8PS20Code mov20 = {.size = 6, .code = {
            0x0200001f, 0x80000000, 0x900f0000 + second,
            0x02000001, 0x800f0800, 0x90e40000 + second}};
        RS8PS20Info info;
        assert(rs8_ps20_decode(&info, storage.inst, &mov20));
        storage.outputs = info.outputs;
        storage.base.model20 = 1;
        storage.base.program.count = info.count;
        sparse_pixel_colors(mask, &storage.base);
        mesh_pole_program(&storage, second ? POLE_SECONDARY : POLE_DIFFUSE);
        sparse_pixel_colors(mask, &storage.base);
    }
    puts("RS-GPU sparse clipped colors, fixed / PS 1.1 / 2.0 / 2.a derivatives, capacity and replay exact");
    puts("RS-GPU sparse colors: 136 cases, 3342336 pixels exact on Metal, compute and replay");
    for (unsigned mode = 0; mode < 4; ++mode) h5_combiner(mode & 1, mode & 2);
    for (unsigned mode = 0; mode < 4; ++mode) fixed_eight(mode & 1, mode & 2);
    puts("RS-GPU seven and eight fixed stages: Metal, compute and replay OK");
    pixel_programs(1, false, false, false, false);
    pixel_programs(2, false, false, false, false);
    pixel_programs(2, true, false, false, false);
    pixel_programs(1, false, true, false, false);
    pixel_programs(1, true, true, false, false);
    // Reproduces a green-channel rounding difference at (202,98)
    // when the host contracts the ps.1.1 multiply and add.
    state = 3506384744u;
    pixel_programs(1, false, true, true, false);
    pixel_programs(1, true, true, true, false);
    pixel_programs(1, false, true, true, true);
    pixel_programs(1, true, true, true, true);
    pixel_programs(2, false, false, false, true);
    for (unsigned i = 0; i < 64; ++i) pixel_program20(i & 1, i & 2, i & 4, i & 8, i & 16, i & 32, false, false);
    for (unsigned i = 0; i < 32; ++i) pixel_program20(i & 1, i & 2, i & 4, i & 8, false, i & 16, true, false);
    for (unsigned i = 0; i < 8; ++i) pixel_program20(i & 1, true, true, false, false, i & 2, i & 4, true);
    puts("RS-GPU ps_2_b: 512 slots, r31, texture helpers, depth, MRT, Metal and recovery OK");
    for (unsigned i = 0; i < 16; ++i) pixel_program20(i & 1, i & 2, true, false, false, i & 4, i & 8, 2);
    puts("RS-GPU ps_2_a: DSX/DSY, conditional TEXLDD, complementary masks, MRT and recovery OK");
    for (unsigned i = 0; i < 16; ++i) pixel_program20(i & 1, i & 2, true, false, false, i & 4, i & 8, 3);
    puts("RS-GPU ps_2_x: derivatives through rep, static branches, calls, breaks and recovery OK");
    for (unsigned i = 0; i < 16; ++i) pixel_program20(i & 1, i & 2, true, false, false, i & 4, i & 8, 4);
    puts("RS-GPU ps_2_x: divergent pixel branches, early loop exits, predicated calls and derivatives OK");
    test_float_outputs();
    for (unsigned i=0; i<4; ++i) outputs30(i & 1, i & 2);
    puts("RS-GPU ps_3_0: four conditional, split and texture exports, Metal and recovery OK");
    for (unsigned i=0; i<8; ++i) pixel_program30(i & 1, i & 2, i & 4);
    for (unsigned i=0; i<4; ++i) {
        pixel_centroid(2,3,i & 1,i & 2,false,false);
        pixel_centroid(4,15,i & 1,i & 2,false,false);
        pixel_centroid(4,12,i & 1,i & 2,false,false);
        pixel_centroid(4,15,i & 1,i & 2,true,false);
        pixel_centroid(4,12,i & 1,i & 2,true,false);
        pixel_centroid(2,1,i & 1,i & 2,true,false);
        pixel_centroid(4,9,i & 1,i & 2,false,true);
        pixel_centroid(2,3,i & 1,i & 2,true,true);
        pixel_centroid(9,511,i & 1,i & 2,false,false);
        pixel_centroid(9,511,i & 1,i & 2,true,false);
        pixel_centroid(9,0x101,i & 1,i & 2,false,false);
        pixel_centroid(9,0x100,i & 1,i & 2,true,true);
    }
    puts("RS-GPU ps_3_0: c223, indexed v8/v9, explicit LOD, both windings and pixel centres OK");
    for (unsigned i = 0; i < 120; ++i)
        volume_program(i%4, 1 + (i/4)%5, (i/20)%3, i >= 60, 0, 0, false, false);
    for (unsigned i = 0; i < 80; ++i)
        volume_program(i%4, 1 + (i/4)%5, (i/20)%2, i >= 40, 0, 0, false, true);
    puts("RS-GPU 11x7x19 volumes: 81920 pixels, five W modes, point, linear and replay exact");
    volume_formats();
    for (unsigned mode = 0; mode < CUBE_PROGRAMS; ++mode)
        for (unsigned test = 0; test < VOLUME_SPAN_CASES; ++test) for (unsigned replay = 0; replay < 2; ++replay)
            volume_span_metal8(mode,test,replay);
    puts("RS-GPU anisotropic volume: 147456 samples on three axes, 1x-16x, W, bias, shaders and replay OK");
    for (unsigned mode = 0; mode < CUBE_PROGRAMS; ++mode)
        for (unsigned i = 0; i < 6; ++i) cube_lod_metal8(mode, i%3, i >= 3);
    puts("RS-GPU cube LOD: 4608 seam, Z and radial samples exact on Metal and replay");
    for (unsigned mode = 0; mode < CUBE_PROGRAMS; ++mode)
        for (unsigned test = 0; test < CUBE_SPAN_CASES; ++test) for (unsigned replay = 0; replay < 2; ++replay)
            cube_span_metal8(mode,test,replay);
    puts("RS-GPU anisotropic cube: 82944 samples on six faces, 1x-16x, clamp and bias, shaders and replay OK");
    for (unsigned mode = STEP_AR; mode < STEP_PROGRAMS; ++mode)
        for (unsigned i = 0; i < 4; ++i) cube_lod_metal8(mode, i%2, i >= 2);
    puts("RS-GPU dependent LOD: 3072 samples exact on Metal and replay");
    puts("RS-GPU volumes: 122880 pixels, five W modes, depth-only LOD and replay exact");
    puts("RS-GPU: ps_2_0 MRT colour masks, blend, TEXKILL, counts and failed GPU recovery OK");
    puts("RS-GPU occlusion after TEXKILL, 6144 samples exact on CPU, Metal and failed submissions");
    puts("RS-GPU ps_2_0: mixed draw, projective NPOT, cube and biased dependent mip exact including replay");
    for (unsigned i = 0; i < 37; ++i)
        for (unsigned wide = 0; wide < 2; ++wide) frame_test(wide, i);
    puts("RS-GPU delayed pass: scheduled flips, visibility across calls, status and replay exact");
    const unsigned patterns[] = {2,4,9};
    for (unsigned mode = 0; mode < AA_TESTS; ++mode)
        for (unsigned format = 0; format < 4; ++format)
            for (unsigned p = 0; p < 3; ++p)
                sample_frame(patterns[p], format & 1, format & 2, mode);
    rs8_configure_raster("legacy", NULL, NULL, NULL);
    sample_frame(9, true, true, AA_MASK);
    sample_frame(9, true, false, AA_CARRY_MASK);
    sample_frame(9, true, true, AA_REPLAY);
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    printf("RS-GPU 2x/4x/9x: %d deferred pass tests, legacy resolves, masks, polling, early reads and failed passes OK\n",
           AA_TESTS * 12 + 3);
    for (unsigned i = 0; i < 2; ++i) {
        mesh_perspective(4, i, 0, false, 0, false);
        mesh_perspective(4, i, 0, false, 0, true);
        mesh_perspective(4, i, 2, false, 0, false);
        for (unsigned fog = 0; fog < 4; ++fog) {
            mesh_perspective(4, i, RS8_SHADE_PERSPECTIVE, false, fog, false);
            mesh_perspective(4, i, RS8_SHADE_PERSPECTIVE, true, fog, false);
        }
    }
    for (unsigned mode = 0; mode < 8; ++mode)
        for (unsigned side = 0; side < 4; ++side)
            for (unsigned path = 0; path < 5; ++path)
                mesh_eye_plane(mode, side, path);
    puts("RS-GPU colors across W=0, 327680 pixels exact on Metal, replay and CPU");
    mesh_screen_fixed_axes(false);
    mesh_screen_fixed_axes(true);
    puts("RS-GPU fixed 2D and cube screen coordinates: 229376 pixels exact on CPU, Metal, compute and replay");
    for (unsigned mask = 0; mask < 32; ++mask)
        mesh_clipped_ramp(mask & 1, mask & 2, !!(mask & 4), mask & 8, mask & 16);
    puts("RS-GPU clipped flat and smooth colours with fog, 262144 pixels exact on Metal and replay");
    for (unsigned mask = 0; mask < 16; ++mask)
        mesh_clipped_ramp(mask & 1, mask & 2, RS8_FOG_FACTOR, mask & 4, mask & 8);
    puts("RS-GPU independent vertex fog, 131072 clipped pixels exact on Metal and replay");
    for (unsigned mask = 0; mask < 32; ++mask) {
        unsigned mode = RS8_FOG_PIXEL | (mask & 16 ? RS8_FOG_W | 3 : 1);
        mesh_clipped_ramp(mask & 1, mask & 2, mode, mask & 4, mask & 8);
    }
    puts("RS-GPU clipped meshes, untextured Z/W fog, 262144 pixels exact on Metal and replay");
    rs8_four_bit_grid = rs8_use_four_bits("4");
    assert(rs8_four_bit_grid);
    for (unsigned mask = 0; mask < 32; ++mask)
        mesh_subpixel_ramp(mask & 1, mask & 2, mask & 4, mask & 8, mask & 16);
    for (unsigned mask = 0; mask < 16; ++mask)
        mesh_band_edges(mask & 1, mask & 2, mask & 4, mask & 8, BAND_UNIT);
    puts("RS-GPU 1/16 edge ownership, D16 and texture coordinates, 1277952 samples exact");
    rs8_configure_raster("legacy", NULL, NULL, NULL);
    for (unsigned mask = 0; mask < 16; ++mask)
        mesh_band_edges(mask & 1, mask & 2, mask & 4, mask & 8, BAND_UNIT);
    for (unsigned mask = 0; mask < 8; ++mask)
        mesh_band_edges(mask & 1, mask & 2, mask & 4, true, BAND_MATRIX);
    for (unsigned mask = 0; mask < 8; ++mask) {
        mesh_band_edges(mask & 1, mask & 2, mask & 4, true, BAND_SCALED);
        if ((mask & 2) || rs8_metal_alpha_supported())
            mesh_band_edges(mask & 1, mask & 2, mask & 4, true, BAND_SCALED_DEPTH);
    }
    puts("RS-GPU legacy matrix-scaled viewport, with and without depth, exact on Metal and replay");
    for (unsigned mask = 0; mask < 16; ++mask)
        mesh_guard_grid(mask & 1, mask & 2, mask & 4, mask & 8);
    puts("RS-GPU legacy guard band, 262144 pixels exact on Metal and replay");
    for (unsigned mask = 0; mask < 4; ++mask)
        if ((mask & 1) || rs8_metal_alpha_supported()) mesh_legacy_depth(mask & 1, mask & 2);
    puts("RS-GPU legacy D24 sloping planes, projected, indexed where supported and replay exact");
    rs8_configure_raster("legacy", "8", NULL, NULL);
    for (unsigned mask = 0; mask < 16; ++mask)
        mesh_band_edges(mask & 1, mask & 2, mask & 4, mask & 8, BAND_UNIT);
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    puts("RS-GPU legacy 1/16 midpoint ties, perspective and 1/256 override, 2523136 samples exact");
    rs8_four_bit_grid = false;
    for (unsigned mask = 0; mask < 32; ++mask)
        mesh_subpixel_ramp(mask & 1, mask & 2, mask & 4, mask & 8, mask & 16);
    puts("RS-GPU subpixel ramps, 131072 D16 values + 131072 texture samples exact on Metal and replay");
    for (unsigned mask = 0; mask < 16; ++mask)
        mesh_band_edges(mask & 1, mask & 2, mask & 4, mask & 8, BAND_UNIT);
    puts("RS-GPU 1/256 edge ownership, 1015808 indexed and projected samples exact on Metal and replay");
    for (unsigned mask = 0; mask < 8; ++mask) mesh_constant_depth(mask & 1, mask & 2, mask & 4);
    for (unsigned overlay = 0; overlay < 2; ++overlay) {
        mesh_depth_grid(overlay, true);
        if (rs8_metal_alpha_supported()) mesh_depth_grid(overlay, false);
    }
    printf("RS-GPU indexed D16 plane and additive overlay, %u color and depth pairs exact\n",
           rs8_metal_alpha_supported() ? 131072u : 65536u);
    compute_only = true;
    for (unsigned packed = 0; packed < 2; ++packed) mesh_constant_depth(packed, true, false);
    compute_only = false;
    puts("RS-GPU constant D16 and D24S8 on odd-size triangles, 1002240 exact depths");
    for (unsigned mask = 0; mask < 32; ++mask)
        metal_address8(mask & 1, mask & 2, mask & 4, mask & 8, mask & 16);
    puts("RS-GPU sRGB sampling, filtering, blending and writes exact on Metal and replay");
    puts("RS-GPU all 25 address pairs, 1638400 NPOT and DXT5 pixels exact on Metal, compute and replay");
    mesh_far_depth();
    mesh_clipped_depth();
    puts("RS-GPU replay at four viewport edges, 186 D24 samples within 2 steps, no scissor leaks");
    for (unsigned mask = 0; mask < 4; ++mask) metal_d16_equal(mask & 1, mask & 2);
    puts("RS-GPU D16 half steps, 65536 EQUAL colour and depth pairs on Metal, compute and replay");
    for (unsigned mask = 0; mask < 8; ++mask) {
        metal_depth9(mask & 1, mask & 2, mask & 4, false, 8, false);
        metal_depth9(mask & 1, mask & 2, mask & 4, false, 4, false);
        metal_depth9(mask & 1, mask & 2, mask & 4, false, 1, false);
        metal_depth9(mask & 1, mask & 2, mask & 4, false, 0, false);
        metal_depth9(mask & 1, mask & 2, mask & 4, false, 32, false);
        metal_depth9(mask & 1, mask & 2, mask & 4, false, 8, true);
        if (mask & 1) metal_depth9(true, mask & 2, mask & 4, true, 8, false);
    }
    puts("RS-GPU D24FS8: 20e4 ties, two-sided stencil, Metal, compute and replay exact");
    puts("RS-GPU D32 and D32F: 16/32-bit colour, Metal, compute and replay exact");
    for (unsigned mask = 0; mask < 40; ++mask)
        metal_glide_depth(mask & 1, mask & 2, mask & 4, mask / 8);
    puts("RS-GPU Glide H5 blend equations: 1048576 pixels exact on Metal, compute and replay");
    puts("RS-GPU Glide A1R5G5B5: 524288 pixels exact on Metal, compute and replay");
    puts("RS-GPU Glide auxiliary alpha: 524288 pixels exact on Metal, compute and replay");
    puts("RS-GPU Glide fog + independent Z/W, 262144 pixels exact on Metal, compute and replay");
    for (unsigned mask = 0; mask < 8; ++mask) {
        metal_pixel_fog(mask & 1, mask & 2, mask & 4, false);
        metal_pixel_fog(mask & 1, mask & 2, mask & 4, true);
    }
    puts("RS-GPU W fog + independent Glide Z16/Z24 and signed bias, 262144 samples exact");
    puts("RS-GPU Z/W linear, exp and exp2 fog, 262144 pixels exact on Metal, compute and replay");
    for (unsigned layout = 0; layout < 19; ++layout) for (unsigned mask = 0; mask < 8; ++mask) {
        metal_channels(mask & 1, mask & 2, mask & 4, layout, false);
        if (layout >= 10) metal_channels(mask & 1, mask & 2, mask & 4, layout, true);
    }
    puts("RS-GPU sRGB: extended RGB and luminance fixed stages and PS 2.0 exact on Metal, compute and replay");
    puts("RS-GPU YUY2/UYVY and RGBG/GRGB: point, linear, PS 2.0 and final mip exact on Metal, compute and replay");
    puts("RS-GPU P8/A8P8: palette changes, point, linear and final mip exact on Metal, compute and replay");
    puts("RS-GPU CxV8U8: point and linear, 256-square, 4096-wide and final mip exact on Metal, compute and replay");
    puts("RS-GPU D24S8 mask, alpha, wrap, saturation, discard and Z writes exact on Metal and replay");
    metal_eye_depth(false);
    metal_eye_depth(true);
    for (unsigned mask = 0; mask < 8; ++mask)
        mesh_index32(mask & 1, mask & 2, mask & 4);
    puts("RS-GPU DWORD indices 0..262143, sparse VB and gather, 131072 pixels exact on Metal and replay");
    mesh_camera_edges(false, false);
    mesh_camera_edges(true, false);
    mesh_camera_edges(false, true);
    mesh_camera_edges(true, true);
    mesh_exp_fog(false, false);
    mesh_exp_fog(false, true);
    mesh_exp_fog(true, false);
    mesh_exp_fog(true, true);
    if (rs8_metal_alpha_supported()) mesh_fog_ramp(false);
    mesh_fog_ramp(true);
    mesh_coverage_grid(false);
    mesh_coverage_grid(true);
    mesh_cut_winding(false);
    mesh_cut_winding(true);
    rs8_metal_alpha_disable(true);
    mesh_cut_winding(false);
    rs8_metal_alpha_disable(false);
    mesh_cut_edge(false, ~0u);
    mesh_cut_edge(false, 1);  // Force a full cache at the first polygon.
    mesh_cut_edge(false, 0);  // No cache available.
    mesh_cut_edge(true, ~0u);
    puts("RS-GPU: 256 guard, eye and near plane edge ties, 16 constant-axis cases on Metal, overflow, uncached and replay");
    affine_alpha();
    compute_only = true;
    affine_alpha();
    compute_only = false;
    fail = true;
    affine_alpha();
    fail = false;
    for (unsigned p=0; p<3; ++p)
        for (unsigned i=0; i<8; ++i)
            for (unsigned mode=0; mode<3; ++mode)
                texture_samples8(patterns[p], mode, i&1, i&2, i&4, MS8);
    puts("RS-GPU MSAA texture cuts: fixed, ps_1_1 and ps_1_4 at pixel centres, Z per sample OK");
    for (unsigned n=2; n<=8; n*=2)
        for (unsigned i=0; i<8; ++i)
            for (unsigned mode=0; mode<3; ++mode) {
                texture_samples8(n, mode, i&1, i&2, i&4, SS8_565);
                texture_samples8(n, mode, i&1, i&2, i&4, SS8_1555);
                texture_samples8(n, mode, i&1, i&2, i&4, SS8_8888);
            }
    puts("RS-GPU Glide 2x/4x/8x RGB565, ARGB1555 and ARGB8888: fixed, ps_1_1 and ps_1_4 texture, alpha test and Z per sample OK");

    for (unsigned mode=0; mode<3; ++mode) {
        color_samples8(2,3,mode,false,false);
        color_samples8(4,15,mode,true,false);
        color_samples8(4,10,mode,false,false);
        color_samples8(4,15,mode,false,true);
        color_samples8(9,511,mode,false,false);
        color_samples8(9,256,mode,true,false);
        color_samples8(9,427,mode,false,true);
    }
    rs8_configure_raster("legacy", NULL, NULL, NULL);
    for (unsigned mode=0; mode<3; ++mode) {
        color_samples8(4,10,mode,true,false);
        color_samples8(9,511,mode,false,false);
    }
    legacy_color_samples8(2,false,false);
    legacy_color_samples8(4,true,false);
    legacy_color_samples8(9,false,true);
    mesh_samples8(false,false);
    mesh_samples8(true,true);
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    puts("RS-GPU MSAA: legacy fixed colours clamped at centre, shader centroids unchanged");
    for (unsigned mask = 0; mask < 8; ++mask) metal_samples8(mask & 1 ? 2 : 4, mask & 2, mask & 4);
    for (unsigned i = 0; i < 4; ++i) metal_samples8(9, i & 1, i & 2);
    for (unsigned k = 0; k < 16; ++k)
        layer_samples8(k&1 ? 2 : 4, k&2, k&4, k&8, false);
    layer_samples8(4, false, false, false, true);
    layer_samples8(2, true, true, true, true);
    for (unsigned k = 0; k < 8; ++k)
        layer_samples8(9, k&1, k&2, k&4, false);
    layer_samples8(9, true, false, false, true);
    puts("RS-GPU MSAA: ordered colour modulation and alpha, split draws and recovery OK");
    for (unsigned deferred = 0; deferred < 2; ++deferred) {
        mesh_samples8(false, deferred);
        mesh_samples8(true, deferred);
    }
    puts("RS-GPU: per-sample colour/depth, masks, counts, tiled, indexed and recovery OK");
    metal_constant_w(false);
    metal_constant_w(true);
    puts("RS-GPU 19152 eye-plane depth samples within four steps and 125440 flat depths exact");
    mesh_multipass(true, false, false, false);
    mesh_multipass(false, true, false, false);
    mesh_multipass(true, true, true, false);
    mesh_multipass(false, false, true, false);
    mesh_test(false, false, 1);
    mesh_test(true, false, 32);
    mesh_test(true, true, 1);
    mesh_test(false, false, 2);
    mesh_test(true, false, 2);
    mesh_test(true, true, 2);
    for (unsigned wide = 0; wide < 2; ++wide) {
        mesh_pass(wide, false, 2, 0, true);
        mesh_pass(wide, true, 2, 0, true);
        mesh_rectangles(wide, false);
        mesh_rectangles(wide, true);
    }
    puts("RS-GPU scissor: per-draw rectangles, indexed geometry, overlays and points, 16/32 bit, Metal and replay OK");
    extern unsigned rs8_metal_special_hits(void);
    assert(!rs8_metal_special_hits());
    // Exercise the uncached vertex specializations even when the D16
    // pass would otherwise use prepared vertices on this GPU.
    rs8_metal_alpha_disable(true);
    mesh_grid(false, false, 1, true);
    mesh_grid(true, false, 2, true);
    mesh_grid(true, true, 2, true);
    mesh_grid(false, false, 1, 2);
    mesh_grid(true, false, 2, 2);
    mesh_grid(true, true, 2, 2);
    mesh_grid(true, false, 1, 23);
    mesh_grid(false, false, 1, 23);
    mesh_grid(true, true, 1, 23);
    for (unsigned mode = 24; mode <= 29; ++mode) {
        mesh_grid(true, false, 1, mode);
        mesh_grid(false, false, 1, mode);
        mesh_grid(true, true, 1, mode);
        mesh_grid(false, true, 1, mode);
    }
    assert(rs8_metal_special_hits() >= 6);
    rs8_metal_alpha_disable(false);
    if (rs8_metal_alpha_supported()) {
        unsigned hits = rs8_metal_alpha_hits(true);
        mesh_grid(true, false, 2, 1);
        mesh_grid(false, false, 1, 2);
        mesh_grid(true, false, 1, 23);
        for (unsigned mode = 24; mode <= 29; ++mode) mesh_grid(true, false, 1, mode);
        assert(rs8_metal_alpha_hits(true) > hits);
    }
    mesh_multipass(true, false, false, true);
    mesh_multipass(false, true, false, true);
    mesh_multipass(true, true, true, true);
    mesh_multipass(false, false, true, true);
    rs8_metal_alpha_disable(true);
    for (unsigned variant = 7; variant <= 11; ++variant) {
        unsigned hits = rs8_metal_special_hits();
        mesh_grid(true, false, 2, variant);
        unsigned expected = variant == 7 ? 2 : variant == 11 ? 0 : 1;
        assert(rs8_metal_special_hits() == hits + expected);
    }
    rs8_metal_alpha_disable(false);
    // A repeated declaration may specialize. Keep these draws after
    // the cold-cache checks and exercise both paths before replay.
    mesh_packed_inputs(false);
    mesh_packed_inputs(false);
    mesh_packed_inputs(true);
    // The VS fog case can cache a specialized program. Run after the
    // cold-start checks. Cover both cached and direct transformations.
    for (unsigned legacy = 0; legacy < 2; ++legacy) {
        mesh_vertex_bytes(legacy, false);
        mesh_vertex_bytes(legacy, true);
        if (rs8_metal_alpha_supported()) {
            rs8_metal_alpha_disable(true);
            mesh_vertex_bytes(legacy, false);
            rs8_metal_alpha_disable(false);
        }
    }
    unsigned alpha_start = rs8_metal_special_hits();
    mesh_light_ramp(false);
    mesh_light_ramp(true);
    for (unsigned i = 0; i < 4; ++i) mesh_alpha_ramp(i & 1, i & 2);
    mesh_alpha_capacity(false);
    mesh_alpha_capacity(true);
    if (rs8_metal_alpha_supported()) assert(rs8_metal_special_hits() > alpha_start);
    mesh_sparse_snapshot();
    for (unsigned shader = CLIP_PS14; shader <= CLIP_QUAD; ++shader) {
        for (unsigned depth = 0; depth <= 1; ++depth) {
            mesh_clipped_program(shader, false, false, 1, depth, 1);
            mesh_clipped_program(shader, true, false, 1, depth, 1);
        }
    }
    mesh_clipped_program(CLIP_PS14, false, true, 1, true, 1);
    // Just beyond the old 16 MiB limit. Every T5 draw must retain
    // the same depth plane, including the last 192 vertices.
    mesh_clipped_program(CLIP_PS14, false, false, 456, true, 1);
    puts("RS-GPU ps_1_4: clipped T5, D24, large batch and recovery OK");
    mesh_clipped_colour(false);
    mesh_clipped_colour(true);
    mesh_hidden_colour(false);
    mesh_hidden_colour(true);
    mesh_alpha_batch(false, false);
    mesh_alpha_batch(true, false);
    mesh_alpha_batch(false, true);
    for (unsigned n = 1; n <= 9; n = n == 4 ? 9 : n*2)
        for (unsigned indexed = 1; indexed <= 3; ++indexed)
            for (unsigned i = 0; i < 8; ++i) mesh_blend_order(n, indexed, i & 1, i & 2, i & 4);
    puts("RS-GPU translucent textures: both orders, reused addresses, mixed vertex paths, 1/2/4/9 samples and replay exact");
    puts("RS-GPU indexed alpha: mixed 4x draws, cache fallback and recovery OK");
    // Cached alpha draws can hit the same tint and format pipelines.
    // Count the following format tests independently.
    extern void rs8_metal_clear_formats(void);
    rs8_metal_clear_formats();
    for (unsigned mode = 5; mode <= 6; ++mode) {
        mesh_grid(true, false, 1, mode);
        mesh_grid(false, true, 1, mode);
    }
    for (unsigned mode = 3; mode <= 4; ++mode) {
        mesh_grid(false, false, 1, mode);
        mesh_grid(true, false, 2, mode);
        mesh_grid(true, true, 2, mode);
    }
    for (unsigned mode = 12; mode <= 15; ++mode) {
        mesh_grid(true, false, 2, mode);
        mesh_grid(false, true, 1, mode);
    }
    // This case exercises specialized pipelines too. Keep it after
    // the cold-start and per-grid specialization checks above.
    for (unsigned i = 0; i < 12; ++i) mesh_alpha_perspective(i & 1, i & 2, i >= 4, i < 8, MESH_PS_NONE, 1);
    for (unsigned i = 0; i < 8; ++i) mesh_alpha_perspective(true, i & 1, i & 2, i & 4, MESH_PS_SAMPLE, 1);
    for (unsigned i = 0; i < 4; ++i) mesh_alpha_perspective(true, i & 1, i & 2, false, MESH_PS_KILL, 1);
    for (unsigned i = 0; i < 4; ++i) mesh_alpha_perspective(true, i & 1, i & 2, false, MESH_PS_KILL_NO_Z, 1);
    for (unsigned n = 2; n <= 4; n += 2) {
        mesh_alpha_perspective(false, false, n == 4, true, MESH_PS_NONE, n);
        mesh_alpha_perspective(true, false, n == 2, false, MESH_PS_SAMPLE, n);
        mesh_alpha_perspective(true, false, true, false, MESH_PS_KILL, n);
        mesh_alpha_perspective(true, false, false, false, MESH_PS_KILL_NO_Z, n);
        for (enum ClipProgram s = CLIP_PS14; s <= CLIP_QUAD; ++s)
            mesh_clipped_program(s, false, false, 1, true, n);
        mesh_clipped_program(CLIP_COLOR, false, false, 1, true, n);
        mesh_clipped_program(CLIP_COLOR, false, false, 1, false, n);
    }
    puts("RS-GPU 2x/4x indexed coverage, depth and centre texture coordinates agree with CPU replay");
    puts("RS-GPU perspective alpha, D16 and D24S8: fixed and programmable vertices agree with replay");
    for (unsigned mode = 0; mode < 36; ++mode)
        for (unsigned path = 0; path < 6; ++path)
            bump_mips(mode, path);
    puts("RS-GPU: 55296 fixed-function bump mip samples exact including projected and indexed replay");
    for (unsigned mode = 0; mode < 12; ++mode) {
        mesh_bump_mips(mode, false);
        mesh_bump_mips(mode, true);
    }
    puts("RS-GPU: four- and six-stage bump mips, 24 projected and 1536 indexed samples exact including replay");
    mesh_adjacent_mips();
    for (unsigned i = 0; i < 8; ++i) mesh_program_mips(i & 3, i & 4);
    for (unsigned mode = STEP_AR; mode < STEP_PROGRAMS; ++mode) {
        mesh_dependent_mips(mode, false);
        mesh_dependent_mips(mode, true);
    }
    puts("RS-GPU indexed dependent LOD: 1536 samples exact on Metal and replay");
    for (unsigned n = 1; n <= 4; n *= 2)
        for (unsigned i = 0; i < POLE_PROGRAMS; ++i) {
            mesh_helper_poles(i, false, n);
            mesh_helper_poles(i, true, n);
        }
    puts("RS-GPU ps_1_4 to ps_2_a: 17920 helper-lane samples exact on Metal and replay");
    puts("RS-GPU derivatives at shared edges, repeated UVs and guard-band mips exact on Metal and replay");
    mesh_target_alpha();
    puts("RS-GPU 1179648 ARGB pixels with common and separate blending, Metal indexed/projected, compute and replay exact");
    for (unsigned samples = 1; samples <= 4; samples *= 2)
        for (unsigned mode = 0; mode < 8; ++mode)
            point_depth_grid(samples, mode & 1, mode & 2, mode & 4, false);
    puts("RS-GPU XYZ and XYZRHW point edges and D24, 7340032 samples exact on Metal and replay");
    for (unsigned mode = 0; mode < 4; ++mode)
        point_depth_grid(1, mode & 1, mode & 2, true, true);
    puts("RS-GPU: distant XYZRHW points, 524288 color and D24S8 samples exact on Metal and replay");
    point_texture_grid(true, false, 1, false, 1, true);
    point_texture_grid(false, true, 1, false, 2, true);
    point_texture_grid(true, false, 1, false, 4, true);
    for (unsigned path = 0; path < 6; ++path) point_uv_ties(path);
    puts("RS-GPU: 3072 sprite centre and min/mag boundary samples exact");
    for (unsigned i = 0; i < 8; ++i) point_constant_color(i % 4, i >= 4);
    puts("RS-GPU: 36864 constant point samples, diffuse and secondary exact on Metal, compute, replay and CPU");
    point_grid(false, false, 1, false, 1);
    point_grid(true, false, 16, false, 1);
    point_grid(true, true, 1, false, 1);
    point_grid(false, false, 1, false, 2);
    point_grid(true, false, 1, false, 4);
    point_grid(true, true, 1, false, 4);
    extern unsigned rs8_metal_formats(void);
    assert(rs8_metal_formats() == 15);
    extern bool rs8_metal_tint(const RS8Material *);
    RS8Material tint = {.image={.format=RS8_8888, .levels=2},
                        .style.stage={.color=4, .color1=2, .alpha=4, .alpha1=2,
                                      .u=1, .v=1, .min=2, .mag=2, .mip=2}};
    assert(rs8_metal_tint(&tint));
#define EXCLUDE_TINT(field, value) do { RS8Material other = tint; other.field = value; \
    assert(!rs8_metal_tint(&other)); } while (0)
    EXCLUDE_TINT(program, 1);
    EXCLUDE_TINT(image.format, RS8_X8888);
    EXCLUDE_TINT(image.levels, 0);
    EXCLUDE_TINT(next.image.format, RS8_COLOR_ONLY);
    EXCLUDE_TINT(third.image.levels, 1);
    EXCLUDE_TINT(style.stage.u, 3);
    EXCLUDE_TINT(style.stage.v, 3);
    EXCLUDE_TINT(style.stage.min, 1);
    EXCLUDE_TINT(style.stage.mag, 1);
    EXCLUDE_TINT(style.stage.mip, 3);
    EXCLUDE_TINT(style.stage.color, 2);
    EXCLUDE_TINT(style.stage.color1, 18);
    EXCLUDE_TINT(style.stage.color2, 32);
    EXCLUDE_TINT(style.stage.alpha, 3);
    EXCLUDE_TINT(style.stage.alpha1, 3);
    EXCLUDE_TINT(style.stage.alpha2, 2);
#undef EXCLUDE_TINT
    for (unsigned mode = 16; mode <= 21; ++mode) {
        mesh_grid(true, false, 1, mode);
        mesh_grid(false, true, 1, mode);
    }
    point_grid(true, false, 1, true, 1);
    point_grid(true, true, 1, true, 1);
    assert(rs8_metal_formats() == 127);
    rs8_metal_alpha_disable(true);
    rs8_metal_clear_formats();
    for (unsigned mode = 16; mode <= 21; ++mode) mesh_grid(true, false, 1, mode);
    rs8_metal_alpha_disable(false);
    assert(rs8_metal_formats() == (32 | 64));
    extern unsigned rs8_metal_direct(bool);
    assert(rs8_metal_direct(false) > 0);
    mesh_grid(true, false, 2, 22);
    assert(rs8_metal_direct(true) > 0);
    mesh_grid(false, true, 1, 22);
    geometry_test(0, 0, false, true, FORMATS);
    geometry_test(0, 1, false, true, FORMATS);
    geometry_test(0, 1, true, true, FORMATS);
    extern unsigned rs8_metal_projected_formats(void);
    assert(rs8_metal_projected_formats() == 15);
    // This VS/PS combination also exercises a specialized pipeline.
    // Run it after the cold-cache checks above.
    rs8_configure_raster("legacy", NULL, NULL, NULL);
    for (unsigned mask = 0; mask < 8; ++mask)
        mesh_band_edges(mask & 1, mask & 2, mask & 4, true, BAND_SHADER);
    puts("RS-GPU legacy viewport with VS and PS, 491520 pixels exact on Metal and replay");
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    line_long_strip();
    for (unsigned path=0; path<3; ++path) line_texture_grid(path);
    puts("RS-GPU smooth lines: 64 textured stripes, alpha test, affine and projected mip levels OK");
    for (unsigned path=0; path<3; ++path) for (unsigned samples=1; samples<=4; samples*=2) {
        polygon_grid(samples, path, false, false, false);
        polygon_grid(samples, path, true, false, false);
        polygon_grid(samples, path, false, true, false);
    }
    puts("RS-GPU polygon fill: 1728 triangles, 2x/4x, slope bias and both stencil faces exact on Metal, compute and replay");
    for (unsigned path=0; path<=2; path+=2) for (unsigned samples=1; samples<=4; samples*=2)
        polygon_grid(samples, path, false, false, true);
    puts("RS-GPU split wireframe: 1089 triangles, R32F, occlusion counts and 2x/4x exact on Metal and replay");
    for (unsigned f = 0; f < 4; ++f) for (unsigned path = 0; path < 3; ++path) {
        line_grid_alpha(f, false, path, 1, false);
        line_grid_alpha(f, true, path, 1, false);
        line_grid_alpha(f, false, path, 1, true);
        line_grid_alpha(f, true, path, 1, true);
    }
    for (unsigned path = 0; path < 3; ++path) {
        line_grid_alpha(1, true, path, 2, false);
        line_grid_alpha(3, false, path, 4, false);
        line_grid_alpha(1, true, path, 2, true);
        line_grid_alpha(3, false, path, 4, true);
    }
    puts("RS-GPU 5070 aliased + 5070 AA requests, octants, quarter pixels, LASTPIXEL, 2x/4x exact on Metal, compute and replay");
    rs8_metal_close();
    rs_v2_metal_close();
    rs8_metal_measure(NULL);
    assert(timing.commands && timing.encoding && timing.waiting);
    assert(timing.measured <= timing.commands && (!timing.gpu || timing.measured));
    printf("RS-GPU Metal clock: %llu/%llu timed, %.3f ms encoding, %.3f ms host wait, %.3f ms GPU\n",
           timing.measured, timing.commands, timing.encoding*1.e-6, timing.waiting*1.e-6, timing.gpu*1.e-6);
    printf("RS-GPU hardware triangles: %u batches\n", rendered);
    assert(rendered >= 4);
    return 0;
}
