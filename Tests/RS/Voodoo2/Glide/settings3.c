/* Glide 3 OpenGL settings. Simulate guest Win32 calls without a registry.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef int BOOL, HKEY, LONG;
typedef unsigned DWORD;
typedef unsigned char BYTE;
#define WINAPI
#define lstrcmpiA strcasecmp
#define lstrlenA strlen
#define lstrcatA strcat
enum { FALSE, TRUE, HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE, VIDEO, KEY_QUERY_VALUE = 1,
       ERROR_SUCCESS = 0, REG_SZ = 1, ERROR_ENVVAR_NOT_FOUND = 203, MAX_PATH = 260 };
static const char *env, *user, *machine, *device, *expected;
static DWORD error, user_type = REG_SZ;
static unsigned opens, closes;

static void SetLastError(DWORD e) { error = e; }
static DWORD GetLastError(void) { return error; }

static DWORD GetEnvironmentVariableA(const char *name, char *buf, DWORD size)
{
    assert(!strcmp(name, "FX_GLIDE_NUM_TMU"));
    if (!env) {
        error = ERROR_ENVVAR_NOT_FOUND;
        return 0;
    }
    size_t n = strlen(env);
    if (n < size) memcpy(buf, env, n+1);
    return n < size ? n : n+1;
}

static LONG RegOpenKeyExA(HKEY root, const char *path, DWORD options, DWORD rights, HKEY *key)
{
    assert(!options && rights == KEY_QUERY_VALUE);
    if (!strcmp(path, "HARDWARE\\DEVICEMAP\\VIDEO")) {
        assert(root == HKEY_LOCAL_MACHINE);
        *key = VIDEO;
    } else {
        assert(expected && !strcmp(path, expected));
        assert(root == HKEY_CURRENT_USER || root == HKEY_LOCAL_MACHINE);
        *key = root;
    }
    ++opens;
    return 0;
}

static LONG RegQueryValueExA(HKEY key, const char *name, void *reserved, DWORD *type,
                             BYTE *data, DWORD *bytes)
{
    assert(!reserved);
    assert(!strcmp(name, key == VIDEO ? "\\Device\\Video0" : "FX_GLIDE_NUM_TMU"));
    const char *s = key == VIDEO ? device : key == HKEY_CURRENT_USER ? user : machine;
    if (!s) return 2;
    // Do not provide a NUL. A shorter result must not keep a stale suffix.
    size_t n = strlen(s);
    if (n > *bytes) return 234;
    memcpy(data, s, n);
    *bytes = n;
    *type = key == HKEY_CURRENT_USER ? user_type : REG_SZ;
    return 0;
}

static void RegCloseKey(HKEY key)
{
    assert(key == VIDEO || key == HKEY_CURRENT_USER || key == HKEY_LOCAL_MACHINE);
    ++closes;
}

#include "settings3.inc"

static void check(const char *s, unsigned reads)
{
    unsigned before = opens;
    char *p = grGetRegistryOrEnvironmentStringExt("FX_GLIDE_NUM_TMU");
    assert(s ? p && !strcmp(p, s) : !p);
    assert(opens == before + reads && closes == opens);
}

int main(void)
{
    assert(!grGetRegistryOrEnvironmentStringExt(NULL));
    assert(!grGetRegistryOrEnvironmentStringExt(""));
    assert(!opens);
    device = "\\REGISTRY\\MACHINE\\SYSTEM\\Adapter";
    expected = "SYSTEM\\Adapter\\glide";
    machine = "1";
    user = "2";
    env = "1234";
    check("1234", 0);
    env = "";
    check("", 0);
    static char large[32769];
    memset(large, 'x', sizeof large - 1);
    env = large;
    check(NULL, 0);
    env = NULL;
    check("2", 2);
    user_type = 4;
    check("1", 3);
    user_type = REG_SZ;
    user = large;
    check("1", 3);
    user = NULL;
    check("1", 3);
    machine = NULL;
    check(NULL, 3);
    expected = NULL;
    device = "\\Registry\\User\\Other";
    check(NULL, 1);
    device = "\\Registry\\Machine\\";
    check(NULL, 1);
    device = NULL;
    expected = "SYSTEM\\CurrentControlSet\\Services\\3Dfx\\Device0\\glide";
    machine = "4";
    check("4", 3);
    puts("Glide 3 settings: environment, Win32 video mapping, user and machine strings OK");
}
