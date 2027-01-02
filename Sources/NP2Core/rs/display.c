// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Mac port adapter for NPDISP's Windows 2000 protocol.
#include "rs_guest.h"
#include "rs_display.h"
#include "nd2_rect.h"
#include "rs_mp.h"
#include "runtime.h"
#include "workers.h"
#include "rs_voodoo2.h"
#include "mix.h"
#include "bits.h"
#include <pccore.h>
#include <sound/sound.h>
#include <statsave.h>
#include <stdlib.h>
#include <time.h>

uint8_t rs_nd2_requested;
ND2 rs_nd2;

_Static_assert((unsigned)MIX_PAGE == ND2_PAGE && (unsigned)MIX_LIMIT <= ND2_PAGE, "RS-Mix window");
static RSMix mixer;
static uint64_t playing;
static bool programmed;

static const uint8_t *mix_page(void *unused, uint32_t physical)
{
    (void)unused;
    // DMA uses physical RAM, never the calling process's page tables.
    if (CPU_ADRSMASK != UINT32_MAX) return NULL;
    return rs_guest_ram(physical);
}

static void SOUNDCALL mix_stream(void *unused, SINT32 *pcm, UINT frames)
{
    (void)unused;
    if (playing && rs_nd2.pixels)
        rs_mix_render(&mixer, playing, pcm, frames, soundcfg.rate, mix_page, NULL);
}

void rs_mix_bind(void)
{
    // The sound manager's once-per-stream guard also covers state loads.
    if (rs_nd2.pixels) sound_streamregist(NULL, mix_stream);
}

static uint32_t mix_port(unsigned off, bool write, uint32_t value)
{
    if (!write && off == MIX_ID) return MIX_SIGNATURE;
    // Finish the old samples before changing rate, gain or buffer, and
    // advance the cursor to the current emulated clock before polling.
    bool voice = off >= MIX_VOICES && off < MIX_LIMIT;
    bool start = voice && off % MIX_STRIDE == MIX_CTRL && write && value == MIX_RUN;
    bool poll = voice && off % MIX_STRIDE == MIX_PLAYHEAD;
    if (start || (playing && (write || poll))) sound_sync();
    if (!write) return rs_mix_read(&mixer, off);
    if (rs_mix_write(&mixer, &playing, off, value)) programmed = true;
    return 0;
}

