/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Fixed work under the Linux/98 scheduler. Every process filters a
 * different 16-bit PCM block through the same two virtual addresses.
 * No host audio device, libraries or executable input data required.
 */
static short pcm[2][2048] __attribute__((aligned(4096)));

static unsigned samples(unsigned job)
{
    unsigned i, pass, id, count, mask = 0;
    u32 x = 0x9821 + job, sum = 0x9801;
    for (i = 0; i < 2048; ++i) {
        x = 1664525u * x + 1013904223u;
        pcm[0][i] = (int)(x >> 16) - 32768;
    }
    for (pass = 0; pass < PCM_PASSES; ++pass) {
        id = cpu_id(&count);
        if (id > 7 || id >= count) return 0;
        mask |= 1u << id;
#if PCM_MEDIAN
        /* Three-sample median. The compiler generates different
           paths for rising, falling and isolated impulse samples. */
        {
            int a = 0, b = 0;
            for (i = 0; i < 2048; ++i) {
                int v = pcm[pass & 1][i];
                int y;
                if (a < b) y = v < a ? a : v > b ? b : v;
                else y = v < b ? b : v > a ? a : v;
                pcm[(pass + 1) & 1][i] = y;
                a = b;
                b = v;
            }
        }
#elif PCM_LIMITER
        /* Ordinary C. Let the guest compiler choose register usage,
           branches and addressing modes. Pre-emphasis followed by
           a signed 16-bit hard limiter, one block per process. */
        {
            int previous = 0;
            for (i = 0; i < 2048; ++i) {
                int v = pcm[pass & 1][i];
                int out = 2 * v - previous;
                previous = v;
                if (out > 32767) out = 32767;
                if (out < -32768) out = -32768;
                pcm[(pass + 1) & 1][i] = out;
            }
        }
#else
        /* Each row starts with two zero samples. Use explicit signed
           arithmetic so old i386 compilers agree on negative rounding.
           Register EBX tracks the older sample and EDX the previous. */
        __asm__ volatile (
            "xorl %%ebx,%%ebx\n\t"
            "xorl %%edx,%%edx\n\t"
            "xorl %%ecx,%%ecx\n"
            "1:\tmovswl (%%esi,%%ecx,2),%%eax\n\t"
            "leal (%%ebx,%%edx,2),%%ebx\n\t"
            "addl %%eax,%%ebx\n\t"
            "sarl $2,%%ebx\n\t"
            "movw %%bx,(%%edi,%%ecx,2)\n\t"
            "movl %%edx,%%ebx\n\t"
            "movl %%eax,%%edx\n\t"
            "incl %%ecx\n\t"
            "cmpl $2048,%%ecx\n\t"
            "jne 1b"
            : : "S"(pcm[pass & 1]), "D"(pcm[(pass + 1) & 1])
            : "eax", "ebx", "ecx", "edx", "memory", "cc");
#endif
        if ((pass & 7) == 7) sys(158, 0, 0, 0);
    }
    for (i = 0; i < 2048; ++i)
        sum = sum * 33 + (unsigned short)pcm[PCM_PASSES & 1][i];
    return sum == expected_pcm[job] ? mask : 0;
}

static int filter(unsigned cpus)
{
    int status, i;
    unsigned time[4], start, elapsed, mask = 0;
    pcm[0][0] = 123;
    pcm[1][0] = -456;
#if PCM_MEDIAN
    out("RS PCM BEGIN MEDIAN\n");
#elif PCM_LIMITER
    out("RS PCM BEGIN LIMITER\n");
#else
    out("RS PCM BEGIN\n");
#endif
    start = sys(43, time, 0, 0);
    for (i = 0; i < 16; ++i) {
        int pid = sys(2, 0, 0, 0);
        if (pid < 0) return 0;
        if (!pid) { sys(1, samples(i), 0, 0); for (;;) {} }
    }
    for (i = 0; i < 16; ++i) {
        if (sys(7, -1, &status, 0) <= 0 || (status & 255) || !(status >> 8)) return 0;
        mask |= status >> 8;
    }
    elapsed = (u32)sys(43, time, 0, 0) - start;
    if (pcm[0][0] != 123 || pcm[1][0] != -456) return 0;
    out("PCM jobs = 16, mask = "); number(mask);
    out(", ticks = "); number(elapsed); out("\n");
    return mask == (1u << cpus) - 1;
}
