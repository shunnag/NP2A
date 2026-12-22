/* Fixed work inside an offline Windows 2000 desktop. Only our window and
 * one newly created, delete-on-close temporary file are changed.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-threads.h"

API void *CreateWindowExA(unsigned, const char *, const char *, unsigned, int, int,
                          int, int, void *, void *, void *, void *);
API int DestroyWindow(void *);
API int UpdateWindow(void *);
API void *GetDC(void *);
API int ReleaseDC(void *, void *);
API void *CreateCompatibleDC(void *);
API void *CreateCompatibleBitmap(void *, int, int);
API void *SelectObject(void *, void *);
API int DeleteObject(void *);
API int DeleteDC(void *);
API int PatBlt(void *, int, int, int, int, unsigned);
API int BitBlt(void *, int, int, int, int, void *, int, int, unsigned);
API unsigned GetPixel(void *, int, int);
API int GdiFlush(void);
API unsigned GetTempPathA(unsigned, char *);
API int GetDiskFreeSpaceExA(const char *, unsigned long long *, void *, void *);
API unsigned GetCurrentProcessId(void);
API void *CreateFileA(const char *, unsigned, unsigned, void *, unsigned, unsigned, void *);
API int ReadFile(void *, void *, unsigned, unsigned *, void *);
API int FlushFileBuffers(void *);
API unsigned SetFilePointer(void *, int, int *, unsigned);

static void draw(void)
{
    enum { width = 320, height = 192, frames = 256 };
    /* A new, visible popup using a system class, no writes to the desktop DC. */
    // A late console activation can cover the popup. GetPixel on a clipped
    // screen DC returns CLR_INVALID even when BitBlt succeeded.
    const unsigned topmost = 0x8;  // WS_EX_TOPMOST
    void *window = CreateWindowExA(topmost, "STATIC", "", 0x90000000u,
                                  16, 16, width, height, 0, 0, 0, 0);
    if (!window) fail(0x401);
    UpdateWindow(window);
    void *dc = GetDC(window);
    if (!dc) fail(0x402);
    void *memory = CreateCompatibleDC(dc);
    void *bitmap = CreateCompatibleBitmap(dc, width, height);
    if (!memory || !bitmap) fail(0x403);
    void *old = SelectObject(memory, bitmap);
    if (!old) fail(0x404);
    write_line("GDI 256 frames, 320 x 192\r\n");
    unsigned start = GetTickCount();
    mark(20, frames);
    for (int i = 0; i < frames; ++i) {
        int x = i & 255, y = (i * 3) & 127;
        if (!PatBlt(memory, 0, 0, width, height, 0x42) ||
            !PatBlt(memory, x, y, 64, 64, 0x00ff0062) ||
            !BitBlt(dc, 0, 0, width, height, memory, 0, 0, 0x00cc0020) ||
            !PatBlt(dc, 0, 0, 12, 12, 0x00550009)) fail(0x405);
        if ((i & 15) == 15 && (!GdiFlush() ||
            GetPixel(memory, x, y) != 0xffffff || GetPixel(memory, 319, 191) != 0 ||
            GetPixel(dc, x + 32, y + 32) != 0xffffff || GetPixel(dc, 0, 0) != 0xffffff))
            fail(0x406);
    }
    mark(21, frames);
    unsigned elapsed = GetTickCount() - start;
    if (!SelectObject(memory, old) || !DeleteObject(bitmap) || !DeleteDC(memory) ||
        !ReleaseDC(window, dc) || !DestroyWindow(window)) fail(0x407);
    report("GDI OK ", frames, elapsed);
}

enum { block = 32768, blocks = 64 };
static __declspec(align(4096)) unsigned data[block / 4];
static __declspec(align(4096)) unsigned copy[block / 4];

static void storage(void)
{
    char path[260];
    unsigned n = GetTempPathA(sizeof(path), path);
    unsigned long long free_bytes;
    if (!n || n > sizeof(path) - 13 || path[n - 1] != '\\' ||
        !GetDiskFreeSpaceExA(path, &free_bytes, 0, 0) || free_bytes < 16 * 1024 * 1024) fail(0x411);
    unsigned id = GetTickCount() ^ GetCurrentProcessId();
    path[n++] = 'R';
    path[n++] = 'S';
    for (unsigned i = 0; i < 6; ++i) path[n++] = "0123456789ABCDEF"[(id >> (i * 4)) & 15];
    path[n++] = '.';
    path[n++] = 'T';
    path[n++] = 'M';
    path[n++] = 'P';
    path[n] = 0;
    /* GENERIC_READ|WRITE, exclusive CREATE_NEW. No cached readback.
       DELETE_ON_CLOSE also applies on process termination after fail(). */
    void *file = CreateFileA(path, 0xc0000000u, 0, 0, 1, 0x24000000, 0);
    if (file == (void *)-1) fail(0x412);
    for (unsigned i = 0; i < block / 4; ++i) data[i] = i * 0x10103u + 0x9821;
    write_line("Disk 2 MiB, 32 KiB blocks\r\n");
    unsigned transferred;
    unsigned start = GetTickCount();
    mark(22, blocks);
    for (unsigned i = 0; i < blocks; ++i) {
        data[0] = i;
        if (!WriteFile(file, data, block, &transferred, 0) || transferred != block) fail(0x413);
    }
    if (!FlushFileBuffers(file)) fail(0x414);
    mark(23, blocks);
    report("Write OK ", block * blocks, GetTickCount() - start);
    if (SetFilePointer(file, 0, 0, 0) != 0) fail(0x415);
    start = GetTickCount();
    mark(24, blocks);
    for (unsigned i = 0; i < blocks; ++i) {
        if (!ReadFile(file, copy, block, &transferred, 0) || transferred != block) fail(0x416);
        data[0] = i;
        for (unsigned j = 0; j < block / 4; ++j)
            if (data[j] != copy[j]) fail(0x417);
    }
    mark(25, blocks);
    unsigned elapsed = GetTickCount() - start;
    if (!CloseHandle(file)) fail(0x418);
    report("Read OK ", block * blocks, elapsed);
}

void mainCRTStartup(void)
{
    processor_masks();
    draw();
    storage();
    mark(26, 0);
    ExitProcess(0);
}
