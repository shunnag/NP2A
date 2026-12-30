/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Exercise actual task state and gate transitions, including on a legacy
 * CPU preset. The boot sector occupies 1FC00h to 1FFFFh. */
    cld
    mov esi, 0x1fc50
    mov edi, 0x29000
    mov ecx, 6
    rep movsd
.macro descriptor lo, hi
    mov eax, \lo
    stosd
    mov eax, \hi
    stosd
.endm
    descriptor 0x100000ff, 0x8903    /* 18h  386 TSS at 31000h */
    descriptor 0xffff, 0xcffa00      /* 23h  user code */
    descriptor 0xffff, 0xcff200      /* 2bh  user data */
    descriptor 0xffff, 0x9a01        /* 30h  code16 at 10000h */
    descriptor 0x2000002c, 0x8103    /* 38h  286 TSS at 32000h */
    mov word ptr [0x29040], 63
    mov dword ptr [0x29042], 0x29000
    lgdt [0x29040]
    lidt [0x1fc6e]
    xor eax, eax
    mov edi, 0x31000
    mov ecx, 0x440
    rep stosd
    mov dword ptr [0x31004], 0x6f000
    mov dword ptr [0x31008], 16
    mov word ptr [0x31066], 0xb0
    mov ax, 24
    ltr ax
    mov dword ptr [0x28218], 0x0008ff60 /* INT 43h to kernel */
    mov dword ptr [0x2821c], 0x0001ee00
    mov edi, 0xbad00002
#if defined(SEP) || defined(SEPV86)
#include "sysenter.inc"
#elif defined(PRIV386) || defined(PRIV486)
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
#ifdef PRIV486
    /* INVLPG must invalidate one diagnostic tag, leaving another
       entry at exactly the same set index intact. */
    mov eax, 0x45600010
    mov ecx, 0x00002aa0
    .byte 0x0f, 0x26, 0xf8
    .byte 0x0f, 0x26, 0xf1
    mov eax, 0x67800014
    mov ecx, 0x0000aaa0
    .byte 0x0f, 0x26, 0xf8
    .byte 0x0f, 0x26, 0xf1
    invlpg [0x2123]
    mov ecx, 0x00002aa1
    .byte 0x0f, 0x26, 0xf1
    .byte 0x0f, 0x24, 0xfa
    test dl, 16
    jnz failed
    mov ecx, 0x0000aaa1
    .byte 0x0f, 0x26, 0xf1
    .byte 0x0f, 0x24, 0xfa
    and edx, -897
    cmp edx, eax
    jne failed
    inc edi
    /* Warm the exact same unpaged basic block at CPL0. Give the
       user a valid, previously read DS as well. An address or
       segment guard on its own would no longer suffice. */
    mov ax, 43
    mov ds, ax
    mov edx, [0x60000]
    mov ecx, 128
1:  call invalidate_probe
    loop 1b
#endif
    mov eax, 0x7820001c
    .byte 0x0f, 0x26, 0xf8      /* TR7 <- EAX */
    mov eax, 0x13579821
    mov esi, 0x1fe00
    push 0x2b
    push 0x68000
    push 2
    push 0x23
    push esi
    iretd
    .org 0x200
    .byte 0x0f, 0x24, 0xf8      /* privileged loads and stores */
    .byte 0x0f, 0x26, 0xf8
    mov eax, cr2
    mov cr2, eax
    mov eax, dr0
    mov dr0, eax
#ifdef PRIV486
    cmp esi, 0x1fe12
    jne 1f
    mov esi, 0x1fe40
    mov edx, [0x60000]
    call invalidate_probe
1:  int 0x43
    .org 0x240
invalidate_probe:
    invlpg [eax]
    mov cr2, eax
    mov eax, cr2
    mov edx, cr3
    mov edx, cr0
    ret
#else
    int 0x43
#endif
    .org 0x300
    pop edx
    test edx, edx
    jne failed
    cmp [esp], esi
    jne failed
    cmp word ptr [esp+4], 0x23
    jne failed
    cmp eax, 0x13579821
    jne failed
    add esi, 3
    mov [esp], esi
    iretd
    .org 0x360
    mov ax, 16
    mov ds, ax
