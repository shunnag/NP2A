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
    reject 0x24, 0xd0             /* No TR2. */
    reject 0x26, 0xc0
#if defined(SYSMODERN)
    reject 0x24, 0xf8
    reject 0x26, 0xf0
#else
#ifdef SYS386
    reject 0x24, 0xd8
    reject 0x26, 0xe8
#endif
    inc word ptr es:[0]
    /* Build a full four-way 32-entry TLB using Intel's prescribed
       test command sequence. Each set has a different page tag. */
.macro translation
    mov ecx, ebx
    shl ecx, 12
    lea eax, [ecx+0x24900010]
#ifndef SYS386
    or eax, 0xc00
#endif
    add ecx, 0x14500aa0         /* V=1, D/U/W=0, complements=1 */
    mov edx, ebx
    shr edx, 3
    shl edx, 2
    or eax, edx
.endm
    xor ebx, ebx
fill_tlb:
    translation
    .byte 0x0f, 0x26, 0xf8       /* TR7 <- EAX */
    .byte 0x0f, 0x26, 0xf1       /* TR6 <- ECX */
    inc ebx
    cmp ebx, 32
    jb fill_tlb
    inc word ptr es:[0]
read_tlb:
    dec ebx
    translation
    inc ecx
    .byte 0x0f, 0x26, 0xf1
    .byte 0x0f, 0x24, 0xfa       /* EDX <- TR7 */
    and edx, -897                /* mask LRU bits 9:7 */
    cmp edx, eax
    jne failed
    xor ecx, 0x60               /* mismatch W */
    .byte 0x0f, 0x26, 0xf1
    .byte 0x0f, 0x24, 0xfa
    test dl, 16
    jnz failed
    test ebx, ebx
    jnz read_tlb
#ifndef SYS386
    inc word ptr es:[0]
    or ecx, 0x7e0               /* any D/U/W */
    .byte 0x0f, 0x26, 0xf1
    .byte 0x0f, 0x24, 0xfa
    and edx, -897
    cmp edx, eax
    jne failed
    and ecx, -97                /* both W bits zero */
    .byte 0x0f, 0x26, 0xf1
    .byte 0x0f, 0x24, 0xfa
    test dl, 16
    jnz failed
#endif
    inc word ptr es:[0]
    mov edx, cr3
    mov cr3, edx
    translation
    inc ecx
    .byte 0x0f, 0x26, 0xf1
    .byte 0x0f, 0x24, 0xfa
    test dl, 16
    jnz failed
    xor ecx, 0x800              /* clearing V must leave the tag intact */
    .byte 0x0f, 0x26, 0xf1
    .byte 0x0f, 0x24, 0xfa
    and edx, -897
    cmp edx, eax
    jne failed
#ifndef SYS386
    /* 8 KiB i486. Fill every set and way, then read it backwards. */
    inc word ptr es:[0]
    mov esi, cr0
    mov eax, esi
    or eax, 0x60000000
    mov cr0, eax
    xor ebx, ebx
write_line:
    xor ecx, ecx
1:  lea eax, [ecx+ebx*4+0x87650000]
    .byte 0x0f, 0x26, 0xe9       /* TR5 <- ECX */
    .byte 0x0f, 0x26, 0xd8       /* TR3 <- EAX */
    add ecx, 4
    cmp ecx, 16
    jb 1b
    mov eax, ebx
    shl eax, 9
    or eax, 0x81980400
    lea ecx, [ebx+1]
    .byte 0x0f, 0x26, 0xe0       /* TR4 <- EAX */
    .byte 0x0f, 0x26, 0xe9
    add ebx, 4
    cmp ebx, 2048
    jb write_line
    inc word ptr es:[0]
read_line:
    sub ebx, 4
    lea ecx, [ebx+2]
    .byte 0x0f, 0x26, 0xe9
    .byte 0x0f, 0x24, 0xe2       /* EDX <- TR4 */
    and edx, -897
    mov eax, ebx
    shl eax, 9
    or eax, 0x81980478           /* tag, V and all four valid bits */
    cmp edx, eax
    jne failed
    xor ecx, ecx
1:  lea eax, [ecx+ebx*4+0x87650000]
    .byte 0x0f, 0x26, 0xe9
    .byte 0x0f, 0x24, 0xda       /* EDX <- TR3 */
    cmp edx, eax
    jne failed
    add ecx, 4
    cmp ecx, 16
    jb 1b
    test ebx, ebx
    jnz read_line
    inc word ptr es:[0]
    mov ecx, 3                   /* flush */
    .byte 0x0f, 0x26, 0xe9
    dec ecx
    .byte 0x0f, 0x26, 0xe9
    .byte 0x0f, 0x24, 0xe2
    cmp edx, 0x81980000          /* preserve tag */
    jne failed
    xor ecx, ecx
    .byte 0x0f, 0x26, 0xe9
    .byte 0x0f, 0x24, 0xda
    cmp edx, 0x87650000          /* preserve data */
    jne failed
    mov cr0, esi
#endif
#endif
    mov dword ptr es:[0], 0x52539821
    jmp failed
