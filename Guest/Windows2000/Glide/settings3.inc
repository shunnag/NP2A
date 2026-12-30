/* Read the Win32 Glide settings used by the OpenGL driver.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

static BOOL glide_string3(HKEY root, const char *path, const char *name, char *value, DWORD size)
{
    HKEY key;
    if (RegOpenKeyExA(root, path, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return FALSE;
    DWORD type, bytes = size - 1;
    LONG result = RegQueryValueExA(key, name, NULL, &type, (BYTE *)value, &bytes);
    RegCloseKey(key);
    if (result != ERROR_SUCCESS || type != REG_SZ || bytes >= size) return FALSE;
    // RegQueryValueEx can return a string without its trailing NUL.
    value[bytes] = 0;
    return TRUE;
}

static const char *glide_path3(char *path)
{
    static const char prefix[] = "\\Registry\\Machine\\";
    static const char suffix[] = "\\glide";
    if (!glide_string3(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\VIDEO", "\\Device\\Video0",
                       path, MAX_PATH - sizeof suffix + 1))
        return "SYSTEM\\CurrentControlSet\\Services\\3Dfx\\Device0\\glide";
    // The mapping is an NT object name. Only accept the machine hive.
    unsigned n = sizeof prefix - 1;
    if ((unsigned)lstrlenA(path) <= n) return NULL;
    char first = path[n];
    path[n] = 0;
    if (lstrcmpiA(path, prefix)) return NULL;
    path[n] = first;
    return lstrcatA(path + n, suffix);
}

char *WINAPI grGetRegistryOrEnvironmentStringExt(const char *name)
{
    // Like grGetString the result belongs to the DLL. Consume it
    // before the next settings query. No display context is required.
    static char value[32768];
    if (!name || !*name) return NULL;
    SetLastError(ERROR_SUCCESS);
    value[0] = 0;
    DWORD count = GetEnvironmentVariableA(name, value, sizeof value);
    if (count) return count < sizeof value ? value : NULL;
    DWORD error = GetLastError();
    if (error == ERROR_SUCCESS) return value;
    if (error != ERROR_ENVVAR_NOT_FOUND) return NULL;
    char path[MAX_PATH];
    const char *key = glide_path3(path);
    if (key && (glide_string3(HKEY_CURRENT_USER, key, name, value, sizeof value) ||
                glide_string3(HKEY_LOCAL_MACHINE, key, name, value, sizeof value)))
        return value;
    return NULL;
}