#ifdef PRIV486
    cmp esi, 0x1fe4f
#else
    cmp esi, 0x1fe12
#endif
    jne failed
    .byte 0x0f, 0x24, 0xfa
    cmp edx, 0x7820001c
    jne failed
#elif defined(TASKMAP)
    /* No LTR from here on. Hide the map and let the first #GP
       switch to a map whose last usable byte contains port 5Fh. */
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
    mov word ptr [0x31066], 0x100
    mov byte ptr [0x310ff], 0xff
    xor ebp, ebp
    mov edx, 0x5f
    push 0x2b
    push 0x68000
    push 2
    push 0x23
    push 0x1fe00
    iretd
    .org 0x200
    in al, dx                        /* #GP, then permitted */
    in ax, dx                        /* second bit is outside */
    in eax, dx                       /* fourth bit is set */
    int 0x43
    .org 0x300
    pop eax
    test eax, eax
    jne failed
    inc ebp
    cmp ebp, 1
    jne 1f
    cmp dword ptr [esp], 0x1fe00
    jne failed
    mov word ptr ss:[0x31066], 0xf3
    iretd
1:  cmp ebp, 2
    jne 2f
    cmp dword ptr [esp], 0x1fe01
    jne failed
    mov word ptr ss:[0x31066], 0x68
    mov byte ptr ss:[0x31074], 4
    iretd
2:  cmp ebp, 3
    jne failed
    cmp dword ptr [esp], 0x1fe03
    jne failed
    mov byte ptr ss:[0x31074], 0
    iretd
    .org 0x360
    mov ax, 16
    mov ds, ax
    cmp ebp, 3
    jne failed
#elif defined(VMGATE) || defined(VME)
#if defined(VMGATE)
    /* 16-bit interrupt gate. The high offset is intentionally junk. */
    mov dword ptr [0x28210], 0x0030fe40
    mov dword ptr [0x28214], 0xffffe600
#else
    mov eax, cr4
    or eax, 1
    mov cr4, eax
    mov dword ptr [0x108], 0x1000fe40  /* real-mode vector 42h */
    mov byte ptr [0x31098], 4          /* stale map would trap */
    mov word ptr [0x31066], 0x88
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
#endif
    push 0x5678
    push 0x4567
    push 0x3456
    push 0x2345
    push 0x5000
    push 0x7fff
#ifdef VMGATE
    push 0x23003
#else
    push 0x20003
#endif
    push 0x1000
    push 0xfe00
    iretd
    .org 0x200
.code16
    int 0x42
    int 0x43
    .org 0x240
#ifdef VMGATE
    cmp esp, 0x6efee
    jne bad_gate
    mov ax, ds
    mov bx, es
    or ax, bx
    mov bx, fs
    or ax, bx
    mov bx, gs
    or ax, bx
    jnz bad_gate
    cmp dword ptr [esp], 0x1000fe02
    jne bad_gate
    cmp word ptr [esp+4], 0x3003
    jne bad_gate
    cmp dword ptr [esp+6], 0x50007fff
    jne bad_gate
    cmp dword ptr [esp+10], 0x34562345
    jne bad_gate
    cmp dword ptr [esp+14], 0x56784567
    jne bad_gate
    /* Rebuild a full frame, including VM, for the return. */
    lea esi, [esp+16]
    mov cx, 9
1:  movzx eax, word ptr ss:[esi]
    push eax
    sub esi, 2
    loop 1b
    or dword ptr [esp+8], 0x20000
    mov ebp, 0x9821
    iretd
bad_gate:
    hlt
#else
    /* VME routes the first interrupt through the real-mode IVT.
       A second INT reaches #GP because its redirect bit is set. */
    mov ebp, 0x9821
    mov ax, 0x3100
    mov es, ax
    mov byte ptr es:[0x70], 8
    iret
#endif
.code32
    .org 0x300
    mov ax, 16
    mov ds, ax
#ifdef VME
    pop eax
    test eax, eax
    jnz failed
#else
    jmp failed
    .org 0x360
    mov ax, 16
    mov ds, ax
#endif
    cmp ebp, 0x9821
    jne failed
    cmp dword ptr [esp+4], 0x1000
    jne failed
    cmp dword ptr [esp+12], 0x7fff
    jne failed
