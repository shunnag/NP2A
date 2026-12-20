/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Run the same privileged register probes in real mode. #UD must
 * return to the exact attempted instruction and preserve its operands.
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    mov ax, 0x6000
    mov ss, ax
    mov esp, 0xf000
    xor ax, ax
    mov ds, ax
    mov word ptr [0x18], 0x40
    mov word ptr [0x1a], cs
    mov ax, 0x2600
    mov es, ax
    mov dword ptr es:[0], 0xbad00001
    mov word ptr es:[4], -1
    jmp run
.org 0x40
    push bp
    mov bp, sp
    push ax
    mov ax, es:[4]
    cmp ax, [bp+2]
    jne failed
    mov word ptr es:[4], -1
    add word ptr [bp+2], 3
    pop ax
    pop bp
    iret
failed:
    hlt
    jmp failed
.macro reject op, reg
    inc word ptr es:[0]
    .byte 0x26, 0xc7, 0x06
    .word 4, 991f - start
991:
    .byte 0x0f, \op, \reg
    cmp word ptr es:[4], -1
    jne failed
.endm

run:
    /* Ignore Mod and 66h. Do not fetch a displacement or SIB. */
    mov eax, 0x76549821
    .byte 0x0f, 0x22, 0x10       /* CR2 <- EAX */
    .byte 0x66, 0x0f, 0x20, 0x56 /* ESI <- CR2 */
    cmp esi, eax
    jne failed
    reject 0x20, 0xc8             /* CR1 */
    reject 0x22, 0xe8             /* CR5 */
    reject 0x20, 0xf0             /* CR6 */
    reject 0x22, 0xf8             /* CR7 */
    cmp eax, 0x76549821
    jne failed
    /* DR4 and DR5 alias the two valid debug registers in both
       directions with debug extensions disabled. */
    mov eax, 5
    .byte 0x0f, 0x23, 0xe0
    mov ebx, dr6
    and ebx, 15
    cmp ebx, eax
    jne failed
    mov eax, 10
    mov dr6, eax
    .byte 0x0f, 0x21, 0x24       /* r/m=4 is ESP, no SIB. */
    /* Avoid using the stack until it has been restored. */
    mov ebx, esp
    mov esp, 0xf000
    and ebx, 15
    cmp ebx, eax
    jne failed
    mov eax, 0x700
    .byte 0x0f, 0x23, 0xe8
    mov ebx, dr7
    cmp ebx, eax
    jne failed
    mov eax, 0x400
    mov dr7, eax
    .byte 0x0f, 0x21, 0xab
    cmp ebx, eax
    jne failed
#if defined(SYSMODERN)
    mov ecx, cr4
    or ecx, 8
    mov cr4, ecx
    mov eax, 0x12345678
    reject 0x21, 0xe0
    reject 0x23, 0xe8
    reject 0x23, 0xe0
    reject 0x21, 0xe8
    cmp eax, 0x12345678
    jne failed
    mov ebx, dr7
    cmp ebx, 0x400
    jne failed
    mov ebx, dr6
    and ebx, 15
    cmp ebx, 10
    jne failed
    and ecx, -9
    mov cr4, ecx
#else
    reject 0x20, 0xe0             /* No CR4 on the initial 386 or 486. */
    reject 0x22, 0xe0
#endif
    mov dword ptr es:[0], 0x52539821
    jmp failed
