/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * A Linux/98 boot protocol 2.02 high-load shim, placed at code32_start.
 * The official bootsector loads our tail through INT 1Bh and INT 1Fh.
 * Preserve ESI (boot params) and EBX. No stack or BIOS from this point.
 */
.intel_syntax noprefix
.code32
.text
    mov ebp, esi
    mov ax, 0x18
    mov ds, ax
    mov es, ax
    cld
    mov esi, IMAGE
    mov edi, DESTINATION
    mov ecx, LENGTH
    rep movsb
    mov esi, ebp
    mov eax, KERNEL
    jmp eax
    .org 64
