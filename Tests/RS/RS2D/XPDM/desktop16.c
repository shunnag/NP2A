// Windows 2000 guest test. Use only on test-rs-app-win2000's disposable
// copy. A different desktop depth makes the return from 32-bit exclusive
// mode observable even if both modes have the same resolution.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static BOOL set_depth(void)
{
    static DISPLAY_DEVICEA device;
    static DEVMODEA mode;
    static char primary[32];
    unsigned active = 0;
    for (DWORD i = 0; i < 16; ++i) {
        device.cb = sizeof device;
        if (!EnumDisplayDevicesA(NULL, i, &device, 0)) break;
        if (!(device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
        ++active;
        if ((device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) &&
            !lstrcmpiA(device.DeviceString, "NP2A-RS RS-GPU"))
            lstrcpynA(primary, device.DeviceName, sizeof primary);
    }
    if (active != 1 || !primary[0]) return FALSE;
    mode.dmSize = sizeof mode;
    if (!EnumDisplaySettingsA(primary, ENUM_CURRENT_SETTINGS, &mode) ||
        mode.dmPelsWidth != 1024 || mode.dmPelsHeight != 768) return FALSE;
    if (mode.dmBitsPerPel == 16) return TRUE;
    if (mode.dmBitsPerPel != 32) return FALSE;
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    mode.dmBitsPerPel = 16;
    if (ChangeDisplaySettingsExA(primary, &mode, NULL, CDS_TEST, NULL) != DISP_CHANGE_SUCCESSFUL ||
        ChangeDisplaySettingsExA(primary, &mode, NULL, CDS_UPDATEREGISTRY, NULL) != DISP_CHANGE_SUCCESSFUL)
        return FALSE;
    return EnumDisplaySettingsA(primary, ENUM_CURRENT_SETTINGS, &mode) &&
           mode.dmPelsWidth == 1024 && mode.dmPelsHeight == 768 && mode.dmBitsPerPel == 16;
}

void start(void)
{
    if (set_depth()) ExitProcess(0);
    MessageBoxA(NULL, "Expected a single RS-GPU desktop at 1024 x 768, 16 or 32 bit.",
                "RS-GPU display test", MB_OK | MB_ICONERROR);
    ExitProcess(1);
}
