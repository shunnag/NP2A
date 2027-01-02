/* /E: aligned CPU reads and writes, independent of GDC drawing.
 * See Docs/ja/display-evidence.md for the reported prefetch behaviour.
 * charge_mode verified Ex readback, enabled 16 colours and left CG off.
 * Keep interrupts disabled from the first save through the last restore. */
egc_transfer:
	pushw %es
	call egc_prepare

	/* SAD=3, DAD=6, 23 pixels. Both edges are partial. */
	movw $0x04ac, %dx
	movw $0x0063, %ax
	outw %ax, %dx
	movw $0x04ae, %dx
	movw $22, %ax
	outw %ax, %dx
	movw %es:0x7e00, %ax
	movw %ax, %es:0x7e18
	movw %es:0x7e02, %ax
	movw %ax, %es:0x7e1a

	/* SAD=6, DAD=3, 29 pixels. Read 10 useful bits before the
	 * read/write pairs. Do not reprogram anything between rows. */
	movw $0x04ac, %dx
	movw $0x0036, %ax
	outw %ax, %dx
	movw $0x04ae, %dx
	movw $28, %ax
	outw %ax, %dx
	movw %es:0x7e00, %ax
	movw %es:0x7e02, %ax
	movw %ax, %es:0x7e10
	movw %es:0x7e04, %ax
	movw %ax, %es:0x7e12
	movw %es:0x7e06, %ax
	movw %es:0x7e08, %ax
	movw %ax, %es:0x7e14
	movw %es:0x7e0a, %ax
	movw %ax, %es:0x7e16

	/* Repeat the first row without the extra read. Ten source
	 * bits cannot fill the first thirteen destination bits. */
	movw $0x04ac, %dx
	movw $0x0036, %ax
	outw %ax, %dx
	movw $0x04ae, %dx
	movw $28, %ax
	outw %ax, %dx
	movw %es:0x7e00, %ax
	movw %ax, %es:0x7e0e

	call egc_finish
	popw %es
	ret

/* /E and /B use the same off-screen window. For /B the first
 * word is nonzero to expose unintended reads. Five or six zero words
 * after it record the transfer boundary. */
egc_prepare:
	cld
	xorw %bx, %bx
	movw $OFF(egc_saved), %di
1:	movw OFF(charge_plane)(%bx), %ax
	movw %ax, %es
	movw $OFF(egc_seed), %si
	movw $0x7e00, %bp
	movw $16, %cx
2:	movw %es:(%bp), %ax
	movw %ax, (%di)
	cmpb $0, OFF(do_egc)
	je 3f
	lodsw
	xorw OFF(egc_key)(%bx), %ax
	jmp 4f
3:	xorw %ax, %ax
	cmpw $0x7e00, %bp
	jne 4f
	movw $0x5a39, %ax
4:	movw %ax, %es:(%bp)
	addw $2, %di
	addw $2, %bp
	loop 2b
	addw $2, %bx
	cmpw $8, %bx
	jne 1b

	movw OFF(charge_plane), %ax
	movw %ax, %es
	movb $0x80, %al
	outb %al, $0x7c
	movb $7, %al
	outb %al, $0x6a
	movb $5, %al
	outb %al, $0x6a
	call charge_planes
	movw $0x04a2, %dx
	movw $0x00ff, %ax
	outw %ax, %dx
	movw $0x04a4, %dx
	movw $0x28f0, %ax	/* Shift VRAM reads, ROP = source. */
	cmpb $0, OFF(do_egc)
	jne 1f
	movw $0x0cf0, %ax	/* Shift bus writes, ROP = source. */
1:	outw %ax, %dx
	movw $0x04a8, %dx
	movw $0xffff, %ax
	outw %ax, %dx

	ret

egc_finish:
	call charge_planes
	movb $4, %al
	outb %al, $0x6a
	movb $6, %al
	outb %al, $0x6a
	xorb %al, %al
	outb %al, $0x7c

	xorw %bx, %bx
	movw $OFF(egc_saved), %si
	movw $OFF(egc_got), %di
1:	movw OFF(charge_plane)(%bx), %ax
	movw %ax, %es
	movw $0x7e00, %bp
	movw $16, %cx
2:	movw %es:(%bp), %ax
	movw %ax, (%di)
	lodsw
	movw %ax, %es:(%bp)
	cmpw %ax, %es:(%bp)
	je 3f
	movb $1, OFF(egc_restore_error)
3:	addw $2, %di
	addw $2, %bp
	loop 2b
	addw $2, %bx
	cmpw $8, %bx
	jne 1b
	ret

egc_report:
	say egc_label
	movw $OFF(egc_got+14), %si
	lodsw
	call hex_word
	say egc_rows
	call charge_result
	say egc_control
	lodsw
	call hex_word
	lodsw
	call hex_word
	xorw %bx, %bx
1:	movw OFF(egc_got)(%bx), %ax
	cmpw OFF(egc_want)(%bx), %ax
	jne 2f
	addw $2, %bx
	cmpw $128, %bx
	jne 1b
	jmp 3f
2:	movb $1, OFF(failed)
	call newline
	say egc_bad
	movw %bx, %ax
	shrw $1, %ax
	call hex_byte
	say egc_observed
	movw OFF(egc_got)(%bx), %ax
	call hex_word
	say egc_expected
	movw OFF(egc_want)(%bx), %ax
	call hex_word
3:	cmpb $0, OFF(egc_restore_error)
	je 1f
	movb $1, OFF(failed)
	say egc_restore_bad
1:	jmp newline

do_egc: .byte 0
egc_restore_error: .byte 0
egc_label: .ascii "EGC first=$"
egc_rows: .ascii " rows=$"
egc_control: .ascii " ctrl=$"
egc_bad: .ascii "EGC word=$"
egc_observed: .ascii " got=$"
egc_expected: .ascii " want=$"
egc_restore_bad: .ascii " VRAM restore failed$"
.balign 2
egc_saved: .space 128
egc_got: .space 128
/* Two 3-word sources, guard, no-prefetch, two rows, control, guards.
 * XOR the seed with a separate key on each plane. The DOS test runner
 * checks the expected words with an independent MSB-first pixel copy. */
egc_key: .word 0x0000,0xb6d9,0x683e,0xed2a
egc_seed:
	.word 0x6db1,0xe539,0x1e43,0x971c,0x02bf,0x8d64,0x8abe,0xc35a
	.word 0xc35a,0xe471,0xc35a,0xe471,0xc35a,0xe471,0x12dc,0x6f30
egc_want:
	.word 0x6db1,0xe539,0x1e43,0x971c,0x02bf,0x8d64,0x8abe,0xc35a
	.word 0x694b,0x2acf,0xbd44,0x13f8,0x2d5a,0x3ca7,0x12dc,0x6f30
	.word 0xdb68,0x53e0,0xa89a,0x21c5,0xb466,0x3bbd,0x3c67,0x7583
	.word 0xdf86,0x9c02,0x0b89,0xa535,0x1b81,0x0a7c,0xa405,0xd9e9
	.word 0x058f,0x8d07,0x767d,0xff22,0x6a81,0xe55a,0xe280,0xab64
	.word 0x2878,0x6b3c,0xfc77,0x520b,0xe065,0xf4a0,0x7ae2,0x070e
	.word 0x809b,0x0813,0xf369,0x7a36,0xef95,0x604e,0x6794,0x2e70
	.word 0x007c,0x4398,0xd473,0x7aaf,0x7073,0x6102,0xfff6,0x821a
