// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Freestanding IA-32 and native reference share this driver and zlib's
// unmodified Z_SOLO sources. No disk, firmware, allocator or OS in the
// timed path. One warm-up, then GROUPS independent 32 KiB streams.
#include "zlib.h"
#ifdef HOST
#include <stdio.h>
#include <stdlib.h>
#else
#define HOST 0
#endif

enum { N = 32768 };
static unsigned char source[N], packed[N + 1024], decoded[N];
static _Alignas(16) unsigned char pool[276 * 1024];
static z_stream stream;
static unsigned used, length;
static unsigned values[8], signature;
static const char record[] = "NP2A-RS  PC-9821   32-bit protected mode   0123456789    \r\n";

static voidpf allocate(voidpf opaque, uInt items, uInt size)
{
    (void)opaque;
    if (!size || items > (sizeof(pool) - used) / size) return Z_NULL;
    unsigned base = used;
    used += (items * size + 15) & ~15u;
    return pool + base;
}
static void release(voidpf opaque, voidpf address) { (void)opaque; (void)address; }

static int initialize(int compress)
{
    used = 0;
    stream.zalloc = allocate;
    stream.zfree = release;
    stream.opaque = Z_NULL;
    return compress ? deflateInit(&stream, 6) : inflateInit(&stream);
}

static int transfer(int compress)
{
    if ((compress ? deflateReset(&stream) : inflateReset(&stream)) != Z_OK) return 1;
    stream.next_in = compress ? source : packed;
    stream.avail_in = compress ? N : length;
    stream.next_out = compress ? packed : decoded;
    stream.avail_out = compress ? sizeof(packed) : N;
    if ((compress ? deflate(&stream, Z_FINISH) : inflate(&stream, Z_FINISH)) != Z_STREAM_END ||
        stream.avail_in) return 2;
    if (compress) length = (unsigned)stream.total_out;
    else if (stream.total_out != N) return 3;
    return 0;
}

static int prepare(void)
{
    // Interleaved text records, repeated byte runs and 4-bit rows.
    // All arithmetic deliberately uses the same width on both hosts.
    unsigned x = 0x98219801;
    for (unsigned i = 0; i < N; i++) {
        unsigned row = i >> 7, col = i & 127;
        x = x * 1664525u + 1013904223u;
        source[i] = col < sizeof(record) - 1 ? record[col] :
                    col < 92 ? (col * col + 3 * row) >> 5 :
                    col < 119 ? (x >> 28) | (row & 0xf0) : (x >> 24);
    }
    if (initialize(1) || transfer(1)) return 10;
#if DECODE
    if (deflateEnd(&stream) || initialize(0) || transfer(0)) return 11;
#endif
    return 0;
}

static int run(void)
{
    unsigned stamp = 0x9821;
    for (unsigned i = 0; i < GROUPS; i++) {
        if (transfer(!DECODE)) return 12;
        stamp = ((stamp << 3 | stamp >> 29) ^ (unsigned)stream.adler) * 16777619u;
        stamp += (unsigned)stream.total_out + i;
    }
    values[0] = stamp;
    return 0;
}

static int verify(void)
{
#if !DECODE
    if (deflateEnd(&stream) || initialize(0) || transfer(0)) return 13;
#endif
    if (inflateEnd(&stream)) return 14;
    for (unsigned i = 0; i < N; i++) if (source[i] != decoded[i]) return 15;
    values[1] = GROUPS;
    values[2] = N;
    values[3] = length;
    values[4] = (unsigned)adler32(1, source, N);
    values[5] = (unsigned)adler32(1, decoded, N);
    values[6] = (unsigned)adler32(1, packed, length);
    values[7] = DECODE;
    signature = 0x98210198;
    for (unsigned j = 0; j < 8; ++j)
        signature = (signature << 5 | signature >> 27) ^ values[j];
    return 0;
}

#if HOST
int main(void)
{
    if (prepare() || run() || verify()) return 1;
    if (fwrite(&signature, sizeof(signature), 1, stdout) != 1 ||
        fwrite(values, sizeof(values), 1, stdout) != 1 ||
        fwrite(source, N, 1, stdout) != 1 || fwrite(packed, length, 1, stdout) != 1) return 2;
    return 0;
}
#else
static void label(unsigned offset, const char *s)
{
    volatile unsigned short *v = (void *)(0xa0000u + offset);
    while (*s) *v++ = (unsigned char)*s++;
}

static void byte(unsigned char x) { __asm__ volatile("outb %0,$0xe9" :: "a"(x) : "memory"); }

static void diagnostic(void)
{
    // The PC-98 sector contains the expected signature and the notice.
    volatile unsigned *header = (void *)0x20000, *mail = (void *)0x26000;
    int pc98 = header[0] == 0x98219801;
    if (pc98) {
        label(0x144, "NP2A-RS   PC-9821   /   zlib " ZLIB_VERSION);
        label(0x194, DECODE ? "Inflate" : "Deflate");
        label(0x284, "Running...");
        mail[2] = mail[0] = 0;
    }
    int status = prepare();
    if (!pc98) byte('S');
    else mail[0] = 0x52530001;
    if (!status) status = run();
    if (!status) status = verify();
    if (status) signature = 0xbad00000 + status;
    if (pc98) {
        label(0x284, !status && signature == header[1] ? "OK    " : "FAIL  ");
        volatile unsigned short *v = (void *)0xa0290;
        for (unsigned i = 0; i < 8; i++)
            v[i] = "0123456789ABCDEF"[(signature >> (28 - i * 4)) & 15];
        mail[1] = signature;
        for (unsigned j = 0; j < 8; j++) mail[j+4] = values[j];
        mail[0] = 0x52530001 + GROUPS;
        mail[2] = 0x9821;
    } else {
        byte('E');
        for (unsigned j = 0; j < 9; j++) {
            unsigned v = j ? values[j-1] : signature;
            for (unsigned n = 0; n < 4; n++) byte(v >> (n * 8));
        }
        __asm__ volatile("outl %0,$0xf4" :: "a"(42) : "memory");
    }
}

extern unsigned char __zero[], __end[];
__attribute__((section(".entry"), noreturn, force_align_arg_pointer)) void start(void)
{
    unsigned n = (unsigned)__end - (unsigned)__zero;
    for (unsigned i = 0; i < n; i++) __zero[i] = 0;
    diagnostic();
#if USER
    for (;;) __asm__ volatile("pause");
#else
    for (;;) __asm__ volatile("hlt");
#endif
}
#endif
