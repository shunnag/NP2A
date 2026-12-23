/* Allow only our private guest tools to request a normal Windows
 * restart. Do not force applications closed. Stop at the next firmware
 * screen, and verify the disk independently with a cold boot.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
static void restart_guest(void)
{
    Sleep(1500);
    HANDLE token;
    TOKEN_PRIVILEGES t;
    t.PrivilegeCount = 1;
    t.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueA(NULL, SE_SHUTDOWN_NAME, &t.Privileges[0].Luid) &&
        OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token)) {
        AdjustTokenPrivileges(token, FALSE, &t, 0, NULL, NULL);
        CloseHandle(token);
    }
    if (!ExitWindowsEx(EWX_REBOOT, 0)) report(1, GetLastError());
}
