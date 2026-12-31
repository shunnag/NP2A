/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Interactive, first-time installation on a private Windows 2000 clone.
 * Leave the existing sound card and output selection alone. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include "machine.h"

static const GUID media = {0x4d36e96c, 0xe325, 0x11ce, {0xbf, 0xc1, 8, 0, 0x2b, 0xe1, 3, 0x18}};
static const char id[] = "Root\\RSAMIX\0";
static const WCHAR title[] = L"NP2A-RS  •  RS-Mix";

static _Noreturn void stop(const WCHAR *message)
{
    MessageBoxW(NULL, message, title, MB_ICONEXCLAMATION);
    ExitProcess(1);
}

static void environment(void)
{
    static OSVERSIONINFOA v;
    v.dwOSVersionInfoSize = sizeof v;
    if (!GetVersionExA(&v) || v.dwPlatformId != VER_PLATFORM_WIN32_NT || v.dwMajorVersion != 5 ||
        v.dwMinorVersion || v.dwBuildNumber != 2195 || !rs_machine())
        stop(L"NP2A-RS の標準の RS-CPU と Windows 2000 の組み合わせで使用してください。");
    static DISPLAY_DEVICEA d = {.cb = sizeof d};
    BOOL display = FALSE;
    for (DWORD i = 0; i < 16 && EnumDisplayDevicesA(NULL, i, &d, 0); ++i)
        if ((d.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) &&
            (!lstrcmpiA(d.DeviceString, "NP2A-RS RS-GPU") ||
             !lstrcmpiA(d.DeviceString, "Neko Project 21/W Display Adapter")))
            display = TRUE;
    if (!display) stop(L"先に画面を RS-GPU または NPDISP に設定し、Windows を再起動してください。");

    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
    if (!n || n >= sizeof path || lstrcmpiA(path, "A:\\RSAMIX.EXE") ||
        GetDriveTypeA("A:\\") != DRIVE_REMOVABLE)
        stop(L"RS-Mix のフロッピーを 1 番に入れ、A:\\RSAMIX.EXE を実行してください。");
    const char *files[] = {"A:\\RSMIX.SYS", "A:\\RSMIX.INF"};
    for (unsigned i = 0; i < 2; ++i) {
        DWORD a = GetFileAttributesA(files[i]);
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY))
            stop(L"フロッピーにドライバのファイルがありません。");
    }
}

static void check_first_install(void)
{
    // Search inactive root devices too, including unfinished installations.
    HDEVINFO set = SetupDiGetClassDevsA(NULL, "ROOT", NULL, DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) stop(L"デバイスの一覧を取得できません。");
    SP_DEVINFO_DATA dev = {.cbSize = sizeof dev};
    static char ids[4096];
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        DWORD kind, n;
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_HARDWAREID, &kind, (BYTE *)ids,
                                               sizeof ids, &n)) {
            if (GetLastError() == ERROR_INVALID_DATA) continue;
            stop(L"ハードウェア ID を取得できません。");
        }
        if (kind != REG_MULTI_SZ || n < 2 || n > sizeof ids || ids[n - 1] || ids[n - 2])
            stop(L"ハードウェア ID を確認できません。");
        for (const char *p = ids; *p; p += lstrlenA(p) + 1)
            if (!lstrcmpiA(p, id))
                stop(L"RS-Mix は登録済みです。サウンドの設定とデバイス マネージャを確認してください。");
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS || !SetupDiDestroyDeviceInfoList(set))
        stop(L"既存のデバイスを確認できません。");
}

void start(void)
{
    environment();
    check_first_install();
    if (MessageBoxW(NULL,
                    L"再生用の RS-Mix を追加しますか？\n\n"
                    L"検証用の複製に限って使う未署名の実験用ドライバです。\n"
                    L"署名の確認画面で NP2A RS-Mix と表示されることを確認してください。",
                    title, MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
        ExitProcess(0);
    SP_DEVINFO_DATA dev = {.cbSize = sizeof dev};
    HDEVINFO set = SetupDiCreateDeviceInfoList(&media, NULL);
    if (set == INVALID_HANDLE_VALUE) stop(L"デバイスを準備できません。");
    BOOL ok =
        SetupDiCreateDeviceInfoA(set, "RSAMIX", &media, NULL, NULL, DICD_GENERATE_ID, &dev) &&
        SetupDiSetDeviceRegistryPropertyA(set, &dev, SPDRP_HARDWAREID, (const BYTE *)id, sizeof id) &&
        SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &dev);
    if (ok) {
        BOOL restart = FALSE;
        ok = UpdateDriverForPlugAndPlayDevicesA(NULL, id, "A:\\RSMIX.INF", 0, &restart);
        if (!ok) SetupDiCallClassInstaller(DIF_REMOVE, set, &dev);
    }
    SetupDiDestroyDeviceInfoList(set);
    if (!ok) stop(L"RS-Mix の導入が完了しませんでした。元の複製からやり直してください。");
    MessageBoxW(NULL,
                L"RS-Mix を登録しました。フロッピーを取り出し、Windows を再起動してください。\n\n"
                L"動作確認は A:\\RSATEST.EXE で行えます。\n"
                L"ゲームに使うには、サウンドの設定で再生先に NP2A RS-Mix を選んでください。",
                title, MB_ICONINFORMATION);
    ExitProcess(0);
}
