// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <ntifs.h>

// NT5 gives us a fresh process handle on unmap. Resolve its ID while
// the handle is valid, and use the new handle for VideoPortUnmapMemory.
ULONG process_id(HANDLE h)
{
    PROCESS_BASIC_INFORMATION b;
    NTSTATUS s = ZwQueryInformationProcess(h, ProcessBasicInformation, &b, sizeof b, NULL);

    return NT_SUCCESS(s) ? (ULONG)b.UniqueProcessId : 0;
}