// Profiling time of the RS command stream, in nanoseconds of host
// uptime. This clock never drives scanout, interrupts or guest timers.
static uint64_t gpu_clock(void)
{
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

static uint64_t display_clock(uint32_t *hz, unsigned wait_ns)
{
    *hz = pccore.realclock;
    uint64_t ticks = rs_mp_device_ticks();
    // Only a blocking poll may idle this CPU, bounded by its current
    // budget. Other CPUs, IRQs and timers still run normally.
    if (wait_ns && CPU_REMCLOCK > 0) {
        int32_t delay = (int32_t)((uint64_t)*hz * wait_ns / 1000000000);
        CPU_REMCLOCK -= delay < CPU_REMCLOCK ? delay : CPU_REMCLOCK;
    }
    return ticks;
}

// Parallel guest blocks cannot execute MMIO. This callback runs on
// the serial emulator thread, outside any speculative CPU group.
static bool upload_jobs(unsigned count, void *context, void (*run)(void *, size_t))
{
    return (rs_runtime.mode == RS_AUTO || rs_runtime.mode == RS_TURBO) && rs_workers(count, context, run);
}

void rs_nd2_reset(void)
{
    nd2_destroy(&rs_nd2);
    rs_mix_reset(&mixer);
    programmed = false;
    playing = 0;
    if (!rs_nd2_requested || np2cfg.usegd5430) return;
    if (nd2_create(&rs_nd2, guest_page, NULL)) {
        rs_nd2.read_pages = guest_read_pages;
        rs_nd2.upload_jobs = upload_jobs;
        rs_nd2.extension = rs_v2_transfer;
        rs_nd2.audio = mix_port;
        rs_nd2.display_clock = display_clock;
        rs_nd2.sync_status = rs_runtime.deterministic;
        if (!rs_runtime.deterministic) {
            rs_nd2.gpu_clock = gpu_clock;
            rs_nd2.gpu_epoch = gpu_clock();
        }
        const char *value = getenv("NP2A_RS_NPDISP_BLIT");
        rs_nd2.accelerate = !value || strcmp(value, "0") != 0;
        value = getenv("NP2A_RS_NPDISP_DDB");
        bool vram = value && !strcmp(value, "vram");
        rs_nd2.ddb = vram || (value && !strcmp(value, "1"));
        value = getenv("NP2A_RS_NPDISP_SUBMIT");
        rs_nd2.submit = value && !strcmp(value, "1");
        value = getenv("NP2A_RS_NPDISP_SHAPES");
        rs_nd2.shapes = value && !strcmp(value, "1");
        // A PCI Voodoo2 can place its BAR inside the larger aperture.
        // Leave the old mapping intact in that configuration.
        if (vram && !rs_v2_requested) nd2_expand_vram(&rs_nd2);
        value = getenv("NP2A_RS_NPDISP_MOVSD");
        if (value && !strcmp(value, "0")) rs_nd2.movsd = false;
        value = getenv("NP2A_RS_NPDISP_REGIONS");
        rs_nd2.regions = !value || strcmp(value, "0") != 0;
        value = getenv("NP2A_RS_NPDISP_TEXT");
        rs_nd2.text = !value || strcmp(value, "0") != 0;
        value = getenv("NP2A_RS_NPDISP_EFFECTS");
        rs_nd2.effects = !value || strcmp(value, "0") != 0;
        value = getenv("NP2A_RS_NPDISP_SCALE");
        rs_nd2.scale = !value || strcmp(value, "0") != 0;
        value = getenv("NP2A_RS_NPDISP_POINTER");
        if (value && !strcmp(value, "0")) rs_nd2.pointer = false;
    }
}

// Store the used prefix of VRAM plus optional GPU and mixer data. A
// paged mode adds its visible base, a non-identity ramp and a pending
// swap if present. A pointer on a paged mode has an explicit length.
// Guest addresses, cached composites and scratch surfaces stay out of
// the file. The original 32-bit record is unchanged.
typedef struct {
    ND2State state;
    uint32_t size;
} Header;

_Static_assert(sizeof(ND2Swap) == 8, "review pending scanout record");

static uint32_t update_crc(uint32_t value, const void *data, unsigned size)
{
    const uint8_t *p = data;
    for (; size >= 4; size -= 4, p += 4) {
        uint32_t word;
        memcpy(&word, p, 4);
        value = rs_crc32c(value, word, 4);
    }
    while (size--) value = rs_crc32c(value, *p++, 1);
    return value;
}

// The upper bit is outside the VRAM range. Only an initialized
// integrated 3D target adds private planes to the NPDISP record.
#define GPU_IMAGE 0x80000000u
#define MIX_IMAGE 0x40000000u
#define LFB_IMAGE 0x20000000u
#define GPU_AA2_IMAGE 0x08000000u
#define GPU_AA4_IMAGE 0x10000000u

// The size word already uses all high bits. Tag the on-disk mode,
// leaving the old layout byte-identical for the 64 MiB device. Older
// readers reject this out-of-range mode before touching display RAM.
#define VRAM_MODE 0x80000000u
// The guest may save between an aligned submit and the status read.
// The flag also identifies the location of the RS-Mix global registers.
#define SUBMIT_MODE 0x40000000u
#define SUBMIT_RESULT 0x30000000u
#define FILTER_MODE 0x08000000u
// Tag the length of the trailing cursor only for the new combinations.
// Older readers reject the tagged mode before writing any guest RAM.
#define POINTER_MODE 0x04000000u
// Only a context which requested the vertical retrace history needs
// this record. Other guest disks keep the previous layout.
#define HISTORY_MODE 0x02000000u
_Static_assert(sizeof(ND2History) == 8, "review swap history record");
#define STIPPLE_MODE 0x00800000u
_Static_assert(sizeof(ND2Stipple) == 8, "review Glide stipple record");
#define STATS_MODE 0x01000000u
// Only a bound single-sample image taller than 768 changes the plane
// offsets. Other states, including AA, keep the original image lengths.
#define GPU_TALL_MODE 0x00400000u
// The page width, pitches and depth plane stay 16-bit. Only the color
// word layout changes. Old readers reject the unknown mode bit.
#define ARGB1555_MODE 0x00200000u
// Both sample bits are invalid on older images. Require a matching
// mode bit as well so a damaged two- or four-sample image stays invalid.
#define GPU_AA9_MODE 0x00100000u
// The backing pages of an unbound 9x target outlive the active pass.
#define GPU_BANKS_MODE 0x00080000u
// A Glide RGB565 flip chain can also store samples for the primary.
// The private pages may remain after returning to a different mode.
#define GPU_PRIMARY_BANKS_MODE 0x00040000u
// Additional H5 samples can cover a subset of the original pair.
// They may outlive a flip or a switch to a different sample count.
#define GPU_QUAD_BANKS_MODE 0x00020000u
// The 2048-pixel stride uses 32 MiB. Never combine it with the earlier
// 1024-square layout tag or with an active multisample plane.
#define GPU_LARGE_MODE 0x00010000u
// An active eight-plane GPU image and retained samples 4..7 are
// independent. Either may outlive a display-mode change.
#define GPU_AA8_MODE 0x00008000u
#define GPU_EIGHT_BANKS_MODE 0x00004000u
// Active 565 samples use the narrow colour and depth planes even on
// XRGB. Keep ordinary images byte-identical, including native 16 bpp.
#define GPU_AA565_MODE 0x00002000u
// Optional packed video plane after the paged records, before the
// pointer. An inactive plane adds no bytes or mode bits.
#define DD_OVERLAY_MODE 0x00001000u
#define DISPLAY_MODE_FLAGS (VRAM_MODE | SUBMIT_MODE | SUBMIT_RESULT | FILTER_MODE | POINTER_MODE | HISTORY_MODE | \
                            STATS_MODE | STIPPLE_MODE | GPU_TALL_MODE | GPU_LARGE_MODE | ARGB1555_MODE | \
                            GPU_AA9_MODE | GPU_BANKS_MODE | GPU_PRIMARY_BANKS_MODE | GPU_QUAD_BANKS_MODE | \
                            GPU_AA8_MODE | GPU_EIGHT_BANKS_MODE | GPU_AA565_MODE | DD_OVERLAY_MODE)
