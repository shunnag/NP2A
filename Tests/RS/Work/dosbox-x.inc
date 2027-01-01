/* Fixed-work benchmark probe for DOSBox-X. Used by dosbox.py.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
{
    static const bool probe = getenv("NP2A_RS_PROBE") != nullptr;
    static uint64_t begin;
    static CPU_Decoder *core;
    if (probe) {
        const uint32_t status = phys_readd(0x26000);
        if (!begin && status == 0x52530001u && phys_readd(0x26008) != 0x9821) {
            core = cpudecoder;
            begin = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
        } else if (begin && status > 0x52530001u && (status >> 16) == 0x5253u &&
                   phys_readd(0x26008) == 0x9821) {
            uint64_t elapsed = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - begin;
            const char *kind = "other";
            if (core == CPU_Core_Normal_Run) kind = "normal";
#if C_DYNREC
            if (core == CPU_Core_Dynrec_Run) kind = "dynrec";
#endif
            fprintf(stderr, "\nRS-PROBE %s %u %u %llu %08x", kind,
                    ticksLocked && CPU_ArchitectureType == CPU_ARCHTYPE_PENTIUM4 &&
                    CPU_CycleMax == 100000 ? 1u : 0u, status - 0x52530001u,
                    (unsigned long long)elapsed, phys_readd(0x26004));
            for (int i = 0; i < 12; ++i)
                fprintf(stderr, " %08x", phys_readd(0x26010 + 4*i));
            fprintf(stderr, "\n");
            fflush(stderr);
            _Exit(0);
        }
    }
}
