/* N98 /V. One 128-word block between two ARTIC samples, repeated
 * 256 times. Clear the charger before restoring IF on each block.
 * The ordinary path only touches the blue plane. /E /V also checks
 * R/G/E after the 16-colour and EGC gates have passed in charger. */
.set VR_SRC, 0x7d80
.set VR_DST, 0x7e80
.set VR_RAM, buffer_a+4096
.set VR_OUT, buffer_a+4352

vr_plain:
	movw $0xa0, %dx
	call idle
	jnc vr_measure
	jmp gdc_error

vr_measure:
	pushw %es
	cld
	movw $2, OFF(vr_planes)
	cmpb $0, OFF(do_egc)
	je 1f
	movw $8, OFF(vr_planes)
1:	/* Save both windows and the word on either side. */
	xorw %bx, %bx
	movw $OFF(buffer_a), %si
2:	movw OFF(charge_plane)(%bx), %ax
	movw %ax, %es
	movw $VR_SRC-2, %di
	movw $258, %cx
3:	movw %es:(%di), %ax
	movw %ax, (%si)
	addw $2, %di
	addw $2, %si
	loop 3b
	addw $2, %bx
	cmpw OFF(vr_planes), %bx
	jb 2b

	pushw %ds
	popw %es
	movw $OFF(VR_RAM), %di
	xorw %bx, %bx
	call vr_seed
	movw $0, OFF(vr_mode)
vr_next:
	/* Reset all destinations and put a different ramp on each plane. */
	xorw %bx, %bx
1:	movw OFF(charge_plane)(%bx), %ax
	movw %ax, %es
	movw $0x32ed, %es:VR_SRC-2
	movw $0xb64c, %es:VR_DST+256
	movw $VR_SRC, %di
	call vr_seed
	addw $2, %bx
	cmpw OFF(vr_planes), %bx
	jb 1b
	movw OFF(charge_plane), %ax
	movw %ax, %es
	movw OFF(vr_mode), %bx
	cmpw $4, %bx
	jae 2f
	pushw %ds
	popw %es
2:	movw $256, %bp
vr_repeat:
	pushfw
	cli
	cmpw $10, %bx
	jb 1f
	call vr_enable
1:	movw $OFF(VR_RAM), %si
	movw $OFF(VR_OUT), %di
	cmpw $4, %bx
	jb 2f
	movw $VR_DST, %di
	cmpw $6, %bx
	jb 2f
	movw $VR_SRC, %si
2:	movw $128, %cx
	orw %bx, %bx
	jnz 3f
	xorw %cx, %cx
3:	call start_clock
	movw $0x5aa5, %ax
	call *OFF(vr_block)(%bx)
	call stop_clock
	cmpw $10, %bx
	jb 4f
	cmpw $14, %bx
	jne 5f
	call charge_planes
	movb $4, %al
	outb %al, $0x6a
	movb $6, %al
	outb %al, $0x6a
5:	xorb %al, %al
	outb %al, $0x7c
4:	popfw
	movw %bx, %di
	addw %di, %di
	movw OFF(elapsed), %ax
	addw %ax, OFF(vr_times)(%di)
	movb OFF(elapsed+2), %al
	adcb %al, OFF(vr_times+2)(%di)
	jnc 6f
	movb $1, OFF(no_clock)
6:	decw %bp
	jz 7f
	jmp vr_repeat
7:	call vr_verify
	addw $2, %bx
	movw %bx, OFF(vr_mode)
	cmpw $10, %bx
	jb 8f
	cmpw $2, OFF(vr_planes)
	je vr_restore
	cmpw $16, %bx
	je vr_restore
8:	jmp vr_next

vr_restore:
	movw $OFF(buffer_a), %si
	xorw %bx, %bx
1:	movw OFF(charge_plane)(%bx), %ax
	movw %ax, %es
	movw $VR_SRC-2, %di
	movw $258, %cx
2:	lodsw
	movw %ax, %es:(%di)
	cmpw %ax, %es:(%di)
	je 3f
	movb $1, OFF(failed)
	movb $1, OFF(vr_restore_bad)
3:	addw $2, %di
	loop 2b
	addw $2, %bx
	cmpw OFF(vr_planes), %bx
	jb 1b
	popw %es
	ret

/* BX is twice the plane number. DI points to two adjacent blocks. */
vr_seed:
	movw OFF(vr_first)(%bx), %ax
	movw $128, %cx
1:	stosw
	addw $0x0101, %ax
	loop 1b
	movw $0xc35a, %ax
	movw $128, %cx
	rep stosw
	ret

vr_move:
	rep movsw
	ret
vr_video:
	rep movsw %es:(%si), %es:(%di)
	ret
vr_store:
	rep stosw
	ret

vr_enable:
	movb $0x80, %al
	cmpw $12, %bx
	jne 1f
	movb $0xc0, %al
