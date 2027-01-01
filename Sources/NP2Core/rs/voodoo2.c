// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// 3Dfx Voodoo2, PCI multimedia video (not a VGA replacement).
// The 16 MiB apertures are decoded by the bus, not by instruction handlers.
#include "machine.h"
#include "bits.h"
#include <io/iocore.h>
#include <pccore.h>
#include <statsave.h>
#include <stdlib.h>
#include <stdio.h>
#include "NP2A.h"
#include "rs_voodoo2.h"
#include "rs_display.h"
#define V2_BATCH
#include "voodoo2/raster.h"

enum { SLOT_A = 12, SLOT_B = 13 };
#define V2_BASE(i) (0xd0000000u + (i) * 0x01000000u)
uint8_t rs_v2_requested;
unsigned rs_v2_count;
uint8_t rs_v2_pages[256];
static V2Card *v2_chip;
static bool rs_gpu_active;
#define RS8_METAL
#define RS8_DEFER
static void rs8_flush(void);
#include "voodoo2/bump.h"
#include "voodoo2/transfer.h"
#include "voodoo2/draw8.h"
#include "voodoo2/timing8.h"
#include "voodoo2/frame8.h"
#include "voodoo2/generate9.h"

unsigned rs_v2_transfer(struct ND2 *d, uint32_t op)
{
    if (op == RS8_AUTOGEN && d->gpu) {
        nd2_sync(d);
        v2_finish();
        return rs8_autogen9(d);
    }
    unsigned count = d->gpu ? 1 : rs_v2_count;
    if (!count || (op != RS8_COMMAND && !xpdm_copy_op(op) && !xpdm_target_op(op))) return ND2_UNSUPPORTED;
    if (!xpdm_copy_op(op) && !rs8_may_defer_samples(d, op)) nd2_sync(d);
    uint64_t start = d->display_event ? rs_boost_time() : 0;
    if ((op != RS8_COMMAND && !d->fence) || v2_submitted) v2_finish();
    if (op == RS8_COMMAND) {
        rs8_track(d);
        unsigned result = rs8_issue(d, v2_chip, count);
        if (result != ND2_OK) rs8_stats.refused++;
        if (d->display_event) rs8_time.submit += rs_boost_time() - start;
        return result;
    }
    // Switching render targets can finish an entire render pass before
    // the transfer begins. Report this subset of copy_ns separately so
    // we can distinguish copy work from waiting for submitted geometry.
    uint64_t flushed = d->display_event && !d->fence ? rs_boost_time() - start : 0;
    // A third or incompatible copy can force a pending pair to finish
    // inside v2_readback. Exclude that separately timed nested work.
    uint64_t accounted = rs8_time.submit + rs8_time.copy;
    unsigned result = v2_readback(d, op, v2_chip, count);
    if (d->display_event) {
        uint64_t elapsed = rs_boost_time() - start;
        uint64_t nested = rs8_time.submit + rs8_time.copy - accounted;
        if (elapsed >= nested) {
            uint64_t transfer = elapsed - nested;
            rs8_time.copy += transfer;
            if (flushed <= transfer) rs8_time.flush += flushed;
        }
    }
    return result;
}

static PCIDEVICE v2_slot(unsigned index)
{
    return &pcidev.devices[SLOT_A + index];
}

static uint32_t v2_address(unsigned index)
{
    return v2_slot(index)->header.baseaddrregs[0] & 0xff000000u;
}

static uint32_t v2_control(unsigned index)
{
    uint32_t init;
    memcpy(&init, v2_slot(index)->cfgreg8 + 0x40, sizeof init);
    return init;
}

static bool v2_page_available(unsigned page)
{
    // Keep main memory, NPDISP, APICs, system ROM and the sizing probe
    // out of the decoder even if the guest programs a conflicting BAR.
    return page >= 0x80 && page < 0xfe && (page < 0xc0 || page > 0xc3) && page != 0xef;
}