#ifdef VMGATE
    cmp dword ptr [esp], 0xfe04
#else
    cmp dword ptr [esp], 0xfe02
#endif
    jne failed
#elif defined(TASK16)
    /* The full register form of SMSW returns CR0. A word register
       and the memory form must preserve their high neighbours. */
    mov eax, cr0
    or eax, 0x50000
    mov cr0, eax
    mov ebx, cr0
    xor ecx, ecx
    smsw ecx
    cmp ecx, ebx
    jne failed
    mov edx, 0x12340000
    smsw dx
    mov dword ptr [0x26008], 0x1234abcd
    smsw word ptr [0x26008]
    cmp edx, [0x26008]
    jne failed
    shr edx, 16
    cmp edx, 0x1234
    jne failed
    mov dword ptr [0x3200e], 0x0002fe40
    mov dword ptr [0x32012], 0x22221111
    mov dword ptr [0x32016], 0x44443333
    mov dword ptr [0x3201a], 0x66665555
    mov dword ptr [0x3201e], 0x88887777
    mov dword ptr [0x32022], 0x00300010
    mov dword ptr [0x32026], 0x00100010
    mov dword ptr [0x26004], 0
    mov ebx, 0x12345678
    .byte 0x9a
    .long 0
    .short 0x38
    cmp dword ptr [0x26004], 0x1234
    jne failed
    cmp ebx, 0x12345678
    jne failed
    str ax
    cmp ax, 0x18
    jne failed
    jmp task_done
    .org 0x240
.code16
.macro restored reg, value
    cmp \reg, \value
    jne bad_task
.endm
    restored eax, 0xffff1111
    restored ecx, 0xffff2222
    restored edx, 0xffff3333
    restored ebx, 0xffff4444
    restored esp, 0xffff5555
    restored ebp, 0xffff6666
    restored esi, 0xffff7777
    restored edi, 0xffff8888
    mov esp, 0x62000
    str ax
    cmp ax, 0x38
    jne bad_task
    mov eax, cr0
    test al, 8
    jz bad_task
    mov eax, 0x26004
    mov dword ptr [eax], 0x1234
    iret
bad_task:
    hlt
.code32
task_done:
#elif defined(ENTERPAGE)
    mov dword ptr [0x28070], 0x0008ff00
    mov dword ptr [0x28074], 0x00018e00
    mov dword ptr [0x50000], 0x51007
    mov edi, 0x51000
    mov eax, 7
    mov ecx, 256
1:  stosd
    add eax, 4096
    loop 1b
    mov dword ptr [0x40ffc], 0xabcdef12
    mov dword ptr [0x51100], 0x40003
    mov eax, 0x50000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    mov ebp, 0x51718191
    xor ecx, ecx
    push 0x2b
#ifdef ENTERWORD
    push 0x41002
#else
    push 0x41004
#endif
    push 2
    push 0x23
    push 0x1fe00
    iretd
    .org 0x200
#ifdef ENTERWORD
    .byte 0x66
#endif
    enter 1, 0
    int 0x43
    .org 0x300
    mov ax, 16
    mov ds, ax
    pop eax
    cmp eax, 7
    jne failed
    mov eax, cr2
    cmp eax, 0x40fff
    jne failed
    cmp dword ptr [esp], 0x1fe00
    jne failed
#ifdef ENTERWORD
    cmp dword ptr [esp+12], 0x41002
#else
    cmp dword ptr [esp+12], 0x41004
#endif
    jne failed
    cmp ebp, 0x51718191
    jne failed
#ifdef ENTERWORD
    cmp [0x41000], bp
#else
    cmp [0x41000], ebp
#endif
    jne failed
    mov dword ptr [0x51100], 0x40007
    invlpg [0x40000]
    inc ecx
    iretd
    .org 0x360
    mov ax, 16
    mov ds, ax
    cmp ecx, 1
    jne failed
#ifdef ENTERWORD
    cmp ebp, 0x51711000
#else
    cmp ebp, 0x41000
#endif
    jne failed
    cmp dword ptr [esp+12], 0x40fff
    jne failed
    cmp dword ptr [0x40ffc], 0xabcdef12
    jne failed
#endif