1:	outb %al, $0x7c
	cmpw $14, %bx
	je 2f
	movw $OFF(vr_tile), %si
	movw $4, %cx
1:	lodsw
	outb %al, $0x7e
	loop 1b
	ret
2:	movb $7, %al
	outb %al, $0x6a
	movb $5, %al
	outb %al, $0x6a
	call charge_planes
	movw $0x04a2, %dx
	movw $0x00ff, %ax
	outw %ax, %dx
	movw $0x04a4, %dx
	movw $0x28f0, %ax
	outw %ax, %dx
	movw $0x04a8, %dx
	movw $0xffff, %ax
	outw %ax, %dx
	movw $0x04ac, %dx
	xorw %ax, %ax
	outw %ax, %dx
	movw $0x04ae, %dx
	movw $2047, %ax
	outw %ax, %dx
	ret

/* Keep checking even after a failure. Never skip the restoration. */
vr_verify:
	pushw %bx
	cmpw $4, %bx
	jae 2f
	movw $OFF(VR_RAM), %si
	movw $OFF(VR_OUT), %di
	movw $128, %cx
1:	movw $0xc35a, %ax
	orw %bx, %bx
	jz 3f
	lodsw
3:	scasw
	jne 4f
	loop 1b
	jmp 2f
4:	jmp vr_wrong
2:	xorw %bx, %bx
vr_plane:
	movw OFF(charge_plane)(%bx), %ax
	movw %ax, %es
	cmpw $0x32ed, %es:VR_SRC-2
	jne vr_wrong
	cmpw $0xb64c, %es:VR_DST+256
	jne vr_wrong
	movw OFF(vr_first)(%bx), %dx
	movw $VR_SRC, %di
	movw OFF(vr_mode), %si
	movw $128, %cx
1:	cmpw %dx, %es:(%di)
	jne vr_wrong
	movw $0xc35a, %ax
	cmpw $4, %si
	jb 3f
	cmpw $10, %si
	jae 4f
	orw %bx, %bx
	jnz 3f
	movw $0x5aa5, %ax
	cmpw $8, %si
	je 3f
	jmp 2f
4:	cmpw $14, %si
	je 2f
	movw OFF(vr_tile)(%bx), %ax
	cmpw $12, %si
	jne 3f
	andw $0x5aa5, %ax
	orw $(0xc35a & 0xa55a), %ax
	jmp 3f
2:	movw %dx, %ax
3:	cmpw %ax, %es:256(%di)
	jne vr_wrong
	addw $0x0101, %dx
	addw $2, %di
	loop 1b
	addw $2, %bx
	cmpw OFF(vr_planes), %bx
	jb vr_plane
	popw %bx
	ret
vr_wrong:
	/* Bit i identifies the mode. */
	popw %bx
	movw %bx, %cx
	shrw $1, %cx
	movb $1, %al
	shlb %cl, %al
	orb %al, OFF(vr_errors)
	movb $1, OFF(failed)
	ret

vr_report:
	cmpw $0, OFF(vr_planes)
	je 1f
	say vr_label
	movw $OFF(vr_times), %si
	movw $5, %cx
	call vr_values
	call newline
	say vr_check
	movb OFF(vr_errors), %al
	call hex_byte
	say vr_restored
	movb OFF(vr_restore_bad), %al
	call hex_byte
	cmpw $8, OFF(vr_planes)
	jne 2f
	say vr_cg
	movw $3, %cx
	call vr_values
2:
	jmp newline
1:	ret

vr_values:
1:	say vr_space
	cmpb $0, OFF(no_clock)
	jne 2f
	movw OFF(vr_times+4), %ax
	orb OFF(vr_times+6), %al
	jz 2f
	movb 2(%si), %al
	call hex_byte
	movw (%si), %ax
	call hex_word
	jmp 3f
2:	say vr_na
3:	addw $4, %si
	loop 1b
	ret

.balign 2
vr_block:
	.word OFF(vr_move), OFF(vr_move), OFF(vr_move), OFF(vr_video)
	.word OFF(vr_store), OFF(vr_store), OFF(vr_store), OFF(vr_video)
vr_tile: .word 0x5a5a, 0xb1b1, 0x0303, 0xf0f0
vr_first: .word 0x4183, 0x2e46, 0x735b, 0xba9c
vr_planes: .word 0
vr_mode: .word 0
vr_times: .space 32
do_vram: .byte 0
vr_errors: .byte 0
vr_restore_bad: .byte 0
vr_label: .ascii "VR 32K words base RAM toB BtoB fill=$"
vr_cg: .ascii " TDW RMW EGC=$"
vr_check: .ascii "VR check=$"
vr_restored: .ascii " restore=$"
vr_na: .ascii "N/A$"
vr_space: .ascii " $"