static void v2_decode(void)
{
    v2_finish();
    memset(rs_v2_pages, 0, sizeof rs_v2_pages);
    for (unsigned i = 0; i < rs_v2_count; ++i) {
        V2Card *c = v2_chip + i;
        PCIDEVICE p = v2_slot(i);
        c->pci = v2_control(i);
        c->base = v2_address(i);
        c->enabled = pcidev.enable && p->enable && p->header.vendorID == 0x121a &&
                     p->header.deviceID == 2 && (p->header.command & 2) &&
                     v2_page_available(c->base >> 24);
        if (!c->enabled) continue;
        rs_v2_pages[c->base >> 24] |= 1u << i;
        if ((c->pci & V2_PCI_SNOOP) && v2_page_available(c->pci >> 24))
            rs_v2_pages[c->pci >> 24] |= 1u << i;
    }
}

static void v2_changed(UINT32 dev, UINT8 func, UINT8 offset, UINT8 n, UINT32 value)
{
    (void)offset; (void)n; (void)value;
    if (!func && dev >= SLOT_A && dev - SLOT_A < rs_v2_count) v2_decode();
}

void rs_v2_rebind(void)
{
    // Saved PCI state contains no function pointers.
    for (unsigned i = 0; i < rs_v2_count; ++i) {
        PCIDEVICE p = v2_slot(i);
        if (p->enable && p->header.vendorID == 0x121a && p->header.deviceID == 2)
            p->regwfn = v2_changed;
    }
    v2_decode();
    rs_v2_invalidate();
}

void rs_v2_reset(void)
{
    rs_v2_destroy();
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    // The integrated RS-GPU uses the NPDISP transport directly. No
    // emulated PCI function, 3dfx registers, WDM board driver or SLI.
    if ((!pcidev.enable || !rs_v2_requested) && rs_nd2.pixels) {
        // Reserve additional planes without touching their pages until
        // a multisampled target is used. A single plane still suffices
        // for the original adapter and all previous drivers.
        rs_nd2.gpu = calloc(9, ND2_GPU_BYTES);
        if (rs_nd2.gpu) rs_nd2.banks9 = calloc(1, sizeof *rs_nd2.banks9);
        if (rs_nd2.banks9) rs_nd2.gpu_capacity = 9;
        else {
            free(rs_nd2.gpu);
            rs_nd2.gpu = calloc(4, ND2_GPU_BYTES);
            if (rs_nd2.gpu) rs_nd2.gpu_capacity = 4;
            else rs_nd2.gpu = calloc(1, ND2_GPU_BYTES);
        }
        if (rs_nd2.gpu) {
            rs_gpu_active = true;
            if (rs_nd2.vram)
                fprintf(stderr, "RS-GPU texture_end_mb=%u\n", nd2_texture_end(&rs_nd2) >> 20);
            const char *profile = getenv("NP2A_RS_GPU_RASTER");
            const char *bits = getenv("NP2A_RS_GPU_SUBPIXEL");
            const char *lod = getenv("NP2A_RS_GPU_LOD");
            const char *filter = getenv("NP2A_RS_GPU_FILTER");
            rs8_configure_raster(profile, bits, lod, filter);
            bool report = profile && *profile;
            if (report)
                fprintf(stderr, "RS-GPU raster_profile=%s\n", rs8_legacy_profile ? "legacy" : "standard");
            if (report || (lod && *lod))
                fprintf(stderr, "RS-GPU mip_lod=%s\n", rs8_legacy_mips ? "legacy" : "standard");
            if (report || (filter && *filter))
                fprintf(stderr, "RS-GPU texture_filter=%s\n", rs8_legacy_filter ? "legacy" : "standard");
            if (report || (bits && *bits))
                fprintf(stderr, "RS-GPU subpixel_bits=%u\n", rs8_four_bit_grid ? 4u : 8u);
            rs_nd2.gpu_finish = rs8_flush;
            rs8_begin_timing(&rs_nd2);
            // The integrated path also needs the host command queue
            // before warm-up, and must honour the CPU-only setting.
            v2_prepare();
            if (!v2_unavailable) rs_nd2.gpu_warm = rs8_metal_warm;
        }
        return;
    }
    if (!pcidev.enable || !rs_v2_requested || rs_v2_requested > 2) return;
    for (unsigned i = 0; i < rs_v2_requested; ++i)
        if (v2_slot(i)->enable) return;
    v2_chip = calloc(rs_v2_requested, sizeof *v2_chip);
    if (!v2_chip) return;
    rs_v2_count = rs_v2_requested;
    for (unsigned i = 0; i < rs_v2_count; ++i) {
        PCIDEVICE p = v2_slot(i);
        memset(p, 0, sizeof *p);
        p->enable = 1;
        p->slot = i + 1;
        p->regwfn = v2_changed;
        p->header.vendorID = 0x121a;
        p->header.deviceID = 2;
        p->header.revisionID = 2;
        p->header.classcode[2] = 4;
        // Virtual board identifier. Generic drivers still match 121a:0002.
        // The RS-only guest driver also checks the signature before mapping.
        const uint32_t subsystem = 0x5253121au;
        memcpy(p->cfgreg8 + 0x2c, &subsystem, 4);
        memcpy(p->cfgreg8 + 0xf8, "NP2A-RS", 7);
        p->cfgreg8[0xff] = (uint8_t)((rs_v2_count << 4) | i);
        p->cfgreg8[0x3c] = 0xff; // no interrupt pin
        p->header.command = 2;
        p->header.baseaddrregs[0] = V2_BASE(i) | 8;
        memset(p->cfgreg8rom, 0xff, sizeof p->cfgreg8rom);
        p->headerrom.command = 0xfffd;
        p->headerrom.latencytimer = 0;
        p->headerrom.baseaddrregs[0] = 0x00ffffff;
        // PCI revision 02h is distinct from the read-only Chuck revision
        // in initEnable[15:12]. Glide uses the latter to recognise CVG.
        memset(p->cfgreg8rom + 0x40, 0, 4);
        p->cfgreg8[0x41] = 0x40;
        p->cfgreg8rom[0x41] = 0xf0;
        p->cfgreg8rom[0x42] = 0x0f;
        v2_power_on(v2_chip + i, rs_v2_count == 2);
    }
    v2_decode();
    pcidev_updateRoutingTable();
    v2_prepare();
    rs8_begin_timing(&rs_nd2);
    if (!v2_unavailable && rs_nd2.pixels) rs_nd2.gpu_warm = rs8_metal_warm;
}

