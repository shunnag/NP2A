/* Optional per-run video selection for the user's own GTA2 installation.
 * Do not install a DLL in the system directory or replace a game module.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

static const WCHAR title[] = L"NP2A-RS  /  GTA2";
static const WCHAR *const names[] = {L"videoname", L"rendername"};
static const WCHAR *const modules[][2] = {
    {L"dmavideo.dll", L"d3ddll.dll"}, {L"dmaglide.dll", L"3dfx.dll"}
};
static WCHAR folder[MAX_PATH], game[MAX_PATH], path[MAX_PATH];

typedef struct {
    WCHAR data[MAX_PATH];
    DWORD size;
    BOOL exists;
} Value;

static Value saved[2];

static BOOL read_value(HKEY key, unsigned i, Value *v)
{
    DWORD type;
    v->size = sizeof v->data;
    LONG result = RegQueryValueExW(key, names[i], NULL, &type, (BYTE *)v->data, &v->size);
    v->exists = result == ERROR_SUCCESS;
    return result == ERROR_FILE_NOT_FOUND || (v->exists && type == REG_SZ &&
           v->size && !(v->size & 1) && !v->data[v->size / sizeof(WCHAR) - 1]);
}

static BOOL restore(HKEY key, unsigned index, const WCHAR *expected)
{
    // Do not overwrite a concurrent change made in the game's manager.
    Value current;
    if (!read_value(key, index, &current) || !current.exists ||
        current.size != (lstrlenW(expected) + 1) * sizeof(WCHAR)) return FALSE;
    for (unsigned i = 0; i < current.size / sizeof(WCHAR); ++i)
        if (current.data[i] != expected[i]) return FALSE;
    const Value *before = &saved[index];
    if (!before->exists) return RegDeleteValueW(key, names[index]) == ERROR_SUCCESS;
    return RegSetValueExW(key, names[index], 0, REG_SZ, (const BYTE *)before->data,
                          before->size) == ERROR_SUCCESS;
}

static BOOL exists(const WCHAR *name)
{
    lstrcpyW(path, folder);
    lstrcatW(path, name);
    DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static const WCHAR *args(void)
{
    const WCHAR *s = GetCommandLineW();
    BOOL quoted = FALSE;
    while (*s && (quoted || *s > ' ')) {
        if (*s == '"') quoted = !quoted;
        ++s;
    }
    while (*s && *s <= ' ') ++s;
    return s;
}

static const WCHAR *run(void)
{
    DWORD n = GetModuleFileNameW(NULL, folder, MAX_PATH);
    if (n >= MAX_PATH) n = 0;
    while (n && folder[n-1] != '\\') --n;
    if (!n || n + 16 >= MAX_PATH) return L"実行フォルダのパスを確認してください。";
    folder[n] = 0;
    if (!exists(L"gta2.exe"))
        return L"RSGTA2.EXE を GTA2.EXE と同じフォルダに置いてください。";
    lstrcpyW(game, path);
    const WCHAR *arg = args();
    unsigned glide;
    if (!*arg) {
        int mode = MessageBoxW(NULL,
            L"今回の描画方式を選んでください。\n\n"
            L"はい　　　Glide 2（RS）\nいいえ　　Direct3D\n\n"
            L"ゲームの終了後に元の設定に戻します。\n"
            L"プレイ中は GTA2 Manager を終了しておいてください。",
            title, MB_YESNOCANCEL | MB_ICONQUESTION);
        if (mode != IDYES && mode != IDNO) return NULL;
        glide = mode == IDYES;
    } else if (!lstrcmpiW(arg, L"/glide")) glide = 1;
    else if (!lstrcmpiW(arg, L"/d3d")) glide = 0;
    else return L"RSGTA2.EXE  [ /glide | /d3d ]";

    const WCHAR *const *pair = modules[glide];
    if (!exists(pair[0]) || !exists(pair[1]) || (glide && !exists(L"glide2x.dll")))
        return glide ? L"DMAGlide.dll、3dfx.dll、GLIDE2X.DLL を確認してください。"
                     : L"DMAVideo.dll、D3DDLL.dll を確認してください。";
    HKEY key;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\DMA Design Ltd\\GTA2\\Screen",
                      0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return L"GTA2 Manager で画面設定を保存してから、書き込み権限を確認してください。";

    const WCHAR *error = L"元の画面設定を確認できませんでした。";
    unsigned changed = 0;
    if (read_value(key, 0, saved) && read_value(key, 1, saved+1)) {
        error = L"画面設定を切り替えられませんでした。";
        for (; changed < 2; ++changed) {
            const WCHAR *dll = pair[changed];
            if (RegSetValueExW(key, names[changed], 0, REG_SZ, (const BYTE *)dll,
                               (lstrlenW(dll) + 1) * sizeof(WCHAR)) != ERROR_SUCCESS) break;
        }
        if (changed == 2) {
            STARTUPINFOW si = {.cb = sizeof si};
            PROCESS_INFORMATION pi;
            error = L"GTA2.EXE を起動できませんでした。";
            // On NT5 the multimedia timer resolution is system-wide.
            // With Mate-X PCM, coarse ticks can stretch the game's
            // 33 ms frame limit to 3 x 15.625 ms. Pair each successful
            // request even when process creation or the wait fails.
            BOOL fine = timeBeginPeriod(1) == TIMERR_NOERROR;
            if (CreateProcessW(game, NULL, NULL, NULL, FALSE, 0, NULL, folder, &si, &pi)) {
                CloseHandle(pi.hThread);
                error = WaitForSingleObject(pi.hProcess, INFINITE) == WAIT_OBJECT_0
                      ? NULL : L"GTA2 の終了を確認できませんでした。";
                CloseHandle(pi.hProcess);
            }
            if (fine) timeEndPeriod(1);
        }
    }
    while (changed) {
        --changed;
        if (!restore(key, changed, pair[changed]))
            error = L"画面設定の一部を復元できませんでした。GTA2 Manager で確認してください。";
    }
    RegCloseKey(key);
    return error;
}

void start(void)
{
    HANDLE lock = CreateMutexW(NULL, FALSE, L"NP2A-RS.GTA2.Selection");
    const WCHAR *error = !lock || GetLastError() == ERROR_ALREADY_EXISTS ?
        L"すでに GTA2 の起動処理が進行中です。" : run();
    if (error) MessageBoxW(NULL, error, title, MB_OK | MB_ICONWARNING);
    if (lock) CloseHandle(lock);
    ExitProcess(error != NULL);
}
