/* RSPCI. List present 3dfx boards via Windows Plug and Play. The diagnostic
 * uses read-only SetupAPI queries unless built for the separate WDM test.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>

#include "report.h"

static DWORD number(HDEVINFO set, SP_DEVINFO_DATA *dev, DWORD key)
{
    DWORD n, type, size;
    if (SetupDiGetDeviceRegistryPropertyA(set, dev, key, &type, (PBYTE)&n, sizeof n, &size)
        && type == REG_DWORD && size == sizeof n) return n;
    return ~0UL;
}

static int same(const char *id, const char *prefix)
{
    while (*prefix) {
        char c = *id++;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c != *prefix++) return 0;
    }
    return !*id || *id == '&' || *id == '\\';
}

static DWORD addresses[2], statuses[2];

#ifdef V2_MATCH
#include "match.h"
#endif

static unsigned enumerate(unsigned stage)
{
    HDEVINFO set;
    SP_DEVINFO_DATA dev;
    static char id[MAX_DEVICE_ID_LEN];
    unsigned boards = 0, i = 0;
    report(15, stage);
    set = SetupDiGetClassDevsA(NULL, "PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) {
        report(1, GetLastError());
        ExitProcess(1);
    }
    dev.cbSize = sizeof dev;
    for (; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        ULONG status, problem;
        int v2;
        if (!SetupDiGetDeviceInstanceIdA(set, &dev, id, sizeof id, NULL)) {
            report(1, GetLastError());
            break;
        }
        if (same(id, "PCI\\VEN_1033&DEV_0001")) {
            char service[64];
            DWORD type, n;
            unsigned ok = CM_Get_DevNode_Status(&status, &problem, dev.DevInst, 0) == CR_SUCCESS &&
                          (status & DN_STARTED) && !problem;
            if (SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_SERVICE, &type, (BYTE *)service,
                                                  sizeof service, &n) && type == REG_SZ &&
                n == sizeof "isapnp" && !service[n - 1] && !lstrcmpiA(service, "isapnp")) ok |= 2;
            report(19, ok);
        }
        v2 = same(id, "PCI\\VEN_121A&DEV_0002");
        if (!v2 && !same(id, "PCI\\VEN_121A&DEV_0003")) continue;
        report(2, v2 ? 2 : 3);
        report(3, number(set, &dev, SPDRP_BUSNUMBER));
        DWORD address = number(set, &dev, SPDRP_ADDRESS);
        report(4, address);
        if (boards < 2) {
            addresses[boards] = address;
            statuses[boards] = 0;
        }
        if (CM_Get_DevNode_Status(&status, &problem, dev.DevInst, 0) == CR_SUCCESS) {
            report(5, status);
            report(6, problem);
            if (!problem && boards < 2) statuses[boards] = status;
        }
#ifdef V2_MATCH
        match_drivers(id, address);
#endif
        ++boards;
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS) report(1, GetLastError());
    SetupDiDestroyDeviceInfoList(set);
    report(7, i);
    return boards;
}

#ifdef V2_DIRECTX
#include "directx.h"
#endif
#ifdef V2_RS3D_SETUP
#include "rs3d-install.h"
#include "restart.h"
#endif
#ifdef V2_RS3D
#include "rs3d-guest.h"
#endif
#ifdef V2_DRAW
#include "draw.h"
#endif

void start(void)
{
    if (report(0, 0) != 0x52535631u) ExitProcess(1);
    SYSTEM_INFO cpu;
    GetSystemInfo(&cpu);
    report(22, cpu.dwNumberOfProcessors);
    unsigned boards = enumerate(0);
#ifdef V2_DRAW
    if (boards != 2 || report(16, 0) != 0x52535631u) ExitProcess(1);
    draw();
#endif
#ifdef V2_RS3D
    rs3d_test(boards);
#endif
#ifdef V2_DIRECTX
    rs_directx();
#endif
#ifdef V2_RS3D_SETUP
    install_rs3d(boards);
#endif
    report(8, boards);
#ifdef V2_RS3D_SETUP
    restart_guest();
#endif
    ExitProcess(0);
}
