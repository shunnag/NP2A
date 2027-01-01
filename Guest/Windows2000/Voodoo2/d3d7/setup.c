/* Optional interactive installer for a private NP2A-RS Windows 2000 clone.
 * No command-line mode, automatic restart, registry policy or third-party files.
 * Copyright (c) 2026 shunnag. MIT license (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <newdev.h>
#include <setupapi.h>

#ifdef RS_XPDM_GPU
static const WCHAR title[] = L"NP2A-RS  •  RS-GPU";
static const char adapter[] = "NP2A-RS RS-GPU";
#define DEMO L"A:\\RSDX8.EXE /ps で表示を確認できます。"
#elif defined(RS_XPDM_TL)
#ifdef RS_XPDM_DDI8
static const WCHAR title[] = L"NP2A-RS  •  Direct3D 8 DDI";
static const char adapter[] = "NP2A-RS NPDISP + Direct3D 8 DDI";
#else
static const WCHAR title[] = L"NP2A-RS  •  Direct3D 8 TL";
static const char adapter[] = "NP2A-RS NPDISP + Direct3D 8 TL";
#endif
#define DEMO L"2 枚では A:\\RSDX8.EXE /dual、1 枚では A:\\RSDX8.EXE /dual800 で動作を確認できます。"
#elif defined(RS_XPDM_DX8)
static const WCHAR title[] = L"NP2A-RS  •  Direct3D 8";
static const char adapter[] = "NP2A-RS NPDISP + Direct3D 8";
#define DEMO L"2 枚では A:\\RSDX8.EXE、1 枚では A:\\RSDX8.EXE /800 で動作を確認できます。"
#else
static const WCHAR title[] = L"NP2A-RS  •  Direct3D 7";
static const char adapter[] = "NP2A-RS NPDISP + Direct3D 7";
#define DEMO L"A:\\RSHAL.EXE でデモを開けます。"
#endif
#ifndef RS_XPDM_GPU
static const char board[] = "PCI\\VEN_121A&DEV_0002&SUBSYS_5253121A";
#endif
static const char screen[] = "Root\\RS2DLAB\0";
static const GUID display = {0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

static _Noreturn void stop(const WCHAR *message)
{
    MessageBoxW(NULL, message, title, MB_ICONEXCLAMATION);
    ExitProcess(1);
}

static void confirm(const WCHAR *question)
{
    if (MessageBoxW(NULL, question, title, MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
        ExitProcess(0);
}

// Query only the hardware IDs. The generic 121a:0002 PCI ID also matches
// real 3dfx boards. A compatible ID alone must never enable installation.
static BOOL has_id(HDEVINFO list, SP_DEVINFO_DATA *dev, const char *id)
{
    static char ids[4096];
    DWORD kind, bytes;
    if (!SetupDiGetDeviceRegistryPropertyA(list, dev, SPDRP_HARDWAREID, &kind, (BYTE *)ids, sizeof ids,
                                           &bytes)) {
        if (GetLastError() == ERROR_INVALID_DATA) return FALSE;
        stop(L"ハードウェア ID を取得できません。");
    }
    if (kind != REG_MULTI_SZ || bytes < 2 || bytes > sizeof ids || ids[bytes - 2] || ids[bytes - 1])
        stop(L"ハードウェア ID を確認できません。");
    for (const char *p = ids; *p; p += lstrlenA(p) + 1)
        if (!lstrcmpiA(id, p)) return TRUE;
    return FALSE;
}

#ifndef RS_XPDM_GPU
static unsigned boards(BOOL installed)
{
    HDEVINFO set = SetupDiGetClassDevsA(NULL, "PCI", NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) stop(L"PCI デバイスを取得できません。");
    SP_DEVINFO_DATA dev = {.cbSize = sizeof dev};
    unsigned count = 0;
    for (DWORD n = 0; SetupDiEnumDeviceInfo(set, n, &dev); ++n) {
        if (!has_id(set, &dev, board)) continue;
        char service[256];
        DWORD kind, bytes;
        if (SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_SERVICE, &kind, (BYTE *)service,
                                              sizeof service, &bytes)) {
            if (!installed || kind != REG_SZ || !bytes || bytes > sizeof service || service[bytes - 1] ||
                lstrcmpiA(service, "RS3D"))
                stop(L"このカードにはドライバが登録済みです。\n新規導入用の複製を使ってください。");
        } else if (installed || GetLastError() != ERROR_INVALID_DATA)
            stop(L"PCI ドライバの状態を確認できません。");
        ++count;
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS || !SetupDiDestroyDeviceInfoList(set) || !count || count > 2)
        stop(L"NP2A-RS の仮想 Voodoo2 を 1 枚または 2 枚取り付けてください。");
    return count;
}

#endif

static void check_display(void)
{
    // Include inactive root devices so we cannot create a duplicate.
    HDEVINFO set = SetupDiGetClassDevsA(&display, NULL, NULL, 0);
    if (set == INVALID_HANDLE_VALUE) stop(L"ディスプレイの一覧を取得できません。");
    SP_DEVINFO_DATA dev = {.cbSize = sizeof dev};
    for (DWORD n = 0; SetupDiEnumDeviceInfo(set, n, &dev); ++n)
        if (has_id(set, &dev, screen) || has_id(set, &dev, "Root\\NPDISP2000"))
            stop(L"NPDISP は既に登録されています。\n導入直後なら Windows を終了し、画面を NPDISP "
                 L"に変更してください。");
    if (GetLastError() != ERROR_NO_MORE_ITEMS || !SetupDiDestroyDeviceInfoList(set))
        stop(L"ディスプレイの状態を確認できません。");
}

static BOOL install_display(void)
{
    SP_DEVINFO_DATA dev = {.cbSize = sizeof dev};
    HDEVINFO set = SetupDiCreateDeviceInfoList(&display, NULL);
    if (set == INVALID_HANDLE_VALUE) return FALSE;
    BOOL ok =
        SetupDiCreateDeviceInfoA(set, "RS2DLAB", &display, NULL, NULL, DICD_GENERATE_ID, &dev) &&
        SetupDiSetDeviceRegistryPropertyA(set, &dev, SPDRP_HARDWAREID, (const BYTE *)screen, sizeof screen) &&
        SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &dev);
    if (ok) {
        BOOL restart = FALSE;
        ok = UpdateDriverForPlugAndPlayDevicesA(NULL, screen, "A:\\RS2D.INF", 0, &restart);
        // Undo only the new, empty instance when this exact update failed.
        if (!ok) SetupDiCallClassInstaller(DIF_REMOVE, set, &dev);
    }
    SetupDiDestroyDeviceInfoList(set);
    return ok;
}

// Only touch the current, sole monitor after booting with NPDISP.
// Do not detach other adapters or change the user's choice on launch.
static BOOL select_mode(void)
{
    DISPLAY_DEVICEA device;
    char primary[32] = {0};
    unsigned active = 0;
    for (DWORD i = 0; i < 16; ++i) {
        device.cb = sizeof device;
        if (!EnumDisplayDevicesA(NULL, i, &device, 0)) break;
        if (device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ++active;
        if (!lstrcmpiA(device.DeviceString, adapter) && (device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            lstrcpynA(primary, device.DeviceName, sizeof primary);
    }
    if (!primary[0]) return FALSE;
    if (active != 1) stop(L"画面が複数あります。コントロール パネルで NPDISP だけを使う設定にしてください。");
#ifndef RS_XPDM_GPU
    boards(TRUE);
#endif
    DEVMODEA mode;
    mode.dmSize = sizeof mode;
    if (!EnumDisplaySettingsA(primary, ENUM_CURRENT_SETTINGS, &mode))
        stop(L"現在の画面の設定を読み取れません。");
    if (mode.dmPelsWidth != 1024 || mode.dmPelsHeight != 768 || mode.dmBitsPerPel != 32) {
        mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        mode.dmPelsWidth = 1024;
        mode.dmPelsHeight = 768;
        mode.dmBitsPerPel = 32;
        if (ChangeDisplaySettingsExA(primary, &mode, NULL, CDS_TEST, NULL) != DISP_CHANGE_SUCCESSFUL)
            stop(L"この画面では 1024 × 768・32 ビットを使えません。");
        confirm(L"NPDISP を 1024 × 768・32 ビットに変更しますか？\n\nデモはこの画面サイズで動作します。");
        LONG result = ChangeDisplaySettingsExA(primary, &mode, NULL, CDS_UPDATEREGISTRY, NULL);
        if (result == DISP_CHANGE_RESTART) {
            MessageBoxW(NULL, L"フロッピーを取り出し、Windows を再起動してください。", title,
                        MB_ICONINFORMATION);
            return TRUE;
        }
        if (result != DISP_CHANGE_SUCCESSFUL) stop(L"画面の設定を変更できません。");
    }
#ifdef RS_XPDM_GPU
    MessageBoxW(NULL, L"RS-GPU の設定が完了しました。\n\n" DEMO, title,
#else
    MessageBoxW(NULL, L"NPDISP と Voodoo2 の設定が完了しました。\n\n" DEMO, title,
#endif
                MB_ICONINFORMATION);
    return TRUE;
}

static void check_media(void)
{
    const char *media[] = {"A:\\RS2D.SYS", "A:\\RS2D.DLL", "A:\\RS2D.INF",
#ifndef RS_XPDM_GPU
                           "A:\\RS3D.SYS", "A:\\RS3D.INF",
#endif
    };
    for (unsigned i = 0; i < sizeof media / sizeof *media; ++i) {
        DWORD attrs = GetFileAttributesA(media[i]);
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY))
            stop(L"ドライバのファイルが不足しています。セットアップ用フロッピーを確認してください。");
    }
}

#ifdef RS_XPDM_TL
#include "../d3d8/update.h"
#endif

void start(void)
{
    static OSVERSIONINFOA version;
    version.dwOSVersionInfoSize = sizeof version;
    if (!GetVersionExA(&version) || version.dwPlatformId != VER_PLATFORM_WIN32_NT ||
        version.dwMajorVersion != 5 || version.dwMinorVersion || version.dwBuildNumber != 2195)
        stop(L"Windows 2000 用です。NP2A-RS の検証用複製で実行してください。");
    static char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
    if (!n || n >= sizeof path || lstrcmpiA(path, "A:\\RSSETUP.EXE") ||
        GetDriveTypeA("A:\\") != DRIVE_REMOVABLE)
        stop(L"セットアップ用フロッピーを 1 番に入れ、A:\\RSSETUP.EXE を実行してください。");
#ifdef RS_XPDM_TL
    UINT length = GetSystemDirectoryA(path, sizeof path);
    if (!length || length > sizeof path - 16) stop(L"システムフォルダを確認できません。");
    lstrcpyA(path + length, "\\d3d8.dll");
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES || attr & FILE_ATTRIBUTE_DIRECTORY)
        stop(L"先に PC-98 対応の DirectX 8.1b を導入し、Windows を再起動してください。");
    if (offer_update()) ExitProcess(0);
#endif
    if (select_mode()) ExitProcess(0);
    check_display();
#ifdef RS_XPDM_GPU
    check_media();
    confirm(L"RS-GPU を導入しますか？\n\n未署名の実験用ドライバです。検証用の複製でのみ使用してください。"
            L"\n次回は画面を RS-GPU にし、Voodoo2 は「なし」にして起動してください。");
    if (!install_display()) stop(L"RS-GPU を登録できません。設定は変えずに元の複製を確認してください。");
#else
    unsigned count = boards(FALSE);
    check_media();
#define ASK                                                                                                  \
    L"未署名の実験用ドライバを導入しますか？\n\n"                                                            \
    L"PCI で起動できる Windows の複製でのみ使用してください。\n"                                             \
    L"署名の確認画面でドライバ名を確認してください。"
    confirm(count == 2 ? L"Voodoo2 × 2（SLI）と NPDISP\n" ASK : L"Voodoo2 × 1 と NPDISP\n" ASK);
    BOOL restart = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesA(NULL, board, "A:\\RS3D.INF", 0, &restart))
        stop(L"Voodoo2 の導入を完了できませんでした。\n表示ドライバは変更していません。");
    if (!install_display())
        stop(L"Voodoo2 を登録しましたが、NPDISP "
             L"の導入は完了していません。\n画面設定を変更せず、新しい複製でやり直してください。");
#endif
    MessageBoxW(NULL,
                L"ドライバを登録しました。\n\n"
                L"1. フロッピーを取り出し、Windows をシャットダウンします。\n"
#ifdef RS_XPDM_GPU
                L"2. NP2A-RS で画面を RS-GPU、Voodoo2 を「なし」にして起動します。\n"
#else
                L"2. NP2A-RS で画面を Xe10 から NPDISP に変更して起動します。\n"
#endif
                L"3. もう一度フロッピーを入れ、A:\\RSSETUP.EXE を実行します。",
                title, MB_ICONINFORMATION);
    ExitProcess(0);
}