_Static_assert(sizeof(ND2PixelStats) == 20, "review pixel statistics record");

// The extended NPDISP aperture and the private 9x banks each have
// their own dirty map. Preserve the original VRAM layout byte for byte.
static bool any_banks9(const uint64_t *bits)
{
    for (unsigned i = 0; i < ND2_BANK_WORDS; ++i)
        if (bits[i]) return true;
    return false;
}

static bool valid_extra_pages(const uint64_t *pair, const uint64_t *quad)
{
    if (!any_banks9(quad) || !nd2_primary_banks_valid(quad, (quad[0] & 1) != 0)) return false;
    for (unsigned i = 0; i < ND2_BANK_WORDS; ++i)
        if (quad[i] & ~pair[i]) return false;
    return true;
}

static bool save_pages(STFLAGH file, uint32_t *sum, const uint64_t *bits, unsigned words,
                       const uint8_t *data, unsigned copies)
{
    if (statflag_write(file, bits, words * sizeof *bits)) return false;
    *sum = update_crc(*sum, bits, words * sizeof *bits);
    for (unsigned i = 0; i < words * 64; ++i) {
        if (!(bits[i / 64] & (UINT64_C(1) << (i % 64)))) continue;
        for (unsigned k = 0; k < copies; ++k) {
            const uint8_t *page = data + k * ND2_SIZE + i * ND2_PAGE;
            if (statflag_write(file, page, ND2_PAGE)) return false;
            *sum = update_crc(*sum, page, ND2_PAGE);
        }
    }
    return true;
}

static bool load_map(STFLAGH file, uint32_t *sum, unsigned *bytes, uint64_t *map, unsigned words)
{
    unsigned size = words * sizeof *map;
    if (*bytes < size || statflag_read(file, map, size)) return false;
    *bytes -= size;
    *sum = update_crc(*sum, map, size);
    return true;
}

static bool load_pages(STFLAGH file, uint32_t *sum, unsigned *bytes, bool restore,
                       uint64_t *bits, unsigned words, uint8_t *data, unsigned copies,
                       const uint64_t *map)
{
    // Validation does not allocate storage or clear the current image.
    uint8_t scratch[ND2_PAGE];
    for (unsigned i = 0; i < words * 64; ++i) {
        uint64_t bit = UINT64_C(1) << (i % 64);
        if (!((map[i / 64] | (restore ? bits[i / 64] : 0)) & bit)) continue;
        for (unsigned k = 0; k < copies; ++k) {
            uint8_t *page = restore ? data + k * ND2_SIZE + i * ND2_PAGE : scratch;
            if (map[i / 64] & bit) {
                if (*bytes < ND2_PAGE || statflag_read(file, page, ND2_PAGE)) return false;
                *bytes -= ND2_PAGE;
                *sum = update_crc(*sum, page, ND2_PAGE);
            } else if (restore) memset(page, 0, ND2_PAGE);
        }
    }
    if (restore) memcpy(bits, map, words * sizeof *bits);
    return true;
}

static void clear_banks9(ND2Banks9 *banks)
{
    for (unsigned i = 0; i < ND2_BANK_WORDS * 64; ++i) {
        if (!(banks->bits[i / 64] & (UINT64_C(1) << (i % 64)))) continue;
        for (unsigned k = 0; k < 2; ++k)
            memset(banks->data[k] + i * ND2_PAGE, 0, ND2_PAGE);
    }
    memset(banks->bits, 0, sizeof banks->bits);
}

