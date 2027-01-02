/* /L. Test direct FIGS/FIGD commands on the last 768 bytes of the
 * blue plane, after a BIOS switch to 640 x 400. Do not touch the
 * display pitch. Use 54Dh bit 2 to predict the word stride. */
figures:
	pushw %es
	movw $0xa800, %ax
	movw %ax, %es
	cld
	movw $0x7d00, %di
	movw $OFF(buffer_a), %si
	movw $384, %cx
	xorw %ax, %ax
1:	movw %es:(%di), %bx
	movw %bx, (%si)
	addw $2, %si
	stosw
	loop 1b

	movw $OFF(segment_sequence), %si
	call issue
	jc figures_exit
	movw $OFF(end_dot), %di
	call cursor
	jc figures_exit
	movw $OFF(continue_sequence), %si
	call issue
	jc figures_exit
	movw $OFF(follow_dot), %di
	call cursor
	jc figures_exit
	movw $OFF(restart_sequence), %si
	call issue
	jc figures_exit
	call idle
	jc figures_exit

	movw %es:0x7d10, %ax
	movw %ax, OFF(line_samples)
	movw $80, %bx
	cmpb $0, OFF(clock_mode)
	je 1f
	addw %bx, %bx
1:	movw %es:0x7d12(%bx), %ax
	movw %ax, OFF(line_samples+2)
	addw %bx, %bx
	movw %es:0x7d12(%bx), %ax
	movw %ax, OFF(line_samples+4)
	movw %es:0x7f60, %ax
	movw %ax, OFF(line_samples+6)
	movw %es:0x7f62, %ax
	movw %ax, OFF(line_samples+8)
figures_exit:
	pushfw
	movw $0x7d00, %di
	movw $OFF(buffer_a), %si
	movw $384, %cx
	rep movsw
	popfw
	popw %es
	jnc 1f
	jmp gdc_error

1:	say dda_label
	movw OFF(line_samples), %ax
	expect 0x0300
	call hex_word
	movw OFF(line_samples+2), %ax
	expect 0x00f0
	call hex_word
	movw OFF(line_samples+4), %ax
	expect 0x0008
	call hex_word
	say next_label
	movw OFF(end_dot), %ax
	cmpb $0, OFF(clock_mode)
	jne 1f
	expect 0x7ed9
	jmp 2f
1:	expect 0x7f29
2:	cmpw OFF(follow_dot), %ax
	je 1f
	movb $1, OFF(failed)
1:	call hex_word
	movb OFF(end_dot+2), %al
	orb OFF(follow_dot+2), %al
	andw $3, %ax
	expect 0
	movw OFF(end_dot+3), %ax
	expect 0x0010
	call hex_word
	movw OFF(follow_dot+3), %ax
	expect 0x0020
	call hex_word
	say restart_label
	movw OFF(line_samples+6), %ax
	expect 0xffff
	call hex_word
	movw OFF(line_samples+8), %ax
	expect 0
	call hex_word
	jmp newline

/* Six pixels along a 12 by 3 slope. The next step lands on
 * row two, dot four in the next word. */
segment_sequence:
	.byte 3,0x49,0x88,0x7e,0xe0
	.byte 2,0x78,0xff,0xff
	.byte 0,0x23
	.byte 9,0x4c,9,5,0,0xfa,0x3f,0xee,0x3f,6,0
	.byte 0,0x6c,0xff
continue_sequence:
	.byte 1,0x4c,2
	.byte 0,0x6c,0xff
/* Abandon the first list. DC must be zero for the second one. */
restart_sequence:
	.byte 3,0x49,0xb0,0x7f,0
	.byte 2,0x4a,0xff,0xff
	.byte 9,0x4c,10,3,0,0xfa,0x3f,0xee,0x3f,6,0
	.byte 1,0x4c,2
	.byte 2,0x20,0xff,0xff,0xff
dda_label: .ascii "DDA dots=$"
next_label: .ascii " next=$"
restart_label: .ascii " restart=$"
end_dot: .space 5
follow_dot: .space 5
line_samples: .space 10
do_figures: .byte 0

