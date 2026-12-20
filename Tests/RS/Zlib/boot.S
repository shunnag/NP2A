/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * PC-compatible reset vector for QEMU. The PC-98 disk uses boot32.S.
 * Both enter the same linked program at 30000h in 32-bit mode. */
#define TCG
#include "../Work/boot.inc"
    cld
    mov esp, 0x1e000   /* reserve the same stack below the workspace */
    mov esi, 0xf0400
    mov edi, 0x30000
    mov ecx, PROGRAM_BYTES
    rep movsb
    mov dword ptr [0x20000], 0
    mov eax, 0x30000
    jmp eax
    .org 0xfff0
    .byte 0xea
    .word 0, 0xf000
    .org 0x10000
