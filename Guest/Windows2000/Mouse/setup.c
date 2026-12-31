/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Switch an existing NP21/W W2K mouse installation on a disposable HDI.
 * Leave the mouse class filters, original SYS and service type alone. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static const char original[] = "system32\\drivers\\npmouse.sys";
static const char candidate[] = "system32\\drivers\\rsmouse.sys";
static const char service[] = "System\\CurrentControlSet\\Services\\npmouse";
static char active[MAX_PATH], oldFile[MAX_PATH], newFile[MAX_PATH], source[MAX_PATH];
#ifndef RS_TRIAL
static const WCHAR title[] = L"NP2A-RS  ·  RSMOUSE";
#endif
static unsigned char buffer[1024];

#ifdef RS_TRIAL
#include "trial.h"
#endif

static int matches(const char *path, DWORD size, DWORD checksum)
{
    DWORD crc = 0xffffffffUL, i, j, n;
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (GetFileSize(f, NULL) != size) { CloseHandle(f); return 0; }
    while (size) {
        if (!ReadFile(f, buffer, sizeof buffer, &n, NULL) || !n || n > size) break;
        for (i = 0; i < n; ++i) {
            crc ^= buffer[i];
            for (j = 0; j < 8; j++) crc = (crc >> 1) ^ ((0 - (crc & 1)) & 0xedb88320UL);
        }
        size -= n;
    }
    CloseHandle(f);
    return !size && ~crc == checksum;
}

static int paths(void)
{
    DWORD n = GetWindowsDirectoryA(oldFile, MAX_PATH);
    if (!n || n + 1 + sizeof candidate > MAX_PATH) return 0;
    lstrcatA(oldFile, "\\");
    lstrcpyA(newFile, oldFile);
    lstrcatA(oldFile, original);
    lstrcatA(newFile, candidate);
    n = GetModuleFileNameA(NULL, source, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    while (n && source[n-1] != '\\') n--;
    if (!n || n + sizeof "RSMOUSE.SYS" > MAX_PATH) return 0;
    lstrcpyA(source + n, "RSMOUSE.SYS");
    return 1;
}

static int service_state(HKEY key)
{
    DWORD type, n = sizeof active, kind, size = sizeof kind;
    if (RegQueryValueExA(key, "Type", NULL, &type, (BYTE *)&kind, &size) ||
        type != REG_DWORD || size != sizeof kind || kind != SERVICE_KERNEL_DRIVER ||
        RegQueryValueExA(key, "ImagePath", NULL, &type, (BYTE *)active, &n) ||
        type != REG_EXPAND_SZ || !n || n > sizeof active || active[n-1]) return -1;
    if (n == sizeof original && !lstrcmpiA(active, original)) return 0;
    if (n == sizeof candidate && !lstrcmpiA(active, candidate)) return 1;
    return -1;
}

static int change(HKEY key)
{
    const int restore = service_state(key);
    const char *next = restore ? original : candidate;
    /* Identify the W2K variant of NPMOUSE 1.1. These checks recognise
       releases and incomplete copies, they do not authenticate software. */
    if (restore < 0) return 2;
    if (!matches(oldFile, 3795, 0x345e05c7UL)) return 3;
    if (!restore && !matches(source, RS_SYS_SIZE, RS_SYS_CRC)) return 4;
#ifndef RS_TRIAL
    if (MessageBoxW(NULL, restore
        ? L"次の起動から元の NPMOUSE 1.1 に戻しますか？"
        : L"この仮想ディスクで試作版 RSMOUSE に切り替えますか？\n\n"
          L"Windows 2000 の検証用コピーでのみお使いください。\n"
          L"元のドライバは残ります。もう一度実行すると元に戻せます。",
        title, MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) return 0;
#else
    if (restore != RS_EXPECT_RESTORE) return 5;
#endif
    if (service_state(key) != restore) return 6;
    if (!restore) {
        /* Never replace any file. The exact same version can be reused. */
        if (!CopyFileA(source, newFile, TRUE) && GetLastError() != ERROR_FILE_EXISTS) return 7;
        if (!matches(newFile, RS_SYS_SIZE, RS_SYS_CRC)) return 8;
    }
    if (RegSetValueExA(key, "ImagePath", 0, REG_EXPAND_SZ, (const BYTE *)next, lstrlenA(next)+1))
        return 9;
    return 10 + restore;
}

void start(void)
{
    HKEY key;
    OSVERSIONINFOA os;
    int code = 1;
#ifdef RS_TRIAL
    if (!rs_trial_machine()) ExitProcess(2);
#endif
    os.dwOSVersionInfoSize = sizeof os;
    if (GetVersionExA(&os) && os.dwPlatformId == VER_PLATFORM_WIN32_NT &&
        os.dwMajorVersion == 5 && os.dwMinorVersion == 0 && paths() &&
        !RegOpenKeyExA(HKEY_LOCAL_MACHINE, service, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key)) {
        code = change(key);
        RegCloseKey(key);
    }
#ifdef RS_TRIAL
    rs_trial_finish(code);
#else
    if (code >= 10) {
        MessageBoxW(NULL, code == 10
            ? L"RSMOUSE に切り替えました。FDを抜き、Windows を再起動してください。\n"
              L"Mac の入力設定でシームレスマウスと「Windows 2000に送る」を選びます。"
            : L"NPMOUSE に戻しました。FDを抜き、Windows を再起動してください。",
            title, MB_OK | MB_ICONINFORMATION);
    } else if (code) {
        MessageBoxW(NULL, code <= 3
            ? L"Windows 2000 用の NPMOUSE 1.1 を確認できませんでした。\n"
              L"公式ドライバ導入済みの複製を使い、管理者で実行してください。"
            : L"ファイルまたは設定を確認できません。起動ドライバは変更していません。\n"
              L"RSMOUSE.SYS の版とアクセス権を確認してください。",
            title, MB_OK | MB_ICONWARNING);
    }
#endif
    ExitProcess(code && code < 10);
}
