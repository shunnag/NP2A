/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Same 12 modes, 512 pairs and per-CPU order as the RSSMP.EXE probe.
 * _run_pair compares both 64-bit results, FCW, FSW and stack depth. */
    fninit
test_mode:
    mov esi, [ebp]
    add esi, [ebp+12]
    cmp esi, 12
    jb 1f
    sub esi, 12
1:  bts [ebp+8], esi
    imul eax, esi, 20
    add eax, ANSWERS
    push 512
    push eax
    call _run_pair
    add esp, 8
    mov [ebp+36+esi], al
    mov eax, 1
    cpuid
    shr ebx, 24
    cmp ebx, [ebp]
    je 2f
    mov byte ptr [ebp+36+esi], 4

    /* Each precision has four cells, one per rounding direction.
       A green letter is written only after all 512 pairs passed. */
2:  mov edi, esi
    shr edi, 2
    imul edi, edi, 28
    add edi, [ebp+4]
    mov ecx, esi
    and ecx, 3
    lea edi, [edi+2*15+ecx*4]
    mov al, '!'
    mov dl, 0x41
    cmp byte ptr [ebp+36+esi], 0
    jne 3f
    bts [ebp+32], esi
    mov eax, 0x5a55444e   /* nearest, down, up, zero */
    shl ecx, 3
    shr eax, cl
    mov dl, 0x81
3:  mov [edi], al
    mov [edi+ATTR], dl
    call progress
    cmp dword ptr [ebp+12], TOTAL
    jb test_mode
