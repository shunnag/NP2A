/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Alternative 32-bit system-call ABI for the temporary xv6 test disk.
 * ECX and EDX are caller-saved. EAX carries the system call number.
 * Keep a normal xv6 trap frame so that fork, exec and task switches
 * see the same user stack and resume address as for an INT. */
#include "mmu.h"
#include "traps.h"

.text
.globl sep_entry
sep_entry:
    cld
    pushl $((SEG_UDATA << 3) | DPL_USER)
    pushl %ecx
    pushl $0x202
    pushl $((SEG_UCODE << 3) | DPL_USER)
    pushl %edx
    pushl $0x9821               /* identify this frame in the err slot */
    pushl $T_SYSCALL
    sti
    jmp alltraps

.globl sep_return
sep_return:
    /* Read the return frame again. In particular, exec may have
       replaced the user image while the call was in progress. */
    cli
    movl 8(%esp), %edx
    movl 20(%esp), %ecx
    pushl $2
    popfl
    sti
    sysexit