// The CPU may split a transfer, or issue byte/word accesses. Each aligned
// dword is strobed only once. An absent target floats high. In particular
// never read the front buffer to merge a write to the back buffer.
static uint32_t v2_beam(const V2Card *c, unsigned reg)
{
    // Use emulated time, including pauses and fast-forward. Anchor the
    // external display to the same retrace event that latches its swaps.
    if (gdc.vsync || !gdc.dispclock) return 0;
    int left = nevent_getremain(NEVENT_FLAMES);
    unsigned clocks = gdc.dispclock;
    unsigned elapsed = left <= 0 ? clocks - 1 : (unsigned)left >= clocks ? 0 : clocks - left;
    uint32_t dim = c->reg[V2_DIM/4], porch = c->reg[V2_PORCH/4];
    unsigned lines = ((dim >> 16) & 1023) + ((porch >> 16) & 511);
    uint64_t beam = (uint64_t)elapsed * lines;
    unsigned y = (unsigned)(beam / clocks);
    if (reg == V2_VBEAM) return y;
    unsigned width = (dim & 1023) + 1 + (porch & 255) + (c->reg[V2_HSYNC/4] & 511);
    unsigned x = (unsigned)((beam % clocks) * width / clocks);
    return y | ((x & 2047) << 16);
}

static uint32_t v2_read_word(uint32_t address)
{
    unsigned hit = v2_target_count(v2_chip, rs_v2_count, address, false);
    uint32_t value;
    if ((hit != 1 && hit != 2) || !v2_get(v2_chip + hit - 1, address & 0xfffffc, &value))
        return UINT32_MAX;
    unsigned off = address & 0xfffffc;
    if (off == V2_STATUS && !gdc.vsync) value |= 1 << 6; // active low
    if (off == V2_VBEAM || off == V2_BEAM) value = v2_beam(v2_chip + hit - 1, off);
    if (off == V2_INIT6 && hit == 1 && !(value & (2 << 11))) value |= 1 << 11;
    return value;
}

uint32_t rs_v2_read(uint32_t address, unsigned bytes)
{
    // Register reads normally see already retired setup state. The pixel
    // counters and rotating stipple word also need the final coverage.
    if (rs8_pending()) rs8_flush();
    unsigned offset = address & 0xffffffu;
    if (v2_submitted && (offset + bytes > V2_LFB ||
        (offset <= V2_PIX_OUT + 3 && offset + bytes > V2_PIX_IN) ||
        (offset <= V2_STIPPLE + 3 && offset + bytes > V2_STIPPLE))) v2_finish();
    unsigned shift = (address & 3) * 8;
    uint32_t value = v2_read_word(address) >> shift;
    if (shift + bytes * 8 > 32)
        value |= v2_read_word((address & ~3u) + 4) << (32 - shift);
    return value & rs_low_bits(bytes * 8);
}

