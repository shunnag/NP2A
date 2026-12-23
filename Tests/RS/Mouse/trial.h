/* Only in the temporary Windows trial. Never shipped with RSMOUSE.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static unsigned report(unsigned kind, unsigned value)
{
    unsigned a = 0x52534d30u, b = 0x5748454cu, c = kind, d = value;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(c), "+d"(d) : : "memory");
    return a;
}

static int rs_trial_machine(void)
{
    return report(0, 0) == 0x52534d31u;
}

#if defined(RS_TRIAL) || defined(RS_TRIAL_DISPLAY)
static void rs_trial_restart(void)
{
    /* This is the interactive test user's ordinary, non-forced Windows
       restart, only after confirmation by the disposable test core. */
    Sleep(1000);
    if (rs_trial_machine()) {
        HANDLE token;
        TOKEN_PRIVILEGES t;
        t.PrivilegeCount = 1;
        t.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueA(NULL, SE_SHUTDOWN_NAME, &t.Privileges[0].Luid) &&
            OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token)) {
            AdjustTokenPrivileges(token, FALSE, &t, 0, NULL, NULL);
            CloseHandle(token);
        }
        if (!ExitWindowsEx(EWX_REBOOT, 0)) report(2, GetLastError());
    }
}
#endif

#ifdef RS_TRIAL
static void rs_trial_finish(int code)
{
    report(1, code);
    if (code == 10 + RS_EXPECT_RESTORE) rs_trial_restart();
}
#endif