/* /C, /B and /E require EGC, 16 colours and flip-flop readback.
 * Use VRAM outside 640 x 400. No DOS calls until
 * the charger has been turned off and the old words restored. */
charger:
	/* Start in compatible, planar mode. Do not discard a program's
	 * extended-mode plane mask. Wait for the slave before changing CG. */
	movw $0xa0, %dx
	call idle
	jnc 1f
	jmp gdc_error
1:	pushfw
	cli
	movb $10, %al
	call ff2_read
	jnz 2f
	movb $7, %al
	call ff2_read
	jz 3f
2:	popfw
	movb $1, OFF(failed)
	say no_ff2
	ret
3:	call charge_mode
	jnc 1f
	call charge_reset
	popfw
	movb $1, OFF(failed)
	say gate_bad
	movb OFF(mode_bits), %al
	call hex_byte
	jmp newline
1:	cmpb $0, OFF(do_egc)
	je 1f
	call egc_transfer
	cmpb $0, OFF(do_vram)
	je 2f
	cmpb $0, OFF(egc_restore_error)
	jne 2f
	/* CG is off. /V masks interrupts for one block at a time. */
	popfw
	call vr_measure
	pushfw
	cli
2:	call charge_reset
	popfw
	jmp egc_report
1:	cmpb $0, OFF(do_bus)
	je 1f
	/* Do not double the longest IRQ-off interval. At this point
	 * each finished trial has disabled CG and restored all planes. */
	movw $OFF(bus_results), %di
	movw $67, %ax
	call bus_probe
	jc 2f
	popfw
	pushfw
	cli
	movw $OFF(bus_results)+12, %di
	movw $83, %ax
	call bus_probe
	jnc 1f
2:	call charge_reset
	popfw
	cmpb $0, OFF(egc_restore_error)
	je 2f
	movb $1, OFF(failed)
	say egc_restore_bad
	jmp newline
2:	jmp gdc_error
1:	popfw
	pushw %es
	movw $OFF(charge_save), %di
	call charge_init
	movb $0x81, %al
	movw $OFF(tdw_sequence), %si
	call charge_draw
	jc charge_restore
	movw $OFF(charge_tdw), %di
	call charge_init
	movb $0xc2, %al
	movw $OFF(rmw_sequence), %si
	call charge_draw

charge_restore:
	pushfw
	xorw %bx, %bx
1:	movw OFF(charge_plane)(%bx), %ax
	movw %ax, %es
	movw %es:0x7f70, %ax
	movw %ax, OFF(charge_rmw)(%bx)
	movw OFF(charge_save)(%bx), %ax
	movw %ax, %es:0x7f70
	addw $2, %bx
	cmpw $8, %bx
	jne 1b
	call charge_reset
	popfw
	popw %es
	jnc 1f
	jmp gdc_error
1:	movw $OFF(charge_tdw), %si
	movw $OFF(charge_want), %di
	pushw %es
	pushw %ds
	popw %es
	movw $8, %cx
	repe cmpsw
	popw %es
	je 1f
	movb $1, OFF(failed)
1:	say gate_msg
	movb OFF(mode_bits), %al
	call hex_byte
	say tdw_label
	movw $OFF(charge_tdw), %si
	call charge_result
	say rmw_label
	movw $OFF(charge_rmw), %si
	call charge_result
	call newline
	cmpb $0, OFF(do_bus)
	je 1f
	jmp bus_report
1:	ret

charge_result:
	movw $4, %cx
1:	lodsw
	call hex_word
	loop 1b
	ret

charge_init:
	cld
	xorw %bx, %bx
1:	movw OFF(charge_plane)(%bx), %ax
	movw %ax, %es
	movw %es:0x7f70, %ax
	movw %ax, (%di)
	movw $0xc35a, %es:0x7f70
	addw $2, %di
	addw $2, %bx
	cmpw $8, %bx
	jne 1b
	ret