bool rs_nd2_save(STFLAGH file)
{
    nd2_sync(&rs_nd2); // a deferred transfer can extend written
    Header header = {rs_nd2.state, rs_nd2.written};
    if (!rs_nd2.pixels || !nd2_valid(&header.state) || header.size > ND2_SIZE) return false;
    if (rs_nd2.swap.request &&
        (!rs_nd2.gpu || !rs_nd2.display_clock ||
         !nd2_swap_valid(&header.state, rs_nd2.scan_base, rs_nd2.swap))) return false;
    unsigned samples = rs_nd2.gpu_samples;
    ND2Layout layout = rs_nd2.gpu_layout;
    if (layout && (!rs_nd2.gpu_used || samples || !nd2_layout_supported(&rs_nd2, layout))) return false;
    if (samples && (!rs_nd2.gpu_used || samples > rs_nd2.gpu_capacity ||
                    (samples != 2 && samples != 4 && samples != 8 && samples != 9))) return false;
    if (rs_nd2.gpu_used) {
        if (!rs_nd2.gpu || !rs_nd2.gpu_finish) return false;
        rs_nd2.gpu_finish();
        header.size |= GPU_IMAGE;
        if (samples >= 8) header.size |= GPU_AA2_IMAGE | GPU_AA4_IMAGE;
        else if (samples) header.size |= samples == 2 ? GPU_AA2_IMAGE : GPU_AA4_IMAGE;
    }
    if (programmed) {
        if (!rs_mix_valid(&mixer)) return false;
        header.size |= MIX_IMAGE;
    }
    if (rs_nd2.lfb.window) {
        if (!rs_nd2.gpu || rs_nd2.swap.request ||
            !nd2_lfb_active_valid(&rs_nd2, &header.state, rs_nd2.scan_base, rs_nd2.argb1555, &rs_nd2.lfb)) return false;
        header.size |= LFB_IMAGE;
    }
    if (rs_nd2.overlay.format) {
        if (!rs_nd2.gpu || !rs_nd2.accelerate || rs_nd2.argb1555 || rs_nd2.lfb.window ||
            !nd2_overlay_valid(&header.state, rs_nd2.scan_base, &rs_nd2.overlay) ||
            (rs_nd2.swap.request && !nd2_overlay_valid(&header.state, rs_nd2.swap.target, &rs_nd2.overlay)))
            return false;
        header.state.mode |= DD_OVERLAY_MODE;
    }
    if (layout == ND2_GPU_TALL) header.state.mode |= GPU_TALL_MODE;
    if (layout == ND2_GPU_LARGE) header.state.mode |= GPU_LARGE_MODE;
    if (rs_nd2.gpu_aa565) {
        if (!samples || samples == 8) return false;
        header.state.mode |= GPU_AA565_MODE;
    }
    if (samples == 9) header.state.mode |= GPU_AA9_MODE;
    if (samples == 8) header.state.mode |= GPU_AA8_MODE;
    if (rs_nd2.recording_swaps) {
        if (!rs_nd2.gpu || !rs_nd2.display_clock || !nd2_paged(header.state.active)) return false;
        header.state.mode |= HISTORY_MODE;
    }
    if (rs_nd2.counting_pixels) {
        if (!rs_nd2.gpu || !nd2_paged(header.state.active) || !nd2_stats_valid(rs_nd2.stats)) return false;
        header.state.mode |= STATS_MODE;
    }
    if (rs_nd2.stipple.mode) {
        if (!rs_nd2.counting_pixels || !nd2_stipple_valid(rs_nd2.stipple.mode)) return false;
        header.state.mode |= STIPPLE_MODE;
    }
    if (rs_nd2.smooth || rs_nd2.argb1555) {
        if (!rs_nd2.gpu || header.state.active != ND2_RGB565) return false;
        if (rs_nd2.smooth) header.state.mode |= FILTER_MODE;
        if (rs_nd2.argb1555) header.state.mode |= ARGB1555_MODE;
    }
    uint32_t pointer_bytes = 0;
    if (rs_nd2.shape && nd2_paged(header.state.active)) {
        if (!rs_nd2.gpu || !rs_nd2.pointer) return false;
        pointer_bytes = nd2_pointer_size(&rs_nd2.cursor);
        if (!pointer_bytes) return false;
        pointer_bytes += sizeof(ND2Pointer);
        header.state.mode |= POINTER_MODE;
    }
    if (rs_nd2.vram) header.state.mode |= VRAM_MODE;
    ND2Banks9 *banks = rs_nd2.banks9;
    bool banked = banks && any_banks9(banks->bits);
    if (banked) {
        bool primary = (banks->bits[0] & 1) != 0;
        if (!nd2_primary_banks_valid(banks->bits, primary)) return false;
        header.state.mode |= GPU_BANKS_MODE | (primary ? GPU_PRIMARY_BANKS_MODE : 0);
    }
    ND2Banks9 *quad = rs_nd2.banks4;
    bool extra_pair = quad && any_banks9(quad->bits);
    if (extra_pair) {
        if (!banked || !valid_extra_pages(banks->bits, quad->bits)) return false;
        header.state.mode |= GPU_QUAD_BANKS_MODE;
    }
    ND2Banks8 *eight = rs_nd2.banks8;
    bool extra_four = eight && any_banks9(eight->bits);
    if (extra_four) {
        if (!extra_pair || !valid_extra_pages(quad->bits, eight->bits)) return false;
        header.state.mode |= GPU_EIGHT_BANKS_MODE;
    }
    if (rs_nd2.submit) {
        if (rs_nd2.submit_status > ND2_UNSUPPORTED) return false;
        header.state.mode |= SUBMIT_MODE | (uint32_t)rs_nd2.submit_status << 28;
    }
    uint32_t crc = update_crc(UINT32_MAX, &header, sizeof(header));
    crc = update_crc(crc, rs_nd2.pixels, rs_nd2.written);
    if (statflag_write(file, &header, sizeof(header)) ||
        (rs_nd2.written && statflag_write(file, rs_nd2.pixels, rs_nd2.written))) return false;
    if (rs_nd2.gpu_used) {
        unsigned bytes = samples ? samples * ND2_GPU_BYTES : 8 * nd2_plane_words(layout);
        if (statflag_write(file, rs_nd2.gpu, bytes)) return false;
        crc = update_crc(crc, rs_nd2.gpu, bytes);
    }
    if (programmed) {
        if (statflag_write(file, &mixer, sizeof mixer)) return false;
        crc = update_crc(crc, &mixer, sizeof mixer);
    }
    header.state.mode &= ~DISPLAY_MODE_FLAGS;
    if (rs_nd2.vram && !save_pages(file, &crc, rs_nd2.vram->bits, ND2_EXTRA_PAGES / 64,
                                   (const uint8_t *)rs_nd2.pixels + ND2_SIZE, 1)) return false;
    if (banked && !save_pages(file, &crc, banks->bits, ND2_BANK_WORDS,
                              (const uint8_t *)banks->data, 2)) return false;
    if (extra_pair && !save_pages(file, &crc, quad->bits, ND2_BANK_WORDS,
                                  (const uint8_t *)quad->data, 2)) return false;
    if (extra_four && !save_pages(file, &crc, eight->bits, ND2_BANK_WORDS,
                                  (const uint8_t *)eight->data, 4)) return false;
    if (nd2_paged(header.state.active)) {
        if (pointer_bytes) {
            if (statflag_write(file, &pointer_bytes, sizeof pointer_bytes)) return false;
            crc = update_crc(crc, &pointer_bytes, sizeof pointer_bytes);
        }
        uint32_t base = rs_nd2.scan_base;
        if (!rs_nd2.output || !nd2_scan_valid(&header.state, base) ||
            statflag_write(file, &base, sizeof(base))) return false;
        crc = update_crc(crc, &base, sizeof(base));
        if (rs_nd2.recording_swaps) {
            if (statflag_write(file, &rs_nd2.history, sizeof(ND2History))) return false;
            crc = update_crc(crc, &rs_nd2.history, sizeof(ND2History));
        }
        if (rs_nd2.counting_pixels) {
            if (statflag_write(file, &rs_nd2.stats, sizeof(ND2PixelStats))) return false;
            crc = update_crc(crc, &rs_nd2.stats, sizeof(ND2PixelStats));
        }
        if (rs_nd2.stipple.mode) {
            if (statflag_write(file, &rs_nd2.stipple, sizeof(ND2Stipple))) return false;
            crc = update_crc(crc, &rs_nd2.stipple, sizeof(ND2Stipple));
        }
        // Keep the original paged record byte-for-byte for identity.
        if (rs_nd2.ramp) {
            if (statflag_write(file, rs_nd2.ramp, sizeof(ND2Ramp))) return false;
            crc = update_crc(crc, rs_nd2.ramp, sizeof(ND2Ramp));
        }
        // Only a still-visible old page needs the additional record.
        // Never serialize a GPU fence, a callback or a host timestamp.
        if (rs_nd2.swap.request) {
            if (statflag_write(file, &rs_nd2.swap, sizeof(ND2Swap))) return false;
            crc = update_crc(crc, &rs_nd2.swap, sizeof(ND2Swap));
        }
        if (rs_nd2.lfb.window) {
            if (statflag_write(file, &rs_nd2.lfb, sizeof(ND2Lfb))) return false;
            crc = update_crc(crc, &rs_nd2.lfb, sizeof(ND2Lfb));
        }
        if (rs_nd2.overlay.format) {
            if (statflag_write(file, &rs_nd2.overlay, sizeof(ND2Overlay))) return false;
            crc = update_crc(crc, &rs_nd2.overlay, sizeof(ND2Overlay));
        }
    }
    if (rs_nd2.shape) {
        unsigned bytes = nd2_pointer_size(&rs_nd2.cursor);
        if (!bytes || statflag_write(file, &rs_nd2.cursor, sizeof(ND2Pointer)) ||
            statflag_write(file, rs_nd2.shape, bytes)) return false;
        crc = update_crc(crc, &rs_nd2.cursor, sizeof(ND2Pointer));
        crc = update_crc(crc, rs_nd2.shape, bytes);
    }
    crc = ~crc;
    return !statflag_write(file, &crc, sizeof(crc));
}

