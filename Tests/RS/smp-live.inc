/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Keep a running 32-bit guest with per-CPU timers, stacks, SSE state
 * and separate x87 control words and MSR banks across save, reset, load and backend changes.
 */
    mov ecx, ebp
    mov ebx, 1
    shl ebx, cl
    dec ebx
    mov edi, 0xbad00008
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x200
    mov cr4, eax
    movd xmm0, esi
    /* Use all four rounding directions across the CPU set. Keep
     * ST(0) = +1.5 live over timer interrupts and snapshot transfers. */
    fninit
    mov eax, esi
    and eax, 3
    shl eax, 10
    lea edx, [eax+0x37f]
    test esi, esi
    jnz 3f
    mov edx, 0x007f             /* boot CPU only: 24-bit significand */
3:
    push edx
    fldcw [esp]
    pop edx
    shl eax, 3
    or eax, 0x1f80
    push eax
    ldmxcsr [esp]
    pop eax
    push 0x3fc00000
    fld dword ptr [esp]
    pop eax
    /* Distinguish both halves of all three SYSENTER MSRs on each CPU. */
    mov ecx, 0x174
    mov edx, esi
4:  lea eax, [ecx+esi]
    wrmsr
    inc ecx
    cmp cl, 0x77
    jb 4b
    xor edx, edx
    mov ecx, 0xc0000103
    lea eax, [esi+0x5a5a0000]
    wrmsr
    mov ecx, 0x174
    push esi
    lock bts dword ptr [0x26008], esi
1:  cmp [0x26008], ebx
    jne 1b
    test esi, esi
    jnz 2f
    mov dx, 0x128
    mov al, 2
    out dx, al
    in al, dx
    cmp al, 0x82
    jne bad
    mov eax, [0x4f1]
    mov [0x26028], eax
2:  mov dword ptr [0xfee003e0], 0xb
    mov dword ptr [0xfee00320], 0x20082
    imul eax, esi, 227
    add eax, 40009
    mov [0x26200+esi*4], eax
    mov [0xfee00380], eax
body:
    sti
    hlt
    cli
    mov edi, 0xbad00009
    sub esp, 4
    stmxcsr [esp]
    pop eax
    shr eax, 13
    mov edx, esi
    and edx, 3
    cmp eax, edx
    jne bad
    inc edi
    fld st(0)
    frndint
    sub esp, 4
    fistp dword ptr [esp]
    pop eax
    and edx, 1
    add eax, edx
    cmp eax, 2
    jne bad
    inc edi
    push 0x33000000            /* 2^-25 */
    fld st(0)
    fadd dword ptr [esp]
    fsub st(0), st(1)
    fstp dword ptr [esp]
    pop eax
    xor edx, edx
    test esi, esi
    setnz dl
    imul edx, edx, 0x33000000
    cmp eax, edx
    je 3f
bad:
    mov [0x26000], edi
    mov [0x26024], esi
    cli
    hlt
    jmp bad
3:  mov edi, 0xbad00008
    cmp [esp], esi
    jne bad
    movd eax, xmm0
    cmp eax, esi
    jne bad
4:  rdmsr
    cmp edx, esi
    jne bad
    sub eax, ecx
    cmp eax, esi
    jne bad
    inc ecx
    cmp cl, 0x77
    jb 4b
    test esi, esi
    jnz 1f
    cmp dword ptr [0x26100], 256
    jb 1f
    mov dx, 0x128
    ja 2f
    mov eax, [0x4f1]
    cmp [0x26028], eax
    jne bad
    mov al, 3
    out dx, al
    mov dword ptr [0x26000], 0x52539821
2:  in al, dx
    cmp al, 0x83
    jne bad
1:  rdtscp
    sub ecx, 0x5a5a0000
    cmp ecx, esi
    jne bad
    mov ecx, 0x174
    mov ebp, eax
    push edx
    sub eax, [0x26300+esi*4]
    sbb edx, [0x26400+esi*4]
    jc bad
    pop edx
    mov [0x26300+esi*4], ebp
    mov [0x26400+esi*4], edx
    inc dword ptr [0x26100+esi*4]
    jmp body
    .org 0x3e0
timer:
    lock inc dword ptr [0x26004]
    mov dword ptr [0xfee000b0], 0
    iretd
