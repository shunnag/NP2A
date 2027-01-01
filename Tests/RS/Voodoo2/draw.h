/* Guest harness for RSV2.SYS. Never shipped in the Mac application.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <winioctl.h>
#include <newdev.h>
#include "probe.h"
#include "motion.h"

static HANDLE device[2];
static WORD rows[V2_HEIGHT / 2][V2_WIDTH];
static WORD frame[V2_HEIGHT][V2_WIDTH];

static void fail(unsigned line)
{
    DWORD e = GetLastError();
    report(17, line);
    report(1, e ? e : ~0u);
    report(8, 0);
    ExitProcess(1);
}
#define EXPECT(x) do { if (!(x)) fail(__LINE__); } while (0)

static void request(HANDLE dev, DWORD code, void *out, DWORD n)
{
    DWORD done = 0;
    EXPECT(DeviceIoControl(dev, code, NULL, 0, out, n, &done, NULL) && done == n);
}

static void open_devices(void)
{
    HDEVINFO set = SetupDiGetClassDevsA(&v2LabInterface, NULL, NULL,
                                         DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    EXPECT(set != INVALID_HANDLE_VALUE);
    SP_DEVICE_INTERFACE_DATA info;
    info.cbSize = sizeof info;
    for (unsigned i = 0; i < 2; i++) {
        static DWORD buffer[256];
        PSP_DEVICE_INTERFACE_DETAIL_DATA_A detail = (void *)buffer;
        detail->cbSize = sizeof *detail;
        EXPECT(SetupDiEnumDeviceInterfaces(set, NULL, &v2LabInterface, i, &info));
        EXPECT(SetupDiGetDeviceInterfaceDetailA(set, &info, detail, sizeof buffer, NULL, NULL));
        HANDLE h = CreateFileA(detail->DevicePath, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        EXPECT(h != INVALID_HANDLE_VALUE);
        DWORD role;
        request(h, V2_TEST_ID, &role, sizeof role);
        EXPECT(role < 2 && !device[role]);
        device[role] = h;
    }
    SetupDiDestroyDeviceInfoList(set);
}

static DWORD checksum(void)
{
    DWORD table[256];
    for (DWORD i = 0; i < 256; ++i) {
        DWORD c = i;
        for (unsigned j = 0; j < 8; ++j) c = (c >> 1) ^ ((c & 1) ? 0xedb88320UL : 0);
        table[i] = c;
    }
    DWORD c = ~0UL;
    const BYTE *p = (const BYTE *)frame;
    for (unsigned i = 0; i < sizeof frame; ++i) c = (c >> 8) ^ table[(c ^ p[i]) & 255];
    return ~c;
}

static void text(HDC dc, int x, int y, int height, COLORREF color, const char *face, const char *msg)
{
    HFONT font = CreateFontA(-height, 0, 0, 0, height >= 20 ? FW_BOLD : FW_NORMAL,
                            0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            NONANTIALIASED_QUALITY, DEFAULT_PITCH, face);
    EXPECT(font);
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    EXPECT(TextOutA(dc, x, y, msg, lstrlenA(msg)));
    SelectObject(dc, old);
    DeleteObject(font);
}

#ifdef V2_GLIDE
extern int glide_frame(const Projection *, unsigned *);

static void submit_triangles(unsigned pass)
{
    static Projection points[ORBIT_POINTS];
    static unsigned list[SUBMIT_WORDS];
    DWORD done;
    request(device[0], V2_POINTS, points, sizeof points);
    EXPECT(glide_frame(points, list));
    if (pass == 4) {
        report(32, list[0]);
        /* Negative controls: neither a truncated list nor one differing
           only in the last coordinate may consume a pose or queue data. */
        EXPECT(!DeviceIoControl(device[0], V2_NEXT, list, sizeof list - 4, NULL, 0, &done, NULL) &&
               GetLastError() == ERROR_INVALID_PARAMETER);
        list[SUBMIT_WORDS - 1] ^= 1;
        EXPECT(!DeviceIoControl(device[0], V2_NEXT, list, sizeof list, NULL, 0, &done, NULL) &&
               GetLastError() == ERROR_INVALID_PARAMETER);
        list[SUBMIT_WORDS - 1] ^= 1;
    }
    EXPECT(DeviceIoControl(device[0], V2_NEXT, list, sizeof list, NULL, 0, &done, NULL) && !done);
}
#endif

static void paint(unsigned pass)
{
    if (pass < 4) request(device[0], V2_PAINT, NULL, 0);
#ifdef V2_GLIDE
    else submit_triangles(pass);
#else
    else request(device[0], V2_NEXT, NULL, 0);
#endif
    DWORD status = 0;
    for (unsigned i = 0; i < 100; ++i) {
        request(device[0], V2_READY, &status, sizeof status);
        if (!(status & 0x70000000)) break;
        Sleep(pass < 4 ? 20 : 1);
    }
    EXPECT((status & 0x70000c00) == (pass & 1 ? 0u : 0x400u));
}

static DWORD render(unsigned pass)
{
    paint(pass);
    report(33, pass);
    DWORD start = GetTickCount();
    for (unsigned i = 0; i < 2; ++i) {
        request(device[i], V2_READ_ROWS, rows, sizeof rows);
        for (unsigned y = 0; y < V2_HEIGHT / 2; ++y)
            for (unsigned x = 0; x < V2_WIDTH; ++x) frame[2*y+i][x] = rows[y][x];
    }
    report(34, GetTickCount()-start);
    return checksum();
}

