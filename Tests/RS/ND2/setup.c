/* Only built into a disposable test floppy. Install the user's original
 * NPDISP 0.3 or 0.4 driver or a separately compiled RS2D test, then verify one
 * primary monitor after another cold boot. The driver policy is unchanged.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <newdev.h>
#include <setupapi.h>
#define RS_TRIAL_DISPLAY 1
#include "../Mouse/trial.h"

static const GUID display = {0x4d36e968, 0xe325, 0x11ce, {0xbf,0xc1,0x08,0x00,0x2b,0xe1,0x03,0x18}};
#ifdef RS2D_LAB
#define DEVICE_ID "RS2DLAB"
static const char inf[] = "A:\\RS2D.INF";
#ifdef RS_XPDM_LAB
static const char name[] = "NP2A-RS NPDISP + Direct3D 7";
#else
static const char name[] = "NP2A-RS 2D Display Lab";
#endif
#else
#define DEVICE_ID "NPDISP2000"
static const char inf[] = "A:\\NPDISP.INF";
static const char name[] = "Neko Project 21/W Display Adapter";
#endif
static const char hardware[] = "Root\\" DEVICE_ID "\0";
static DISPLAY_DEVICEA devices[8];

static void error(unsigned line)
{
    DWORD reason = GetLastError();
    report(13, line);
    report(14, reason);
    ExitProcess(1);
}
#define CHECK(x) do { if (!(x)) error(__LINE__); } while (0)

#if defined(RS_XPDM_LAB) && defined(RS_RETIRE_XE10)
#include "../RS2D/XPDM/retire.inc"
#endif

static void install(void)
{
    /* A second root instance would leave multiple indistinguishable
       monitors. Also check disconnected devices, not only the current one. */
    HDEVINFO list = SetupDiGetClassDevsA(&display, NULL, NULL, 0);
    CHECK(list != INVALID_HANDLE_VALUE);
    SP_DEVINFO_DATA d;
    d.cbSize = sizeof(d);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(list, i, &d); ++i) {
        static char ids[4096];
        DWORD type, size;
        if (!SetupDiGetDeviceRegistryPropertyA(list, &d, SPDRP_HARDWAREID, &type,
                                                (BYTE *)ids, sizeof(ids), &size)) {
            CHECK(GetLastError() == ERROR_INVALID_DATA);
            continue;
        }
        CHECK(type == REG_MULTI_SZ && size >= 2 && !ids[size-2] && !ids[size-1]);
        for (char *p = ids; *p; p += lstrlenA(p)+1) {
            CHECK(lstrcmpiA(p, "Root\\NPDISP2000") && lstrcmpiA(p, "Root\\RS2DLAB"));
        }
    }
    CHECK(GetLastError() == ERROR_NO_MORE_ITEMS);
    CHECK(SetupDiDestroyDeviceInfoList(list));
    list = SetupDiCreateDeviceInfoList(&display, NULL);
    CHECK(list != INVALID_HANDLE_VALUE);
    CHECK(SetupDiCreateDeviceInfoA(list, DEVICE_ID, &display, NULL, NULL, DICD_GENERATE_ID, &d));
    CHECK(SetupDiSetDeviceRegistryPropertyA(list, &d, SPDRP_HARDWAREID,
                                           (const BYTE *)hardware, sizeof(hardware)));
    CHECK(SetupDiCallClassInstaller(DIF_REGISTERDEVICE, list, &d));
    BOOL restart = FALSE;
    CHECK(UpdateDriverForPlugAndPlayDevicesA(NULL, hardware, inf, 0, &restart));
    CHECK(SetupDiDestroyDeviceInfoList(list));
}

static void monitor(BOOL set)
{
    unsigned selected = 8, count = 0, active = 0;
    for (; count < 8; ++count) {
        DISPLAY_DEVICEA *d = devices+count;
        d->cb = sizeof(*d);
        if (!EnumDisplayDevicesA(NULL, count, d, 0)) break;
        if (d->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ++active;
        if (!lstrcmpiA(d->DeviceString, name)) {
            CHECK(selected == 8);
            selected = count;
        }
    }
    CHECK(count < 8 && selected < count);
    DISPLAY_DEVICEA *primary = devices+selected;
    static DEVMODEA mode;
    mode.dmSize = sizeof(mode);
    if (!set) {
        CHECK(active == 1 && (primary->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) &&
              (primary->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP));
        CHECK(EnumDisplaySettingsA(primary->DeviceName, ENUM_CURRENT_SETTINGS, &mode));
        CHECK(mode.dmPelsWidth == 1024 && mode.dmPelsHeight == 768 && mode.dmBitsPerPel == 32 &&
              !mode.dmPosition.x && !mode.dmPosition.y);
        return;
    }
    for (DWORD n = 0; ; ++n) {
        CHECK(EnumDisplaySettingsA(primary->DeviceName, n, &mode));
        if (mode.dmPelsWidth == 1024 && mode.dmPelsHeight == 768 && mode.dmBitsPerPel == 32) break;
    }
    mode.dmPosition.x = mode.dmPosition.y = 0;
    mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    DWORD flags = CDS_UPDATEREGISTRY | CDS_NORESET;
    CHECK(ChangeDisplaySettingsExA(primary->DeviceName, &mode, NULL, flags | CDS_SET_PRIMARY, NULL) >= 0);
    for (unsigned i = 0; i < count; ++i) {
        DISPLAY_DEVICEA *d = devices+i;
        if (i == selected || !(d->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
        static DEVMODEA detach;
        detach.dmSize = sizeof(detach);
        detach.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
        CHECK(ChangeDisplaySettingsExA(d->DeviceName, &detach, NULL, flags, NULL) >= 0);
    }
    CHECK(ChangeDisplaySettingsExA(NULL, NULL, NULL, 0, NULL) >= 0);
}

void start(void)
{
    if (!rs_trial_machine()) ExitProcess(2);
    const char *s = GetCommandLineA();
    while (*s && *s != ' ') ++s;
    while (*s == ' ') ++s;
    unsigned step = *s == 'i' ? 1 : *s == 'm' ? 2 : *s == 'v' ? 3 : 0;
    CHECK(step && !s[1]);
    report(12, step);
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    OSVERSIONINFOA version;
    version.dwOSVersionInfoSize = sizeof(version);
    CHECK(info.dwNumberOfProcessors == 2 && GetVersionExA(&version) &&
          version.dwMajorVersion == 5 && version.dwMinorVersion == 0 && version.dwBuildNumber == 2195);
    if (step == 1) {
#ifdef RS_XPDM_LAB
        if (RS_XPDM_CARDS) {
            BOOL reboot = FALSE;
            CHECK(UpdateDriverForPlugAndPlayDevicesA(NULL, "PCI\\VEN_121A&DEV_0002&SUBSYS_5253121A",
                                                      "A:\\RS3D.INF", 0, &reboot));
            CHECK(!reboot);
        }
#endif
        install();
    }
    else monitor(step == 2);
#if defined(RS_XPDM_LAB) && defined(RS_RETIRE_XE10)
    if (step == 2) report(72, retire_xe10());
#endif
    report(15, step);
    if (step < 3) rs_trial_restart();
    ExitProcess(0);
}
