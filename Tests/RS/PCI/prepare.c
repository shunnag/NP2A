/* Test ONLY. Run in a disposable RS lab VM before switching PCI on.
 * Use this installation's own NEC98 SP4 driver and machine.inf.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>

#include "report.h"

static DWORD query(const char *key, const char *entry, const char *service)
{
    HKEY h;
    DWORD data[16], type, n = sizeof data;
    DWORD e = RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE, &h);
    if (e) return 0x80000000u | e;
    e = RegQueryValueExA(h, entry, NULL, &type, (BYTE *)data, &n);
    RegCloseKey(h);
    if (e) return 0x80000000u | e;
    if (!service) return type == REG_DWORD && n == 4 ? data[0] : ~0u;
    return type == REG_SZ && n == (DWORD)lstrlenA(service) + 1 && !((char *)data)[n-1] &&
           !lstrcmpiA((char *)data, service);
}

#define EARLY "SYSTEM\\CurrentControlSet\\Control\\CriticalDeviceDatabase\\"
#define SERVICES "SYSTEM\\CurrentControlSet\\Services\\"

/* The guest's NEC98 SP4 txtsetup.sif [HardwareIdsDatabase] names both
 * mappings. Until PCI and its C-bus bridge start, IDE is unreachable.
 * Do not change an existing mapping or install a service for another ID. */
static DWORD bus(const char *name, const char *service)
{
    static const char cls[] = "{4D36E97D-E325-11CE-BFC1-08002BE10318}";
    HKEY h;
    DWORD created;
    DWORD e = RegCreateKeyExA(HKEY_LOCAL_MACHINE, name, 0, NULL, 0, KEY_SET_VALUE, NULL, &h, &created);
    if (e) return e;
    if (created == REG_CREATED_NEW_KEY) {
        e = RegSetValueExA(h, "Service", 0, REG_SZ, (const BYTE *)service, lstrlenA(service)+1);
        if (!e) e = RegSetValueExA(h, "ClassGUID", 0, REG_SZ, (const BYTE *)cls, sizeof cls);
    }
    RegCloseKey(h);
    if (e) return e;
    return query(name, "Service", service) == 1 && query(name, "ClassGUID", cls) == 1 ? 0 : 0x10005;
}

static DWORD prepare(void)
{
    static const char service[] = SERVICES "pci";
    static const char root[] = EARLY "*pnp0a03";
    static const char bridge[] = EARLY "pci#ven_1033&dev_0001";
    static char base[MAX_PATH], driver[MAX_PATH], src[MAX_PATH], inf[MAX_PATH];
    OSVERSIONINFOA os;
    SYSTEM_INFO cpu;
    GetSystemInfo(&cpu);
    report(22, cpu.dwNumberOfProcessors);
    if (cpu.dwNumberOfProcessors != 2 || cpu.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_INTEL)
        return 0x10007;
    os.dwOSVersionInfoSize = sizeof os;
    if (!GetVersionExA(&os) || os.dwPlatformId != VER_PLATFORM_WIN32_NT ||
        os.dwMajorVersion != 5 || os.dwMinorVersion != 0 ||
        lstrcmpiA(os.szCSDVersion, "Service Pack 4")) return 0x10001;
    UINT n = GetWindowsDirectoryA(base, MAX_PATH);
    if (!n || n >= MAX_PATH - 60) return 0x10002;
    lstrcatA(lstrcpyA(src, base), "\\ServicePackFiles\\nec98\\pci.sys");
    lstrcatA(lstrcpyA(inf, base), "\\inf\\machine.inf");
    lstrcatA(lstrcpyA(driver, base), "\\System32\\drivers\\pci.sys");
    DWORD start = query(service, "Start", NULL);
    report(9, start);
    report(10, query(root, "Service", "pci"));
    report(13, query(bridge, "Service", "isapnp"));
    report(14, query(EARLY "*pnp0600", "Service", "atapi"));
    if (query(EARLY "*pnp0600", "Service", "atapi") != 1 ||
        query(SERVICES "isapnp", "Start", NULL) != SERVICE_BOOT_START ||
        query(SERVICES "atapi", "Start", NULL) != SERVICE_BOOT_START) return 0x10006;
    if (start != SERVICE_BOOT_START) {
        if (start != SERVICE_DISABLED && start != (0x80000000u | ERROR_FILE_NOT_FOUND)) return 0x10003;
        HINF h = SetupOpenInfFileA(inf, NULL, INF_STYLE_WIN4, NULL);
        if (h == INVALID_HANDLE_VALUE) return GetLastError();
        BOOL installed = CopyFileA(src, driver, TRUE) &&
                         SetupInstallServicesFromInfSectionA(h, "PCI_DRV_ROOT.Services", 0);
        DWORD error = GetLastError();
        SetupCloseInfFile(h);
        if (!installed) return error ? error : 0x10008;
    }
    start = query(service, "Start", NULL);
    report(11, start);
    if (start != SERVICE_BOOT_START || GetFileAttributesA(driver) == INVALID_FILE_ATTRIBUTES)
        return 0x10004;
    DWORD e = bus(root, "pci");
    return e ? e : bus(bridge, "isapnp");
}

void start(void)
{
    if (report(0, 0) != 0x52535631u || report(12, 0) != 0x52535631u) ExitProcess(1);
    DWORD e = prepare();
    if (e) report(1, e);
    report(8, 0);
    if (e) ExitProcess(1);
    Sleep(1500);
    HANDLE token;
    TOKEN_PRIVILEGES t;
    t.PrivilegeCount = 1;
    t.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueA(NULL, SE_SHUTDOWN_NAME, &t.Privileges[0].Luid) &&
        OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token)) {
        AdjustTokenPrivileges(token, FALSE, &t, 0, NULL, NULL);
        CloseHandle(token);
    }
    if (!ExitWindowsEx(EWX_REBOOT, 0)) report(1, GetLastError());
    ExitProcess(0);
}
