/* Offer an upgrade only on a known, active RS desktop. This never
 * creates a second root adapter or changes the driver-signing policy.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <winver.h>

static DWORD revision(const char *path)
{
    static DWORD info[4096];
    DWORD unused = 0, bytes = GetFileVersionInfoSizeA(path, &unused);
    VS_FIXEDFILEINFO *v = NULL;
    UINT size;
    if (!bytes || bytes > sizeof info || !GetFileVersionInfoA(path, 0, bytes, info) ||
        !VerQueryValueA(info, "\\", (void **)&v, &size) || !v || size < sizeof(*v) ||
        v->dwSignature != VS_FFI_SIGNATURE || HIWORD(v->dwFileVersionMS) || LOWORD(v->dwFileVersionLS))
        stop(L"ドライバのバージョンを取得できません。ファイルは変更していません。");
    return MAKELONG(HIWORD(v->dwFileVersionLS), LOWORD(v->dwFileVersionMS));
}

static DWORD installed_version(void)
{
    static char path[MAX_PATH];
    const char *file[] = {"\\drivers\\RS3D.SYS", "\\drivers\\RS2D.SYS", "\\RS2D.DLL"};
    UINT n = GetSystemDirectoryA(path, sizeof path);
    if (!n || n > sizeof path - 32) stop(L"Windows のシステムフォルダを確認できません。");
    DWORD current = 0;
    for (unsigned i = 0; i < 3; ++i) {
        lstrcpyA(path + n, file[i]);
        DWORD value = revision(path);
        if (i && value != current)
            stop(L"ドライバの版が揃っていません。更新途中なら Windows を再起動してください。");
        current = value;
    }
    return current;
}

static void check_root(void)
{
    HDEVINFO set = SetupDiGetClassDevsA(&display, NULL, NULL, 0);
    if (set == INVALID_HANDLE_VALUE) stop(L"ディスプレイの一覧を取得できません。");
    SP_DEVINFO_DATA dev = {.cbSize = sizeof dev};
    unsigned matches = 0;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        if (has_id(set, &dev, "Root\\NPDISP2000"))
            stop(L"別の NPDISP ドライバがあるため更新できません。");
        if (!has_id(set, &dev, screen)) continue;
        char service[256];
        DWORD kind, size;
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_SERVICE, &kind, (BYTE *)service,
                                               sizeof service, &size) ||
            kind != REG_SZ || !size || size > sizeof service || service[size - 1] || lstrcmpiA(service, "rs2d"))
            stop(L"NP2A-RS 用の表示ドライバを確認できません。");
        ++matches;
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS || !SetupDiDestroyDeviceInfoList(set) || matches != 1)
        stop(L"更新には NP2A-RS 用の表示アダプタが 1 台必要です。");
}

static BOOL offer_update(void)
{
    DISPLAY_DEVICEA device;
    enum { other, dx7, dx8, tl, current } source = other;
    unsigned active = 0;
    for (DWORD i = 0; i < 16; ++i) {
        device.cb = sizeof device;
        if (!EnumDisplayDevicesA(NULL, i, &device, 0)) break;
        if (!(device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
        ++active;
        if (!(device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)) continue;
        if (!lstrcmpiA(device.DeviceString, "NP2A-RS NPDISP + Direct3D 7")) source = dx7;
        if (!lstrcmpiA(device.DeviceString, "NP2A-RS NPDISP + Direct3D 8")) source = dx8;
        if (!lstrcmpiA(device.DeviceString, "NP2A-RS NPDISP + Direct3D 8 TL")) source = tl;
        if (!lstrcmpiA(device.DeviceString, adapter)) source = current;
    }
    if (source == other) return FALSE;
    if (active != 1) stop(L"NPDISP だけを有効にして再起動してください。");
    DWORD old = installed_version();
#ifdef RS_XPDM_PS
    const DWORD target = 0x60002;
#define RS_INSTALL_VER L"0.6.2"
#elif defined(RS_XPDM_VS)
    const DWORD target = 0x60001;
#define RS_INSTALL_VER L"0.6.1"
#elif defined(RS_XPDM_DDI8)
    const DWORD target = 0x60000;
#define RS_INSTALL_VER L"0.6.0"
#else
    const DWORD target = 0x5000b;
#define RS_INSTALL_VER L"0.5.11"
    if (source == current && old < target) source = tl;
#endif
    if (old == target && source == current) return FALSE;
    if (!((old == 0x40000 && source == dx7) || (old == 0x50000 && source == dx8) ||
          (old >= 0x60000 && old < target && source == current) ||
          ((old >= 0x50001 && old <= 0x5000b && old < target) && source == tl)))
        stop(L"このドライバからは更新できません。導入済みの版を確認してください。");
    check_root();
    unsigned count = boards(TRUE);
    check_media();
    if (revision("A:\\RS3D.SYS") != target || revision("A:\\RS2D.SYS") != target ||
        revision("A:\\RS2D.DLL") != target)
        stop(L"このディスクに必要な " RS_INSTALL_VER L" のドライバが揃っていません。");
    static WCHAR question[320];
    wsprintfW(question, L"Voodoo2 × %u と NPDISP を 0.%u.%u から " RS_INSTALL_VER L" に更新しますか？\n\n"
                       L"未署名の実験用ドライバです。元の仮想 HDD を残し、必ず検証用の複製で実行してください。\n"
                       L"DirectX 8.1b の導入と、更新後の再起動が必要です。",
              count, (unsigned)HIWORD(old), (unsigned)LOWORD(old));
    confirm(question);
    // All releases share hardware IDs and may have the same INF date.
    // Match the exact RS devices above and only allow the known upgrades.
    BOOL restart = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesA(NULL, board, "A:\\RS3D.INF", INSTALLFLAG_FORCE, &restart) ||
        !UpdateDriverForPlugAndPlayDevicesA(NULL, screen, "A:\\RS2D.INF", INSTALLFLAG_FORCE, &restart))
        stop(L"ドライバの更新を完了できません。Windows を終了し、更新前の複製からやり直してください。");
    MessageBoxW(NULL, L"次の起動から新しいドライバを使います。\nフロッピーを取り出し、画面は NPDISP のまま"
                      L" Windows を再起動してください。\n再起動後にもう一度 A:\\RSSETUP.EXE を実行してください。",
                title, MB_ICONINFORMATION);
    return TRUE;
}