static void v2_write_word(uint32_t address, uint32_t value, uint32_t mask)
{
    unsigned hit = v2_target_count(v2_chip, rs_v2_count, address, true);
    unsigned off = address & 0xfffffc;
    if (off == V2_CMD_BUMP && mask == UINT32_MAX && v2_batch(hit, value)) return;
    for (unsigned i = 0; i < rs_v2_count; ++i) {
        if (!(hit & (1u << i))) continue;
        (void)v2_host_write(v2_chip + i, off, value, mask);
    }
}

void rs_v2_write(uint32_t address, unsigned bytes, uint32_t value)
{
    if (v2_submitted || rs8_pending()) v2_finish();
    unsigned shift = (address & 3) * 8;
    uint32_t mask = rs_low_bits(bytes * 8);
    v2_write_word(address, value << shift, mask << shift);
    if (shift + bytes * 8 > 32)
        v2_write_word((address & ~3u) + 4, value >> (32 - shift), mask >> (32 - shift));
}

bool rs_v2_movsd(uint32_t address, const void *source, unsigned bytes)
{
    if (v2_submitted || rs8_pending()) v2_finish();
    return v2_upload(v2_chip, rs_v2_count, address, source, bytes);
}

void rs_v2_retrace(void)
{
    // RS3D only queues to a hidden back buffer with no pending flip on
    // either board. All writes that can arm a flip flush it first. A
    // plain scan of the front buffer need not split a long RS3D batch.
    if (v2_submitted) v2_finish();
    if (rs_v2_count == 2 && v2_linked(v2_chip, v2_chip + 1))
        v2_vblank(v2_chip, v2_chip + 1);
    else for (unsigned i = 0; i < rs_v2_count; ++i)
        if (!(v2_chip[i].reg[V2_INIT1/4] & V2_SLI)) v2_vblank(v2_chip + i, NULL);
}

#include "voodoo2/output.h"
#include "voodoo2/state.h"

void rs_v2_destroy(void)
{
    v2_finish();
    if (rs_v2_count || rs_gpu_active) {
        if ((rs8_stats.draws || rs8_stats.refused) && getenv("NP2A_RS_STATS")) {
            const RS8Stats *s = &rs8_stats;
            fprintf(stderr, "RS8 ends=%llu draws=%llu batches=%llu metal=%llu direct=%llu "
                    "replays=%llu replayed=%llu refused=%llu\n",
                    (unsigned long long)s->ends, (unsigned long long)s->draws,
                    (unsigned long long)s->batches, (unsigned long long)s->metal,
                    (unsigned long long)s->direct, (unsigned long long)s->replays,
                    (unsigned long long)s->replayed, (unsigned long long)s->refused);
        }
        rs8_stats = (RS8Stats){0};
        rs8_metal_close();
        rs_v2_metal_close();
    }
    rs_gpu_active = false;
    free(rs_nd2.gpu);
    rs_nd2.gpu = NULL;
    free(rs_nd2.banks9);
    rs_nd2.banks9 = NULL;
    free(rs_nd2.banks4);
    rs_nd2.banks4 = NULL;
    free(rs_nd2.banks8);
    rs_nd2.banks8 = NULL;
    rs_nd2.gpu_capacity = rs_nd2.gpu_samples = 0;
    rs_nd2.gpu_aa565 = false;
    rs_nd2.gpu_warm = NULL;
    rs_nd2.gpu_finish = NULL;
    rs_nd2.gpu_used = false;
    rs_nd2.gpu_layout = ND2_GPU_STANDARD;
    rs_nd2.counting_pixels = false;
    rs_nd2.stipple = (ND2Stipple){0};
    rs_nd2.display_event = NULL;
    free(v2_work);
    v2_work = NULL;
    v2_unavailable = false;
    free(v2_chip);
    free(v2_pixels);
    v2_chip = NULL;
    v2_pixels = NULL;
    rs_v2_count = 0;
    memset(rs_v2_pages, 0, sizeof rs_v2_pages);
    rs_v2_invalidate();
}
