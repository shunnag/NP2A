/* Appended only to the test build of the WSS controller.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <cbus/cs4231io.h>
#include <stdio.h>
#if defined(CPUCORE_IA32)
#define check_wss check_wss_ia32
#else
#define check_wss check_wss_i286
#endif
#define WSS_CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "WSS line %d: %s failed\n", __LINE__, #expr); return 0; \
} } while (0)

/* Use the real DMA channel, PIC and codec. The test runs after all BIOS tests. */
static int wss_count(void)
{
    static const UINT8 units[16] = {1,2,1,2,2,4,1,2,1,2,4,4,2,4,1,2};
    const UINT irq = 6;
    DMACH ch = &dmac.dmach[1];
    UINT8 bytes[CS4231_BUFFERS];
    cs4231_reset();
    cs4231_control(8, 0x57);  /* no DMA channel assigned yet */
    cs4231.port[0] = 0xf40;
    cs4231.dmach = 1;
    cs4231.dmairq = irq;
    pic_resetirq(irq);
    ch->mode = 0x10;
    ch->adrs.d = 0x2000;
    ch->leng.w = 0xffff;
    for (UINT fmt = 0; fmt < 16; ++fmt) {
        for (UINT count = 0; count <= 2; ++count) {
            UINT size = (count + 1) * units[fmt];
            cs4231.reg.datafmt = fmt << 4;
            cs4231.reg.playcount[1] = count;
            cs4231.reg.iface = PEN | PPIO;
            for (UINT i = 0; i < size; ++i) {
                WSS_CHECK(!(cs4231.intflag & INt));
                cs4231_datasend(0x80);
            }
            WSS_CHECK(cs4231.totalsample == 0 && (cs4231.intflag & INt));
            cs4231io0_w8(0xf46, 0);
            WSS_CHECK(!(cs4231.intflag & INt) && !(cs4231.reg.featurestatus & PI));
            cs4231.reg.iface = PEN;
            if (size > 1) {
                WSS_CHECK(dmac_getdata_(ch, bytes, 0, size - 1) == size - 1);
                WSS_CHECK(!(cs4231.intflag & INt));
            }
            WSS_CHECK(dmac_getdata_(ch, bytes, CS4231_BUFMASK, 32) == 1);
            WSS_CHECK(cs4231.totalsample == 0 && (cs4231.reg.featurestatus & PI));
            WSS_CHECK((cs4231.intflag & INt) && !(pic.pi[0].irr & (1 << irq)));
            cs4231_control(10, IEN);
            WSS_CHECK(pic.pi[0].irr & (1 << irq));
            cs4231_control(10, 0);
            WSS_CHECK(!(pic.pi[0].irr & (1 << irq)) && (cs4231.intflag & INt));
            cs4231_control(24, 0);
            WSS_CHECK(!(cs4231.intflag & INt) && !(cs4231.reg.featurestatus & PI));
        }
    }
    cs4231.reg.datafmt = 0x57;
    cs4231.reg.playcount[1] = 219;
    WSS_CHECK(dmac_getdata_(ch, bytes, 0, 1024) == 880);
    cs4231io0_w8(0xf46, 0xff);
    WSS_CHECK(dmac_getdata_(ch, bytes, 0, 800) == 800);
    cs4231.reg.playcount[1] = 0;
    WSS_CHECK(dmac_getdata_(ch, bytes, 0, 16) == 4);
    WSS_CHECK(cs4231.totalsample == 0);
    cs4231.reg.playcount[0] = cs4231.reg.playcount[1] = 0xff;
    WSS_CHECK(cs4231_playback_bytes() == 4u * 65536u);
    return 1;
}

static int wss_mix(void)
{
    static const UINT8 formats[] = {0,1,4,5,12,13};
    np2cfg.vol_pcm = 128;
    np2cfg.vol_master = 100;
    for (UINT i = 0; i < sizeof formats; ++i) {
        UINT fmt = formats[i], stereo = fmt & 1;
        UINT width = fmt < 4 ? 1 : 2;
        UINT stride = width << stereo;
        cs4231_reset();
        cs4231.reg.datafmt = (fmt << 4) | 7;
        cs4231.reg.iface = PEN;
        cs4231.step12 = 2048;
        /* Two signed PCM levels followed by unqueued bytes. Cross the
           end of the ring inside the first frame when width > 1. */
        cs4231.bufpos = CS4231_BUFMASK;
        cs4231.bufdatas = stride * 2;
        cs4231.bufwpos = (cs4231.bufpos + cs4231.bufdatas) & CS4231_BUFMASK;
        memset(cs4231.buffer, 0x61, sizeof cs4231.buffer);
        for (UINT j = 0; j < 2; ++j) {
            for (UINT k = 0; k <= stereo; ++k) {
                UINT offset = cs4231.bufpos + stride * j + width * k;
                UINT8 hi = (k ^ j) ? 0x60 : 0x80;
                if (width == 1) {
                    cs4231.buffer[offset & CS4231_BUFMASK] = hi ^ 0x80;
                } else {
                    cs4231.buffer[offset & CS4231_BUFMASK] = fmt >= 12 ? hi : 0;
                    cs4231.buffer[(offset + 1) & CS4231_BUFMASK] = fmt >= 12 ? 0 : hi;
                }
            }
        }
        SINT32 pcm[10] = {0};
        cs4231_getpcm(&cs4231, pcm, 1);
        cs4231_getpcm(&cs4231, pcm + 2, 4);
        WSS_CHECK(pcm[0] == -131072 && pcm[1] == (stereo ? 98304 : -131072));
        WSS_CHECK(pcm[2] == -16384 && pcm[3] == -16384);
        WSS_CHECK(pcm[4] == 98304 && pcm[5] == (stereo ? -131072 : 98304));
        WSS_CHECK(pcm[6] == pcm[4] && pcm[7] == pcm[5]);
        WSS_CHECK(!pcm[8] && !pcm[9]);
        WSS_CHECK(!cs4231.bufdatas && cs4231.bufpos == cs4231.bufwpos);
    }
    return 1;
}

__attribute__((visibility("default"))) int check_wss(void)
{
    const _CS4231 saved = cs4231;
    const _DMACH channel = dmac.dmach[1];
    const UINT8 irr = pic.pi[0].irr;
    const UINT8 volume = np2cfg.vol_pcm, master = np2cfg.vol_master;
    int ok = wss_count() && wss_mix();
    np2cfg.vol_pcm = volume;
    np2cfg.vol_master = master;
    cs4231 = saved;
    dmac.dmach[1] = channel;
    pic.pi[0].irr = irr;
    return ok;
}
