/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * 32-bit DOS Protected Mode Interface client without a compiler runtime.
 * Requires a separately supplied 32-bit DPMI host, e.g. CWSDPMI r7. */
.intel_syntax noprefix
.text
.code16
start:
    cld
    mov sp, 0xeffe
    mov byte ptr [0x510], 1
    push ds
    pop es
    mov bx, 0xf00            /* leave space above our COM program */
    mov ah, 0x4a
    int 0x21
    jc bad16
    inc byte ptr [0x510]
    mov ax, 0x1687
    int 0x2f
    test ax, ax
    jnz bad16
    test bl, 1
    jz bad16
    mov [0x500], di
    mov [0x502], es
    inc byte ptr [0x510]
    test si, si
    jz 1f
    mov bx, si
    mov ah, 0x48
    int 0x21
    jc bad16
    mov es, ax
1:  inc byte ptr [0x510]
    mov ax, 1
    .byte 0xff,0x1e
    .short 0x500             /* call far [500h], enter protected mode */
    jc bad16
    inc byte ptr [0x510]
    mov bx, cs
    mov ax, 0xa              /* create alias for our 16-bit entry */
    int 0x31
    jc bad16
    mov bx, ax
    inc byte ptr [0x510]
    mov cx, 0x40fb          /* present, DPL 3, code, read, 32-bit */
    mov ax, 9
    int 0x31
    jc bad16
    push bx
    push 0x200
    .byte 0xcb               /* RETF with a 16-bit offset and selector */
bad16:
    mov al, [0x510]
    mov ah, 0x4c
    int 0x21

    .org 0x100
.code32
entry32:
    mov byte ptr [0x510], 7
    mov ax, cs
    and ax, 3
    cmp ax, 3
    jne bad32
    inc byte ptr [0x510]
    mov ax, 0x501            /* allocate 128 KiB, BX:CX = linear address */
    mov bx, 2
    xor cx, cx
    int 0x31
    jc bad32
    mov [0x504], si
    mov [0x506], di
    mov [0x508], bx
    mov [0x50a], cx
    inc byte ptr [0x510]
    xor eax, eax
    mov ecx, 1
    int 0x31
    jc bad32
    mov bx, ax
    mov [0x50c], ax
    inc byte ptr [0x510]
    mov cx, [0x508]
    mov dx, [0x50a]
    mov ax, 7
    int 0x31
    jc bad32
    inc byte ptr [0x510]
    mov cx, 1
    mov dx, 0xffff
    mov ax, 8
    int 0x31
    jc bad32
    inc byte ptr [0x510]
    mov cx, 0x40f3
    mov ax, 9
    int 0x31
    jc bad32
    mov es, bx
    inc byte ptr [0x510]
    cld
    mov ebp, 48
round:
    mov eax, 0x52539821
    xor eax, ebp
    mov ecx, 32768
    xor edi, edi
1:  stosd
    rol eax, 5
    add eax, 0x80286
    dec ecx
    jnz 1b
    xor edi, edi
    mov ebx, 0x52539821
    xor ebx, ebp
    mov ecx, 32768
2:  cmp es:[edi], ebx
    jne bad32
    rol ebx, 5
    add edi, 4
    add ebx, 0x80286
    dec ecx
    jnz 2b
    cmp ebx, eax
    jne bad32
    dec ebp
    jnz round
    inc byte ptr [0x510]
    xor eax, eax
    mov es, ax
    mov bx, [0x50c]
    inc ax
    int 0x31
    jc bad32
    inc byte ptr [0x510]
    mov si, [0x504]
    mov di, [0x506]
    mov ax, 0x502
    int 0x31
    jc bad32
    mov eax, 0x4c25          /* the parent shell must observe exactly 37 */
    int 0x21
bad32:
    mov al, [0x510]
    mov ah, 0x4c
    int 0x21
