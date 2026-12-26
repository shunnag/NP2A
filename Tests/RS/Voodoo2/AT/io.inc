// AT aliases in an isolated DOS Glide test only. Several of these ports
// conflict with PC-98 devices. Do not compile into a normal core.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <stdio.h>
#include <stdlib.h>
#include <io/gdc.h>

unsigned at_mode = 3, at_bank, at_interval;
unsigned char at_fb[16 * 65536];
static uint8_t palette[768];
static unsigned video_width, video_height;
static unsigned dac_read, dac_write, at_mask = 0xfc, control = 0x36, low, half;
static unsigned key_events;

static void at_set_mode(unsigned mode)
{
    at_mode = mode == 3 ? 3 : 0x13;
    video_width = mode == 0x105 ? 1024 : mode == 0x103 ? 800 : mode >= 0x100 ? 640 : 320;
    video_height = mode == 0x105 ? 768 : mode == 0x103 ? 600 :
                   mode == 0x101 ? 480 : mode == 0x100 ? 400 : 200;
    at_bank = dac_read = dac_write = 0;
    memset(at_fb, 0, sizeof at_fb);
    for (unsigned i = 0; i < 768; ++i) palette[i] = i / 3;
    printf("Video %x\n", mode);
}

int at_bios(void)
{
    if (CPU_AH == 0 && ((CPU_AL & 127) == 3 || (CPU_AL & 127) == 0x13)) {
        at_set_mode(CPU_AL & 127);
        CPU_AL = 0x20;
    } else if (CPU_AX == 0x4f05) {
        if (!CPU_BX && CPU_DX < 16) at_bank = CPU_DX;
        else if (CPU_BX == 0x100) CPU_DX = at_bank;
        else {
            CPU_AX = 0x014f;
            return 1;
        }
        CPU_AX = 0x004f;
    } else if (CPU_AH == 0x0f) {
        CPU_AL = at_mode;
        CPU_AH = at_mode == 0x13 ? 40 : 80;
        CPU_BH = 0;
    } else return 0;
    return 1;
}

int at_in(unsigned port)
{
    if (at_mode != 0x13) return -1;
    if (port == 0x3da) return gdc.vsync ? 9 : ((CPU_REMCLOCK >> 5) & 1);
    if (port == 0x3c9) return palette[dac_read++ % 768] >> 2;
    if (port == 0x3c8) return (dac_write / 3) & 255;
    if (!CPU_STAT_PM || CPU_STAT_VM86) return -1;
    if (port == 0x21) return at_mask;
    if (port != 0x60) return -1;
    // The native keyboard still delivers the interrupts and break codes.
    static const uint8_t set1[128] = {
        1,2,3,4,5,6,7,8,9,10,11,12,13,43,14,15,
        16,17,18,19,20,21,22,23,24,25,26,27,28,30,31,32,
        33,34,35,36,37,38,39,40,43,44,45,46,47,48,49,50,
        51,52,53,54,57,81,73,79,82,83,72,75,77,80,71,0,
        74,53,71,72,73,55,75,76,77,78,79,80,81,13,82,51,
        [0x50]=83, [0x62]=59,60,61,62,63,64,65,66,67,68,
        [0x70]=42,58,0,56,29
    };
    unsigned code = iocore_inp8(0x41);
    unsigned key = set1[code & 127] | (code & 128);
    if (!getenv("RS_LIVE")) printf("Keyboard %02x -> %02x\n", code, key);
    ++key_events;
    return key;
}

int at_out(unsigned port, unsigned value)
{
    if (port == 0x1ce) {
        if (value == 0x100 || value == 0x101 || value == 0x103 || value == 0x105 ||
            value == 3 || value == 0x13) at_set_mode(value);
        return 1;
    }
    if (port == 0x1cf) {
        at_bank = value & 15;
        return 1;
    }
    if (at_mode != 0x13) return 0;
    if (port == 0x3c8) dac_write = 3 * (value & 255);
    else if (port == 0x3c7) dac_read = 3 * (value & 255);
    else if (port == 0x3c9) palette[dac_write++ % 768] = ((value & 63) * 255 + 31) / 63;
    else if (!CPU_STAT_PM || CPU_STAT_VM86) return 0;
    else if (port == 0x20 && (value == 0x20 || value == 0x60 || value == 0x61))
        iocore_out8(0, value);
    else if (port == 0x21) {
        at_mask = value;
        iocore_out8(2, (iocore_inp8(2) & 0xfc) | (value & 3));
    } else if (port == 0x43) {
        if (!(value >> 6) && (value & 0x30)) {
            control = value;
            half = 0;
        }
    } else if (port == 0x40) {
        if ((control & 0x30) == 0x30 && !half) {
            low = value;
            half = 1;
            return 1;
        }
        unsigned n = (control & 0x30) == 0x30 ? low + (value << 8) :
                     (control & 0x20) ? value << 8 : value;
        half = 0;
        // Retain a scaled count above 16 bits at the event scheduler.
        // E.g. an AT reload of 33143 takes 68265 ticks at 2.4576 MHz.
        unsigned ticks = ((uint64_t)(n ? n : 65536) * (pccore.realclock / pccore.multiple) +
                          596591) / 1193182;
        at_interval = ticks;
        if (ticks > 65535) ticks = 0;
        iocore_out8(0x77, 0x34);
        iocore_out8(0x71, ticks & 255);
        iocore_out8(0x71, ticks >> 8);
        iocore_out8(2, (iocore_inp8(2) & 0xfe) | (at_mask & 1));
    } else return 0;
    return 1;
}

__attribute__((visibility("default"))) uint64_t at_progress(unsigned frame, unsigned *keys)
{
    v2_finish();
    *keys = key_events;
    for (unsigned i = 0; i < rs_v2_count; ++i) {
        V2Card *c = v2_chip + i;
        printf("Frame %u board %u triangles %llu pixels %llu\n", frame, i,
               (unsigned long long)c->triangles, (unsigned long long)c->fragments);
    }
#ifdef AT_PROFILE
    printf("Draws %llu rejected %llu host_ms %.3f peak_queue %u peak_swaps %u missed_swaps %u\n",
           (unsigned long long)at_commands, (unsigned long long)at_rejected, at_draw_ns/1.e6,
           at_queue_peak, at_queued_swaps, at_missed_swaps);
    for (unsigned i = 0; i < rs_v2_count; ++i)
        printf("Frame %u board %u state CRC32C %08x\n", frame, i,
               ~v2_crc(~0u, v2_chip+i, sizeof(V2Card)));
#endif
    return rs_v2_count ? v2_chip->triangles : 0;
}

// Called after the shared scanout selected the active input. The test
// VGA source replaces only the PC-98 side of the Voodoo pass-through.
__attribute__((visibility("default"))) int at_display(np2a_framebuffer *fb)
{
    if (v2_visible) return 0;
    if (at_mode != 0x13) return -1;
    static uint32_t pixels[1024 * 768];
    uint32_t colors[256];
    for (unsigned i = 0; i < 256; ++i) {
        const uint8_t *p = palette + i * 3;
        colors[i] = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
    }
    unsigned n = video_width * video_height;
    for (unsigned i = 0; i < n; ++i) pixels[i] = colors[at_fb[i]];
    fb->width = video_width;
    fb->height = video_height;
    fb->bytes_per_row = video_width * 4;
    fb->format = NP2A_PIXEL_FORMAT_BGRX8888;
    fb->pixels = (const void *)pixels;
    return 1;
}
