/* Ask the guest to build a compatible-driver list. The test floppy has
 * the two original INF files and our probe only. No vendor binaries,
 * installer, selected driver, class installation or registry edits.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifdef V2_DRAW
#error Keep matching separate from installing RSV2
#endif

#define INF_CHECK(x) do { if (!(x)) { \
    DWORD error = GetLastError(); report(31, __LINE__); report(1, error); \
    report(8, 0); ExitProcess(1); \
} } while (0)

static unsigned candidates(const char *id, const char *path, const char *class_name)
{
    static SP_DEVINSTALL_PARAMS_A params;
    static SP_DRVINFO_DATA_A driver;
    static union {
        SP_DRVINFO_DETAIL_DATA_A info;
        BYTE bytes[4096];
    } detail;
    GUID guid;
    char name[MAX_CLASS_NAME_LEN];
    INF_CHECK(SetupDiGetINFClassA(path, &guid, name, sizeof(name), NULL));
    INF_CHECK(!lstrcmpiA(name, class_name));
    // Use a fresh set for each INF. SetupDiBuildDriverInfoList may
    // update the device's class in the caller's device information set.
    HDEVINFO set = SetupDiCreateDeviceInfoList(NULL, NULL);
    INF_CHECK(set != INVALID_HANDLE_VALUE);
    SP_DEVINFO_DATA dev;
    dev.cbSize = sizeof(dev);
    INF_CHECK(SetupDiOpenDeviceInfoA(set, id, NULL, 0, &dev));
    params.cbSize = sizeof(params);
    INF_CHECK(SetupDiGetDeviceInstallParamsA(set, &dev, &params));
    params.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
    lstrcpynA(params.DriverPath, path, MAX_PATH);
    INF_CHECK(SetupDiSetDeviceInstallParamsA(set, &dev, &params));
    INF_CHECK(SetupDiBuildDriverInfoList(set, &dev, SPDIT_COMPATDRIVER));
    unsigned n = 0;
    driver.cbSize = sizeof(driver);
    while (SetupDiEnumDriverInfoA(set, &dev, SPDIT_COMPATDRIVER, n, &driver)) {
        detail.info.cbSize = sizeof(detail.info);
        INF_CHECK(SetupDiGetDriverInfoDetailA(set, &dev, &driver, &detail.info, sizeof(detail), NULL));
        INF_CHECK(!lstrcmpiA(detail.info.InfFileName, path));
        INF_CHECK(same(detail.info.HardwareID, "PCI\\VEN_121A&DEV_0002"));
        INF_CHECK(++n <= 255);
    }
    INF_CHECK(GetLastError() == ERROR_NO_MORE_ITEMS);
    INF_CHECK(SetupDiDestroyDriverInfoList(set, &dev, SPDIT_COMPATDRIVER));
    INF_CHECK(SetupDiDestroyDeviceInfoList(set));
    return n;
}

static void match_drivers(const char *id, DWORD address)
{
    unsigned a = candidates(id, "A:\\VOODOO2.INF", "MEDIA");
    unsigned b = candidates(id, "A:\\GAVDBW2K.INF", "Display");
    report(30, address | (a << 8) | b);
}
#undef INF_CHECK
