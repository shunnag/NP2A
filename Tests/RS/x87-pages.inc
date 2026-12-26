/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Warm and cold x87 operands, page faults and two mappings of code. */
    mov dword ptr [0x28070], 0x0008ff80
    mov dword ptr [0x28074], 0x00018e00
    lidt [0x1fc6e]
    mov dword ptr [0x50000], 0x51003
    xor ecx, ecx
    mov eax, 3
1:  mov [0x51000+ecx*4], eax
    add eax, 4096
    inc ecx
    cmp ecx, 256
    jb 1b
    mov dword ptr [0x51104], 0x60003
    mov dword ptr [0x51108], 0x40003
    mov eax, 0x50000
    mov cr3, eax
    mov eax, cr0
    and eax, -13
    or eax, 0x80010000
    mov cr0, eax
    fninit
    xor ebp, ebp

    /* Only the last byte of the binary80 store is on the second page. */
    mov dword ptr [0x60000], 0x91929394
    mov byte ptr [0x40ff6], 0xa5
    fld1
    fstp tbyte ptr [0x40ff7]
    cmp byte ptr [0x40ff6], 0xa5
    jne failed
    cmp dword ptr [0x60000], 0x9192933f
    jne failed
    fld tbyte ptr [0x40ff7]
    fistp dword ptr [0x48000]
    cmp dword ptr [0x48000], 1
    jne failed

    /* The descending loop can finish two reads on the warm page.
       The third must fault before modifying the partial sum. */
    inc edi
    mov dword ptr [0x40ffc], 3
    mov dword ptr [0x41000], 5
    mov dword ptr [0x41004], 7
    mov dword ptr [0x51100], 0
    invlpg [0x40000]
    xor ebx, ebx
    mov esi, 0x40ffc
    mov ecx, 3
    fldz
x87_read:
    fiadd dword ptr [0x40ff8+ecx*4]
    dec ecx
    jnz x87_read
    cmp ebp, 1
    jne failed
    fnstenv [0x48020]
    .byte 0x81, 0x3d
    .long 0x4802c
    .long 0x1fc00 + (x87_read - start)
    jne failed
    cmp dword ptr [0x48034], 0x40ffc
    jne failed
    cmp word ptr [0x48038], 16
    jne failed
    fistp dword ptr [0x48000]
    cmp dword ptr [0x48000], 15
    jne failed

    /* Warm read-only mapping with CR0.WP. Retry exactly once, without
       popping ST(0) until the write actually succeeds. */
    inc edi
    mov dword ptr [0x51104], 0x60001
    invlpg [0x41000]
    mov ebx, 3
    mov esi, 0x41000
    mov eax, [esi]
    fld1
    fld1
    faddp st(1), st(0)
    fstp qword ptr [esi]
    cmp ebp, 2
    jne failed
    cmp dword ptr [0x60004], 0x40000000
    jne failed
    fnstsw ax
    test ax, 0x3841
    jne failed
    test dword ptr [0x51104], 0x40
    jz failed

    /* A series ends in register operations. FIP is the last one,
       FDP the last RAM operand. FNSTSW AX must not replace either. */
    inc edi
    fld qword ptr [esi]
    fld1
    faddp st(1), st(0)
series_last:
    fchs
    fnstsw ax
    test ax, 0x41
    jnz failed
    fnstenv [0x48020]
    .byte 0x81, 0x3d
    .long 0x4802c
    .long 0x1fc00 + (series_last - start)
    jne failed
    cmp dword ptr [0x48034], esi
    jne failed
    fistp dword ptr [0x48000]
    cmp dword ptr [0x48000], -3
    jne failed

    /* A writable alias replaces DEC/JNZ with INC/RET. */
    inc edi
    mov dword ptr [0x40000], 0x200615db  /* FIST dword [0x42006] */
    mov dword ptr [0x40004], 0x754b0004
    mov dword ptr [0x40008], 0x9090c3f7
    mov dword ptr [0x48000], 0x40c3c343
    fild dword ptr [0x48000]
    mov byte ptr [0x4200a], 0x90
    mov ebx, 5
    mov eax, 0x40000
    call eax
    cmp ebx, 6
    jne failed
    /* The store is now inside a series. FABS, FIST [0x42008],
       FLD1, RET. The FIST replaces FLD1 with INC EBX and RET. */
    inc edi
    mov dword ptr [0x40000], 0x15dbe1d9
    mov dword ptr [0x40004], 0x00042008
    mov dword ptr [0x40008], 0x90c3e8d9
    mov eax, 0x40000
    call eax
    cmp ebx, 7
    jne failed
    fstp st(0)
    fnstsw ax
    test ax, 0x3841
    jne failed
    jmp x87_pages_ok
    .org 0x380
    mov edx, cr2
    cmp edx, esi
    jne failed
    pop edx
    cmp edx, ebx
    jne failed
    inc ebp
    test ebx, ebx
    jnz 2f
    cmp ecx, 1
    jne failed
    mov dword ptr [0x51100], 0x40003
    jmp 3f
2:  mov dword ptr [0x51104], 0x60003
3:  invlpg [esi]
    iretd
x87_pages_ok:
