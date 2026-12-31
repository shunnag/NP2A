/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Once halted, a CPU waits for an interrupt even if a peer replaces
 * the sleeping instruction. Then it resumes at the captured next EIP.
 */
    mov edi, 0xbad00007
    cmp esi, 1
    ja park
    jb bsp
    /* AP 1 waits until the BSP has parked. For these two short
     * rendezvous, the delays exceed a complete scheduler quantum. */
1:  cmp dword ptr [0x26004], 1
    jne 1b
    mov ecx, 4096
2:  loop 2b
    mov byte ptr [0x1ff00], 0x90
    mov ecx, 4096
3:  loop 3b
    cmp dword ptr [0x26000], 0
    jne park
    mov dword ptr [0xfee00310], 0
    mov dword ptr [0xfee00300], 0x81
    mov dword ptr [0x26008], 1
    inc edi
    jmp ap_halt

bsp:
    mov dword ptr [0x26004], 1
    jmp bsp_halt
    .org 0x2ff
bsp_halt:
    sti
    hlt                          /* 1ff00 */
    cli
    cmp dword ptr [0x2600c], 0x1ff01
    jne bad
    jmp wake_ap
    .org 0x31f
ap_halt:
    sti
    .byte 0x66, 0x67
    hlt                          /* 1ff22 */
    cli
    cmp dword ptr [0x26010], 0x1ff23
    jne bad
    mov dword ptr [0x26000], 0x52539821
    jmp park

wake_ap:
    cmp dword ptr [0x26008], 1
    jne wake_ap
    mov ecx, 4096
4:  loop 4b
    mov byte ptr [0x1ff22], 0x90
    mov ecx, 4096
5:  loop 5b
    cmp dword ptr [0x26000], 0
    jne park
    mov dword ptr [0xfee00310], 0x01000000
    mov dword ptr [0xfee00300], 0x81
park:
    cli
    hlt
    jmp park
bad:
    mov [0x26000], edi
    jmp park
    .org 0x3b0
ipi:
    mov eax, [esp]
    mov [0x2600c+esi*4], eax
    mov dword ptr [0xfee000b0], 0
    iretd