static void banner(HDC dc, unsigned pass, DWORD crc)
{
    SYSTEM_INFO cpu;
    OSVERSIONINFOA os;
    GetSystemInfo(&cpu);
    os.dwOSVersionInfoSize = sizeof os;
    EXPECT(GetVersionExA(&os) && os.dwMajorVersion == 5 && os.dwMinorVersion == 0);
    static char line[192];
    HBRUSH panel = CreateSolidBrush(RGB(3, 14, 30));
    RECT bounds = {0, 0, V2_WIDTH, 72};
    FillRect(dc, &bounds, panel);
    DeleteObject(panel);
    SetBkMode(dc, TRANSPARENT);
    text(dc, 20, 10, 22, RGB(240,248,255), "Tahoma",
         pass == 1 ? "NP2A-RS   /   Voodoo2 SLI   /   Z16" : "NP2A-RS   /   Voodoo2 SLI");
    wsprintfA(line, "Windows 2000 %s   /   %lu CPUs   /   RSV2.SYS test", os.szCSDVersion, cpu.dwNumberOfProcessors);
    text(dc, 21, 42, 14, RGB(174,201,230), "Tahoma", line);
    for (unsigned i = 0; i < 2; ++i) {
        unsigned slot = addresses[i] >> 16;
        wsprintfA(line, "00:%02X.0   %s", slot, slot == 12 ? "EVEN" : "ODD");
        text(dc, 465, 15 + i*23, 15, slot == 12 ? RGB(64,207,251) : RGB(255,131,74), "Lucida Console", line);
    }
    wsprintfA(line, "%u x %u   RGB565", V2_WIDTH, V2_HEIGHT);
    text(dc, 623, 15, 15, RGB(240,248,255), "Lucida Console", line);
    wsprintfA(line, "CRC32    %08lX", crc);
    text(dc, 623, 38, 15, RGB(177,208,232), "Lucida Console", line);
    GdiFlush();
}

static void present(void)
{
    EXPECT(GetSystemMetrics(SM_CXSCREEN) == V2_WIDTH && GetSystemMetrics(SM_CYSCREEN) == V2_HEIGHT);
    HWND w = CreateWindowExA(WS_EX_TOPMOST, "STATIC", "RSV2", WS_POPUP | WS_VISIBLE,
                             0, 0, V2_WIDTH, V2_HEIGHT, NULL, NULL, GetModuleHandleA(NULL), NULL);
    EXPECT(w);
    SetForegroundWindow(w);
    UpdateWindow(w);
    ShowCursor(FALSE);
    HDC dc = GetDC(w);
    EXPECT(dc && GetDeviceCaps(dc, BITSPIXEL) == 16);
    static struct { BITMAPINFOHEADER header; DWORD masks[3]; } bi;
    bi.header.biSize = sizeof bi.header;
    bi.header.biWidth = V2_WIDTH;
    bi.header.biHeight = -V2_HEIGHT;
    bi.header.biPlanes = 1;
    bi.header.biBitCount = 16;
    bi.header.biCompression = BI_BITFIELDS;
    bi.masks[0] = 0xf800;
    bi.masks[1] = 0x07e0;
    bi.masks[2] = 0x001f;
    DWORD first = 0;
    for (unsigned pass = 0; pass < 3; ++pass) {
        DWORD crc = render(pass);
        if (pass == 0) first = crc;
        else EXPECT(pass == 1 ? crc != first : crc == first);
        EXPECT(SetDIBitsToDevice(dc, 0, 0, V2_WIDTH, V2_HEIGHT, 0, 0, 0, V2_HEIGHT,
                                 frame, (const BITMAPINFO *)&bi, DIB_RGB_COLORS) == V2_HEIGHT);
        GdiFlush();
        /* First compare every pixel. Annotate only the second scene
           and the restoration of the untouched first buffer. */
        report(23 + pass, crc);
        Sleep(3000);
        if (!pass) continue;
        banner(dc, pass, crc);
        report(25 + pass, crc);
        Sleep(3000);
    }
    /* The Windows display stays in the same mode. Switch the output
       cable for the fourth image. Neither LFB readback nor GDI here. */
    request(device[1], V2_WIDE, NULL, 0);
    request(device[0], V2_WIDE, NULL, 0);
    request(device[1], V2_JOIN, NULL, 0);
    paint(3);
    request(device[0], V2_SHOW, NULL, 0);
    Sleep(3000);
    report(28, ORBIT_FRAMES);
    DWORD start = GetTickCount();
    for (unsigned i = 0; i < ORBIT_FRAMES; ++i) paint(4+i);
    report(29, GetTickCount()-start);
    Sleep(250);
    EXPECT(GetSystemMetrics(SM_CXSCREEN) == V2_WIDTH && GetSystemMetrics(SM_CYSCREEN) == V2_HEIGHT);
    request(device[0], V2_HIDE, NULL, 0);
    Sleep(3000);
    ReleaseDC(w, dc);
    ShowCursor(TRUE);
    DestroyWindow(w);
}

static void draw(void)
{
    BOOL restart = FALSE;
    EXPECT(UpdateDriverForPlugAndPlayDevicesA(NULL, "PCI\\VEN_121A&DEV_0002&SUBSYS_5253121A",
                                               "A:\\RSV2.INF", 0, &restart));
    report(18, restart);
    EXPECT(!restart && enumerate(1) == 2);
    EXPECT((statuses[0] & statuses[1] & DN_STARTED) != 0);
    open_devices();
    request(device[0], V2_SETUP, NULL, 0);
    request(device[1], V2_SETUP, NULL, 0);
    present();
    for (unsigned i = 0; i < 2; ++i) CloseHandle(device[i]);
}