bool rs_nd2_load(STFLAGH file, unsigned size, bool restore)
{
    Header header;
    uint32_t crc;
    if (!rs_nd2.pixels || statflag_read(file, &header, sizeof(header))) return false;
    uint32_t sum = update_crc(UINT32_MAX, &header, sizeof(header));
    bool tall = !!(header.state.mode & GPU_TALL_MODE);
    bool large = !!(header.state.mode & GPU_LARGE_MODE);
    if (tall && large) return false;
    ND2Layout layout = large ? ND2_GPU_LARGE : tall ? ND2_GPU_TALL : ND2_GPU_STANDARD;
    bool nine = !!(header.state.mode & GPU_AA9_MODE);
    bool eight = !!(header.state.mode & GPU_AA8_MODE);
    bool video = !!(header.state.mode & DD_OVERLAY_MODE);
    bool aa565 = !!(header.state.mode & GPU_AA565_MODE);
    if ((nine || aa565) && eight) return false;
    bool banked = !!(header.state.mode & GPU_BANKS_MODE);
    bool primary = !!(header.state.mode & GPU_PRIMARY_BANKS_MODE);
    bool extra_pair = !!(header.state.mode & GPU_QUAD_BANKS_MODE);
    bool extra_four = !!(header.state.mode & GPU_EIGHT_BANKS_MODE);
    if ((primary || extra_pair) && !banked) return false;
    if (extra_four && !extra_pair) return false;
    ND2Banks9 *banks = rs_nd2.banks9;
    if ((nine || eight || banked) && (!banks || !rs_nd2.gpu || rs_nd2.gpu_capacity < 9)) return false;
    bool paged_pointer = !!(header.state.mode & POINTER_MODE);
    if (paged_pointer && (!nd2_paged(header.state.active) || !rs_nd2.gpu || !rs_nd2.pointer)) return false;
    bool recording = !!(header.state.mode & HISTORY_MODE);
    if (recording && (!rs_nd2.gpu || !rs_nd2.display_clock || !nd2_paged(header.state.active))) return false;
    bool counting = !!(header.state.mode & STATS_MODE);
    if (counting && (!rs_nd2.gpu || !nd2_paged(header.state.active))) return false;
    bool stippled = !!(header.state.mode & STIPPLE_MODE);
    if (stippled && !counting) return false;
    bool smooth = !!(header.state.mode & FILTER_MODE);
    bool argb1555 = !!(header.state.mode & ARGB1555_MODE);
    if ((smooth || argb1555) && (!rs_nd2.gpu || header.state.active != ND2_RGB565)) return false;
    bool expanded = !!(header.state.mode & VRAM_MODE);
    if (expanded != !!rs_nd2.vram) return false;
    if (!!(header.state.mode & SUBMIT_MODE) != rs_nd2.submit) return false;
    unsigned result = (header.state.mode & SUBMIT_RESULT) >> 28;
    if (result && !rs_nd2.submit) return false;
    header.state.mode &= ~DISPLAY_MODE_FLAGS;
    bool gpu = !!(header.size & GPU_IMAGE);
    bool audio = !!(header.size & MIX_IMAGE);
    bool linear = !!(header.size & LFB_IMAGE);
    unsigned aa = header.size & (GPU_AA2_IMAGE | GPU_AA4_IMAGE);
    if ((nine || eight) != (aa == (GPU_AA2_IMAGE | GPU_AA4_IMAGE))) return false;
    unsigned samples = nine ? 9 : eight ? 8 : aa == GPU_AA2_IMAGE ? 2 : aa == GPU_AA4_IMAGE ? 4 : 0;
    if (layout && (!gpu || aa || !nd2_layout_supported(&rs_nd2, layout))) return false;
    if (aa565 && !aa) return false;
    if (aa && (!gpu || !samples || samples > rs_nd2.gpu_capacity)) return false;
    header.size &= ~(GPU_IMAGE | MIX_IMAGE | LFB_IMAGE | aa);
    unsigned bytes_gpu = !gpu ? 0 : samples ? samples * ND2_GPU_BYTES : 8 * nd2_plane_words(layout);
    unsigned bytes_audio = audio ? sizeof mixer : 0;
    if ((gpu && !rs_nd2.gpu) || header.size > ND2_SIZE ||
        size < sizeof(header) + header.size + bytes_gpu + bytes_audio + sizeof(crc) ||
        !nd2_valid(&header.state)) return false;
    // Even a failed restore may have overwritten part of the heap.
    if (restore) {
        if (rs_nd2.gpu_finish) rs_nd2.gpu_finish();
        rs_nd2.texture_epoch = 0;
    }
    unsigned extra = size - sizeof(header) - header.size - bytes_gpu - bytes_audio - sizeof(crc);
    uint8_t buf[16384];
    for (unsigned i = 0; i < header.size; ) {
        unsigned n = header.size - i;
        if (n > sizeof(buf)) n = sizeof(buf);
        uint8_t *out = restore ? (uint8_t *)rs_nd2.pixels + i : buf;
        if (statflag_read(file, out, n)) return false;
        sum = update_crc(sum, out, n);
        i += n;
    }
    for (unsigned i = 0; i < bytes_gpu; ) {
        unsigned n = bytes_gpu - i;
        if (n > sizeof(buf)) n = sizeof(buf);
        uint8_t *out = restore ? (uint8_t *)rs_nd2.gpu + i : buf;
        if (statflag_read(file, out, n)) return false;
        sum = update_crc(sum, out, n);
        i += n;
    }
    RSMix saved;
    if (audio) {
        if (statflag_read(file, &saved, sizeof saved) || !rs_mix_valid(&saved)) return false;
        sum = update_crc(sum, &saved, sizeof saved);
    }
    uint64_t map[ND2_EXTRA_PAGES / 64];
    _Static_assert(ND2_EXTRA_PAGES / 64 >= ND2_BANK_WORDS, "page map capacity");
    if (expanded && (!load_map(file, &sum, &extra, map, ND2_EXTRA_PAGES / 64) ||
        !load_pages(file, &sum, &extra, restore, rs_nd2.vram->bits, ND2_EXTRA_PAGES / 64,
                    (uint8_t *)rs_nd2.pixels + ND2_SIZE, 1, map))) return false;
    if (banked && (!load_map(file, &sum, &extra, map, ND2_BANK_WORDS) ||
        !any_banks9(map) || !nd2_primary_banks_valid(map, primary) ||
        !load_pages(file, &sum, &extra, restore, banks->bits, ND2_BANK_WORDS,
                    (uint8_t *)banks->data, 2, map))) return false;
    if (extra_pair) {
        uint64_t second[ND2_BANK_WORDS];
        if (!load_map(file, &sum, &extra, second, ND2_BANK_WORDS) ||
            !valid_extra_pages(map, second) || (restore && !nd2_reserve_samples4(&rs_nd2))) return false;
        ND2Banks9 *quad = rs_nd2.banks4;
        if (!load_pages(file, &sum, &extra, restore, quad ? quad->bits : NULL, ND2_BANK_WORDS,
                        quad ? (uint8_t *)quad->data : NULL, 2, second)) return false;
        if (extra_four) {
            // The earlier pair's page map is no longer needed.
            if (!load_map(file, &sum, &extra, map, ND2_BANK_WORDS) ||
                !valid_extra_pages(second, map) || (restore && !nd2_reserve_samples8(&rs_nd2))) return false;
            ND2Banks8 *upper = rs_nd2.banks8;
            if (!load_pages(file, &sum, &extra, restore, upper ? upper->bits : NULL, ND2_BANK_WORDS,
                            upper ? (uint8_t *)upper->data : NULL, 4, map)) return false;
        }
    }
    uint32_t pointer_bytes = 0;
    if (paged_pointer) {
        if (extra < sizeof pointer_bytes || statflag_read(file, &pointer_bytes, sizeof pointer_bytes) ||
            pointer_bytes <= sizeof(ND2Pointer) || pointer_bytes > extra - sizeof pointer_bytes) return false;
        extra -= sizeof pointer_bytes + pointer_bytes;
        sum = update_crc(sum, &pointer_bytes, sizeof pointer_bytes);
    }
    ND2Pointer cursor = {0};
    uint8_t *shape = NULL;
    uint32_t base = 0;
    ND2Swap swap = {0};
    ND2Stipple stipple = {0};
    if (stippled) {
        if (extra < sizeof stipple) return false;
        extra -= sizeof stipple;
    }
    ND2PixelStats stats = {0};
    if (counting) {
        if (extra < sizeof stats) return false;
        extra -= sizeof stats;
    }
    ND2History history = {0};
    if (recording) {
        if (extra < sizeof history) return false;
        extra -= sizeof history;
    }
    ND2Overlay overlay = {0};
    if (video) {
        if (linear || argb1555 || !nd2_paged(header.state.active) || !rs_nd2.gpu ||
            !rs_nd2.accelerate || extra < sizeof overlay) return false;
        extra -= sizeof overlay;
    }
    ND2Lfb lfb = {0};
    if (linear) {
        if (!nd2_paged(header.state.active) || !rs_nd2.gpu || extra < sizeof lfb) return false;
        extra -= sizeof lfb;
    }
    ND2Ramp ramp;
    bool has_ramp = false;
    if (nd2_paged(header.state.active)) {
        bool queued = extra == sizeof(base) + sizeof(swap) ||
                      extra == sizeof(base) + sizeof(ramp) + sizeof(swap);
        if (queued) extra -= sizeof(swap);
        has_ramp = extra == sizeof(base) + sizeof(ramp);
        if (!rs_nd2.output || (!has_ramp && extra != sizeof(base)) || statflag_read(file, &base, sizeof(base)) ||
            !nd2_scan_valid(&header.state, base)) return false;
        sum = update_crc(sum, &base, sizeof(base));
        if (recording) {
            if (statflag_read(file, &history, sizeof history)) return false;
            sum = update_crc(sum, &history, sizeof history);
        }
        if (counting) {
            if (statflag_read(file, &stats, sizeof stats) || !nd2_stats_valid(stats)) return false;
            sum = update_crc(sum, &stats, sizeof stats);
        }
        if (stippled) {
            if (statflag_read(file, &stipple, sizeof stipple) || !nd2_stipple_valid(stipple.mode)) return false;
            sum = update_crc(sum, &stipple, sizeof stipple);
        }
        if (has_ramp) {
            if (!rs_nd2.gpu || statflag_read(file, &ramp, sizeof(ramp))) return false;
            sum = update_crc(sum, &ramp, sizeof(ramp));
        }
        if (queued) {
            if (!rs_nd2.gpu || !rs_nd2.display_clock || statflag_read(file, &swap, sizeof(swap)) ||
                !nd2_swap_valid(&header.state, base, swap)) return false;
            sum = update_crc(sum, &swap, sizeof(swap));
        }
        if (linear) {
            if (queued || statflag_read(file, &lfb, sizeof lfb) ||
                !nd2_lfb_active_valid(&rs_nd2, &header.state, base, argb1555, &lfb)) return false;
            sum = update_crc(sum, &lfb, sizeof lfb);
        }
        if (video) {
            if (statflag_read(file, &overlay, sizeof overlay) ||
                !nd2_overlay_valid(&header.state, base, &overlay) ||
                (queued && !nd2_overlay_valid(&header.state, swap.target, &overlay))) return false;
            sum = update_crc(sum, &overlay, sizeof overlay);
        }
        extra = pointer_bytes;
    }
    if (extra) {
        if (!rs_nd2.pointer || extra <= sizeof cursor || statflag_read(file, &cursor, sizeof cursor))
            return false;
        unsigned bytes = nd2_pointer_size(&cursor);
        if (bytes != extra - sizeof cursor) return false;
        sum = update_crc(sum, &cursor, sizeof cursor);
        shape = malloc(bytes);
        if (!shape || statflag_read(file, shape, bytes)) {
            free(shape);
            return false;
        }
        sum = update_crc(sum, shape, bytes);
    }
    if (statflag_read(file, &crc, sizeof(crc)) || crc != ~sum) {
        free(shape);
        return false;
    }
    if (restore) {
        if (has_ramp) {
            if (!rs_nd2.ramp && !(rs_nd2.ramp = malloc(sizeof ramp))) {
                free(shape);
                return false;
            }
            *rs_nd2.ramp = ramp;
        } else {
            free(rs_nd2.ramp);
            rs_nd2.ramp = NULL;
        }
        // Preserve the active board when a preference change still awaits
        // reset. Only the old high-water tail can contain stale pixels.
        if (header.size < rs_nd2.written)
            memset((uint8_t *)rs_nd2.pixels + header.size, 0, rs_nd2.written - header.size);
        if (rs_nd2.display_event) rs_nd2.display_event(&rs_nd2, ND2_DISPLAY_MODE, 0);
        if (rs_nd2.gpu) {
            // A smaller bind may have deactivated higher planes without
            // clearing them. Never carry them across a state load. Leave
            // the lazy allocation alone on a freshly booted adapter.
            unsigned old = rs_nd2.gpu_used && rs_nd2.gpu_capacity ?
                           rs_nd2.gpu_capacity * ND2_GPU_BYTES : ND2_GPU_BYTES;
            if (bytes_gpu < old) memset((uint8_t *)rs_nd2.gpu + bytes_gpu, 0, old - bytes_gpu);
        }
        if (banks && !banked && any_banks9(banks->bits)) clear_banks9(banks);
        if (!extra_four && rs_nd2.banks8) {
            free(rs_nd2.banks8);
            rs_nd2.banks8 = NULL;
        }
        if (!extra_pair && rs_nd2.banks4) {
            free(rs_nd2.banks4);
            rs_nd2.banks4 = NULL;
        }
        rs_nd2.gpu_samples = samples;
        rs_nd2.gpu_aa565 = aa565;
        // A query spanning a restore must report a discontinuity.
        if (rs_nd2.gpu_clock) rs_nd2.gpu_epoch = rs_nd2.gpu_clock();
        rs_nd2.gpu_layout = layout;
        rs_nd2.gpu_used = gpu;
        rs_nd2.state = header.state;
        rs_nd2.smooth = smooth;
        rs_nd2.argb1555 = argb1555;
        rs_nd2.submit_status = result;
        rs_nd2.written = header.size;
        if (audio) mixer = saved;
        else rs_mix_reset(&mixer);
        programmed = audio;
        playing = rs_mix_mask(&mixer);
        rs_nd2.scan_base = base;
        rs_nd2.swap = swap;
        rs_nd2.history = history;
        rs_nd2.recording_swaps = recording;
        rs_nd2.stats = stats;
        rs_nd2.stipple = stipple;
        rs_nd2.counting_pixels = counting;
        rs_nd2.lfb = lfb;
        rs_nd2.overlay = overlay;
        free(rs_nd2.shape);
        rs_nd2.cursor = cursor;
        rs_nd2.shape = shape;
        rs_nd2.composited = false;
        rs_nd2.dirty = rs_nd2.resized = true;
    } else free(shape);
    return true;
}
