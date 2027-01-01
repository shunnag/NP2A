/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * A freestanding /sbin/init for the Linux/98 SMP test. Only i386
 * userspace system calls. No kernel changes, emulator hooks or libc.
 */
typedef unsigned u32;

static int call(int nr, u32 a, u32 b, u32 c, u32 d, u32 e)
{
    int r;
    __asm__ volatile ("int $0x80" : "=a"(r)
                      : "0"(nr), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e)
                      : "memory", "cc");
    return r;
}
#define sys(n,a,b,c) call(n, (u32)(a), (u32)(b), (u32)(c), 0, 0)

static void out(const char *s)
{
    int n = 0;
    while (s[n]) n++;
    sys(4, 1, s, n);
}

static void number(u32 n)
{
    char buf[16];
    char *p = buf + sizeof(buf);
    *--p = 0;
    do { *--p = '0' + n % 10; n /= 10; } while (n);
    out(p);
}

static char text[32768];

static int read_proc(const char *file)
{
    int fd = sys(5, file, 0, 0), len = 0;
    if (fd < 0) return -1;
    for (;;) {
        int n = sys(3, fd, text+len, sizeof(text)-1-len);
        if (n <= 0) break;
        len += n;
    }
    sys(6, fd, 0, 0);
    text[len] = 0;
    return len;
}

static int match(const char *pos, const char *s)
{
    while (*s && *pos == *s) pos++, s++;
    return !*s;
}

static unsigned cpu_id(unsigned *count)
{
    u32 a, b, c, d;
    __asm__ volatile ("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(1));
    *count = (b >> 16) & 255;
    return b >> 24;
}

/* Parent and children use the same virtual addresses. Touch every
 * page in the parent before fork, then check both sides after COW. */
static volatile u32 shared[4][1024] __attribute__((aligned(4096)));

static int pages(u32 before, u32 after)
{
    unsigned i;
    for (i = 0; i < 4; i++) {
        if (shared[i][i] != (before ? before+i : 0)) return 0;
        if (after) shared[i][i] = after+i;
    }
    return 1;
}

static int work(void)
{
    unsigned i, j, n, id, mask = 0;
    unsigned time[4], now = sys(43, time, 0, 0);
    unsigned pid = sys(20, 0, 0, 0);
    unsigned mxcsr = 0x1f80 | ((pid & 3) << 13);
    unsigned cookie = pid * 0x10001 + 0x12340000;
    if (!pages(1, cookie)) return 0;
    /* Force lazy #NM and FXSAVE/FXRSTOR across switches with
       process-specific live state. No FP arithmetic in C. */
    __asm__ volatile ("fninit\n\tfildl %0\n\tldmxcsr %1\n\tmovd %2,%%xmm7"
                      : : "m"(pid), "m"(mxcsr), "r"(cookie) : "memory");
    for (i = 0; i < 20000; ++i) {
        unsigned st0, csr, xmm, v = 1;
        id = cpu_id(&n);
        if (id > 7 || id >= n) return 0;
        mask |= 1u << id;
        for (j = 0; j < 16384; ++j)
            v = (v ^ (v >> 7)) * 1664525u + 1013904223u;
        if (v != 0x118b5246) { out("RS integer error\n"); return 0; }
        sys(158, 0, 0, 0); /* sched_yield */
        __asm__ volatile ("movd %%xmm7,%0\n\tstmxcsr %1\n\tfistl %2"
                          : "=&r"(xmm), "=m"(csr), "=m"(st0) : : "memory");
        if (st0 != pid || csr != mxcsr || xmm != cookie) {
            out("RS FPU state lost\n");
            return 0;
        }
        if (!pages(cookie, 0)) { out("RS COW error\n"); return 0; }
        if ((unsigned)sys(43, time, 0, 0) - now >= 60) return mask;
    }
    return 0;
}

static unsigned local_timers(unsigned cpus)
{
    int i, length = read_proc("/proc/interrupts");
    for (i = 0; i < length; ++i) {
        int j;
        unsigned online;
        if ((i && text[i-1] != '\n') || !match(text+i, "LOC:")) continue;
        /* Keep all eight counters on one 80-column line. Report zero
           for the 1-CPU case, where no local APIC is advertised. */
        out("LOC:");
        for (j = i+4, online = 0; online < cpus; ++online) {
            unsigned ticks = 0;
            while (text[j] == ' ') j++;
            while (text[j] >= '0' && text[j] <= '9')
                ticks = ticks * 10 + text[j++]-'0';
            out(" "); number(ticks);
            if (!ticks) break;
        }
        out("\n");
        return online;
    }
    return 0;
}

#ifdef PCM_PASSES
#include "pcm.inc"
#endif

static int run(void)
{
    int status, i, length, count = 0;
    unsigned cpus, mask = 0, online;
    unsigned short size[4] = {0};
    cpu_id(&cpus);
    out("\nNP2A-RS Linux/98 SMP test\n");
    if (cpus > 8 || !cpus) return 1;
    /* TIOCGWINSZ on /dev/console. A PASS hidden below row 25 is useless. */
    if (sys(54, 1, 0x5413, size)) return 10;
    out("GDC = "); number(size[1]); out(" x "); number(size[0]); out("\n");
    if (size[0] != 25 || size[1] != 80) return 11;
    if (call(21, (u32)"none", (u32)"/proc", (u32)"proc", 0, 0)) return 2;
    length = read_proc("/proc/cpuinfo");
    for (i = 0; i < length; ++i)
        if ((!i || text[i-1] == '\n') && match(text+i, "processor")) count++;
    out("Linux processors = "); number(count);
    out(", CPUID = "); number(cpus); out("\n");
    if (count != cpus) return 3;
#ifdef PCM_PASSES
    if (!filter(cpus)) return 12;
#endif
    if (!pages(0, 1)) return 8;
    for (i = 0; i < count*2; ++i) {
        int pid = sys(2, 0, 0, 0); /* fork */
        if (pid < 0) return 4;
        if (!pid) { sys(1, work(), 0, 0); for (;;) {} }
    }
    for (i = 0; i < count*2; ++i) {
        if (sys(7, -1, &status, 0) <= 0 || (status & 255) || !(status >> 8)) return 5;
        mask |= status >> 8;
    }
    if (!pages(1, 0)) return 9;
    out("Processes = "); number(count*2); out(", COW x87 XMM MXCSR OK\n");
    online = local_timers(cpus);
    out("CPL3 mask = "); number(mask); out(", timers = "); number(online); out("\n");
    if (mask != (1u << cpus)-1) return 6;
    if (cpus > 1 && online != cpus) return 7;
    out("RS LINUX98 PASS CPUs="); number(cpus); out("\n");
    return 0;
}

void _start(void)
{
    int rc = run();
    if (rc) { out("RS LINUX98 FAIL code="); number(rc); out("\n"); }
    for (;;) sys(29, 0, 0, 0); /* pause */
}
