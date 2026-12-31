/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * NP2kai ignores physical single-byte writes to 0457h for its IDE
 * workaround. A warm translation or a linear alias must not change it.
 * Synthetic emulator-only test, no IDE disk or ROM needed. */
.intel_syntax noprefix
.text
.code16
    cli
    cld
    push cs
    pop ds
    out 0xf2, al
    lgdt [0x68]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x1fc80
    .short 8
    .org 0x50
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .short 23
    .long 0x1fc50
    .org 0x80
.code32
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x70000
    mov esi, 0x440
    mov edi, 0x30000
    mov ecx, 16
    rep movsd

    mov dword ptr [0x40000], 0x41003
    mov dword ptr [0x40004], 0x42003
    mov edi, 0x41000
    mov eax, 3
    mov ecx, 256
1:  stosd
    add eax, 4096
    loop 1b
    mov dword ptr [0x42014], 3
    mov dword ptr [0x42018], 0x60003
    mov ebp, 0x405000

    mov edx, 0xbad04501
    mov word ptr [0x456], 0x5a00
    mov byte ptr [0x457], 0xab
    cmp word ptr [0x456], 0x5a00
    jne failed

    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    /* First write still has to set the page-table A and D bits. */
    inc edx
    mov byte ptr [ebp+0x457], 0x11
    cmp byte ptr [ebp+0x457], 0x5a
    jne failed
    mov eax, [0x42014]
    and eax, 0x60
    cmp eax, 0x60
    jne failed

    /* Now the DTLB is warm, including the writable bit. */
    inc edx
    mov byte ptr [ebp+0x456], 0x34
    mov byte ptr [ebp+0x457], 0x12
    cmp word ptr [0x456], 0x5a34
    jne failed
    inc edx
    inc byte ptr [ebp+0x457]
    cmp byte ptr [0x457], 0x5a
    jne failed
    /* This is a byte bus rule. Keep word writes and other pages. */
    inc edx
    mov word ptr [ebp+0x456], 0x3789
    mov byte ptr [ebp+0x1457], 0x65
    mov byte ptr [ebp+0x1457], 0x43
    cmp byte ptr [0x60457], 0x43
    jne failed
    cmp word ptr [0x456], 0x3789
    jne failed

    inc edx
    lea edi, [ebp+0x440]
    mov ecx, 64
    mov al, 0x88
    rep stosb
    cmp word ptr [0x456], 0x3788
    jne failed
    cmp byte ptr [0x458], 0x88
    jne failed

    inc edx
    mov ebx, 64
2:  lea esi, [ebp+0x440]
    mov ecx, 64
3:  mov [esi], bl
    inc esi
    dec ecx
    jnz 3b
    dec ebx
    jnz 2b
    cmp word ptr [0x456], 0x3701
    jne failed
    cmp byte ptr [0x458], 1
    jne failed
    mov edx, 0x52539821
failed:
    mov esi, 0x30000
    mov edi, 0x440
    mov ecx, 16
    rep movsd
    mov [0x26000], edx
1:  hlt
    jmp 1b
