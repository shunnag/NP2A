/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The same branch graph and self-modifying immediate straddle two
 * unpaged 4 KiB ranges, once in low RAM and once inside the HMA. */
    mov edx, 0x40000
again:
    push edi
    .byte 0xbe
    .long 0x1fc00 + (body - start)
    .byte 0xbf
    .long body - immediate - 2
    add edi, edx
    mov ebp, edi
    .byte 0xb9
    .long tail - body
    rep movsb
    pop edi
    mov ebx, 0x35000
    mov esi, 0x11223344
    mov ecx, 12288
    call ebp
    jne failed
    cmp dword ptr [ebx], esi
    jne failed
    inc edi
    /* Change the split immediate externally, then from an earlier
       branch of the running code. Neither stale half may be used. */
    mov esi, 0xaabb3344
    mov [edx-2], esi
    mov ecx, 4096
    call ebp
    jne failed
    inc edi
    lea ebx, [edx-2]
    mov esi, 0x55aa9821
    mov ecx, 4096
    call ebp
    jne failed
    cmp [edx-2], esi
    jne failed
    inc edi
    cmp edx, 0x108000
    je done
    mov edx, 0x108000
    jmp again
body:
    test ecx, 1
    jz second
    mov [ebx], esi
    jmp target
second:
    mov [ebx], esi
    cmp esi, [ebx]
    jne leave_body
target:
    .byte 0xb8                  /* mov eax,imm32 */
immediate:
    .long 0x11223344
    cmp eax, esi
    jne leave_body
    dec ecx
    jnz body
leave_body:
    ret
tail:
done:
