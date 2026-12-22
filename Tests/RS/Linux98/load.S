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
    /* Linux/98 2.4.7 bootsect.S can take the hi-reso path on a normal
       machine and pass AX=0x0a10 to INT 18h. setup.S then infers 30
       rows on a 400-line display. Supply the 80x25 loader geometry. */
    mov byte ptr [esi+14], 25
    cld
    mov esi, IMAGE
    mov edi, DESTINATION
    mov ecx, LENGTH
    rep movsb
    mov esi, ebp
    mov eax, KERNEL
    jmp eax
    .org 64
