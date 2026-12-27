// Included in the temporary core's display.c.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

__attribute__((visibility("default"))) int nd2_mix_test(int stage)
{
    const uint32_t mask = CPU_ADRSMASK;
    const uint32_t base = ND2_CONTROL + MIX_VOICES;
    CPU_ADRSMASK = UINT32_MAX;
    VERIFY(memp_read32(ND2_CONTROL + MIX_ID) == MIX_SIGNATURE);
    if (stage == 0) {
        VERIFY(!programmed && !playing);
        VERIFY(!mix_page(NULL, ND2_CONTROL) && !mix_page(NULL, ND2_BASE));
        VERIFY(!mix_page(NULL, 0xf00000) && !mix_page(NULL, 0xfffff000));
        VERIFY(mix_page(NULL, 0x200000));
        CPU_ADRSMASK = 0xfffff;
        VERIFY(!mix_page(NULL, 0x200000));
        CPU_ADRSMASK = UINT32_MAX;
        memp_write8(base + MIX_CTRL, MIX_RUN);
        memp_write16(base + MIX_BYTES, 4);
        memp_write32(base + MIX_CTRL, MIX_RUN);
        memp_write32(base + MIX_PHYS, 0x1000);
        VERIFY(!programmed && !playing);
        memp_write32(0x200000, 0xc0804080); // unsigned mono
        memp_write32(base + MIX_PHYS, 0x200000);
        memp_write32(base + MIX_BYTES, 4);
        memp_write32(base + MIX_RATE, soundcfg.rate / 2);
        memp_write32(base + MIX_GAIN, 0);
        memp_write32(base + MIX_CTRL, MIX_RUN);
        VERIFY(programmed && playing == 1 && rs_mix_valid(&mixer));
        SINT32 dst[6] = {0};
        mix_stream(NULL, dst, 3);
        VERIFY(dst[0] == 0 && dst[2] == -8192 && dst[4] == -16384);
        VERIFY(!dst[1] && !dst[3] && !dst[5]);
        VERIFY(memp_read32(base + MIX_PLAYHEAD) == 1);
    } else if (stage == 1) {
        VERIFY(!programmed && !playing && rs_mix_valid(&mixer));
        VERIFY(!memp_read32(base + MIX_CTRL) && !memp_read32(base + MIX_PLAYHEAD));
    } else {
        VERIFY(programmed && playing == 1 && rs_mix_valid(&mixer));
        VERIFY(memp_read32(base + MIX_CTRL) == MIX_RUN);
        VERIFY(memp_read32(base + MIX_PLAYHEAD) == 1);
        VERIFY(memp_read32(0x200000) == 0xc0804080);
        SINT32 dst[6] = {0};
        mix_stream(NULL, dst, 3);
        VERIFY(dst[0] == -8192 && dst[2] == 0 && dst[4] == 8192);
        VERIFY(!dst[1] && !dst[3] && !dst[5]);
        memp_write32(base + MIX_CTRL, MIX_STOP);
        VERIFY(!playing && !memp_read32(base + MIX_PLAYHEAD));
    }
    CPU_ADRSMASK = mask;
    return 1;
}