charge_draw:
	pushfw
	cli
	outb %al, $0x7c
	movb $0x5a, %al
	outb %al, $0x7e
	movb $0xb1, %al
	outb %al, $0x7e
	movb $0x03, %al
	outb %al, $0x7e
	movb $0xf0, %al
	outb %al, $0x7e
	call issue
	jc 1f
	call idle
1:	movb $0, %al
	outb %al, $0x7c
	jnc 2f
	popfw
	stc
	ret
2:	popfw
	clc
	ret

tdw_sequence:
	.byte 3,0x49,0xb8,0x7f,0
	.byte 2,0x78,0xff,0xff
	.byte 0,0x23
	.byte 1,0x4c,2
	.byte 0,0x6c,0xff
rmw_sequence:
	.byte 3,0x49,0xb8,0x7f,0
	.byte 2,0x4a,0x03,0xa1
	.byte 1,0x4c,2
	.byte 2,0x23,0xff,0xff,0xff
charge_plane: .word 0xa800,0xb000,0xb800,0xe000
charge_want: .word 0xc35a,0xb1b1,0x0303,0xf0f0,0x425a,0xc35a,0x431a,0xc2da
charge_save: .space 8
charge_tdw: .space 8
charge_rmw: .space 8
was_analog: .byte 0
do_charger: .byte 0
gate_msg: .ascii "CHG gate=$"
no_ff2: .ascii "/C /B /E need planar PC-9821, compatible EGC mode and 09A0h.\r\n$"
gate_bad: .ascii "09A0/EGC check failed, no charger transfer. gate=$"
tdw_label: .ascii " TDW=$"
rmw_label: .ascii " RMW=$"

/* Get bit 0 at selector AL. Port 09A0h also carries the GDC clock. */
ff2_read:
	movw $0x09a0, %dx
	outb %al, %dx
	inb %dx, %al
	andb $1, %al
	ret

/* PC-9800 Technical Data Book HARDWARE, pp. 193-194. Set the
 * plane mask with CG and Ex active before asking to clear Ex,
 * including the attempt made with the write gate locked. */
charge_planes:
	movw $0x04a0, %dx
	movw $0xfff0, %ax
	outw %ax, %dx
	ret
charge_sample:
	movb $7, %al
	call ff2_read
	shlb $1, %bl
	orb %al, %bl
	ret

charge_mode:
	movb $4, %al
	call ff2_read
	movb %al, OFF(was_analog)
	movb $8, %al
	call ff2_read
	addb $6, %al
	movb %al, OFF(was_write)
	/* Reject stuck-low readback and missing 16-colour support
	 * before enabling CG. No reads or writes to VRAM in this block. */
	movb $7, %al
	outb %al, $0x6a
	movb $8, %al
	call ff2_read
	jz 2f
	movb $6, %al
	outb %al, $0x6a
	movb $8, %al
	call ff2_read
	jnz 2f
	movb $1, %al
	outb %al, $0x6a
	movb $4, %al
	call ff2_read
	jz 2f

	xorb %bl, %bl
	movb $0x80, %al
	outb %al, $0x7c
	movb $5, %al
	outb %al, $0x6a
	call charge_sample	/* Locked, still compatible. */
	movb $7, %al
	outb %al, $0x6a
	movb $5, %al
	outb %al, $0x6a
	call charge_sample	/* Write enabled, now extended. */
	call charge_planes
	movb $6, %al
	outb %al, $0x6a
	movb $4, %al
	outb %al, $0x6a
	call charge_sample	/* Locked, still extended. */
	movb $7, %al
	outb %al, $0x6a
	call charge_planes
	movb $4, %al
	outb %al, $0x6a
	call charge_sample	/* Write enabled, back to compatible. */
	movb $6, %al
	outb %al, $0x6a
	xorb %al, %al
	outb %al, $0x7c
	movb %bl, OFF(mode_bits)
	cmpb $6, %bl
	jne 2f
	clc
	ret
2:	stc
	ret

charge_reset:
	movb OFF(was_write), %al
	outb %al, $0x6a
	movb OFF(was_analog), %al
	outb %al, $0x6a
	ret
mode_bits: .byte 0
was_write: .byte 0
