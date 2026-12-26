/* Optional maintenance of a disposable NPDISP copy, never the source HDI.
 * Only compiled into NDSET, not into any driver or demo.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <cfgmgr32.h>

// Windows 2000 keeps a software-enumerated display after a change of
// accelerator. Limit this to the exact two display nodes we observed.
// Do not touch a working adapter, a different profile or its driver files.
static BOOL retire_xe10(void)
{
    HDEVINFO set = SetupDiGetClassDevsA(&display, NULL, NULL, 0);
    if (set == INVALID_HANDLE_VALUE) return FALSE;
    SP_DEVINFO_DATA node = {0}, old = {0};
    node.cbSize = sizeof node;
    BOOL active = FALSE, removed = FALSE;
    for (DWORD n = 0; n < 2; ++n) {
        char id[256], service[64], hw[64];
        DWORD kind, size;
        ULONG status, problem;
        if (!SetupDiEnumDeviceInfo(set, n, &node) ||
            !SetupDiGetDeviceInstanceIdA(set, &node, id, sizeof id, NULL) ||
            CM_Get_DevNode_Status(&status, &problem, node.DevInst, 0) != CR_SUCCESS ||
            !SetupDiGetDeviceRegistryPropertyA(set, &node, SPDRP_SERVICE, &kind, (BYTE *)service,
                                               sizeof service, &size) ||
            kind != REG_SZ || !size || size > sizeof service || service[size - 1])
            goto done;
        if (!lstrcmpiA(id, "ROOT\\RS2DLAB\\0000") && !lstrcmpiA(service, "rs2d") && (status & DN_STARTED) &&
            !(status & DN_HAS_PROBLEM) && !problem) {
            active = TRUE;
        } else if (!lstrcmpiA(id, "ROOT\\DISPLAY\\0001") && !lstrcmpiA(service, "cirrus") &&
                   !(status & DN_STARTED) && (status & DN_HAS_PROBLEM) && problem == CM_PROB_FAILED_START) {
            if (SetupDiGetDeviceRegistryPropertyA(set, &node, SPDRP_HARDWAREID, &kind, (BYTE *)hw, sizeof hw,
                                                  &size) ||
                GetLastError() != ERROR_INVALID_DATA)
                goto done;
            old = node;
        }
    }
    if (active && old.cbSize && !SetupDiEnumDeviceInfo(set, 2, &node) &&
        GetLastError() == ERROR_NO_MORE_ITEMS) {
        SP_REMOVEDEVICE_PARAMS p = {0};
        p.ClassInstallHeader.cbSize = sizeof p.ClassInstallHeader;
        p.ClassInstallHeader.InstallFunction = DIF_REMOVE;
        p.Scope = DI_REMOVEDEVICE_GLOBAL;
        removed = SetupDiSetClassInstallParamsA(set, &old, &p.ClassInstallHeader, sizeof p) &&
                  SetupDiCallClassInstaller(DIF_REMOVE, set, &old);
    }
done:
    SetupDiDestroyDeviceInfoList(set);
    return removed;
}
