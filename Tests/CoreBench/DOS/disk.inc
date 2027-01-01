/* Read-only INT 1Bh probes, only on the fixed boot unit. No reset,
 * format, parameter setting or writes, even on the error path. */
disk_check:
	xorw %ax, %ax
	movw %ax, %es
	movb %es:0x584, %al
	pushw %ds
	popw %es
	movb %al, OFF(hd_unit)
	andb $0xf0, %al
	cmpb $0x80, %al
	je 1f
	cmpb $0xa0, %al
	je 1f
	say hd_skip
	ret
1:	movb $1, OFF(hd_step)
	movb OFF(hd_unit), %al
	movb $0x84, %ah
	xorw %bx, %bx
	xorw %cx, %cx
	xorw %dx, %dx
	pushw %ds
	pushw %es
	int $0x1b
	popw %es
	popw %ds
	cld
	jc hd_bad_geometry
	jcxz hd_bad_geometry
	testb %dh, %dh
	jz hd_bad_geometry
	testb %dl, %dl
	jz hd_bad_geometry
	cmpw $256, %bx
	jb hd_bad_geometry
	cmpw $4096, %bx
	ja hd_bad_geometry
	movw %bx, %di
	decw %di
	testw %bx, %di
	jz 2f
hd_bad_geometry:
	jmp hd_error
2:	movw %bx, OFF(hd_size)
	movw %cx, OFF(hd_cyl)
	movw %dx, OFF(hd_hs)
	/* Two physical 4 KiB boundaries within N98's existing scratch
	 * memory. No sector crosses a 64 KiB DMA page. */
	movw %ds, %ax
	movb $4, %cl
	shlw %cl, %ax
	addw $OFF(buffer_a), %ax
	negw %ax
	andw $4095, %ax
	addw $OFF(buffer_a), %ax
	movw %ax, %bp
	call start_clock
	/* Compare the first sector via absolute and relative addressing.
	 * Initialise the second buffer to the complement of the first. */
	movb $2, OFF(hd_step)
	xorw %cx, %cx
	xorw %dx, %dx
	movw $0x2600, %ax
	call hd_int
	jc hd_read_error
	movw %bp, %si
	leaw 4096(%bp), %di
	movw %bx, %cx
1:	lodsb
	notb %al
	stosb
	loop 1b
	movb $3, OFF(hd_step)
	addw $4096, %bp
	movw $0x2680, %ax
	call hd_int
	jc hd_read_error
	movw %bp, %di
	subw $4096, %bp
	movw %bp, %si
	movw %bx, %cx
	repe cmpsb
	movb $4, OFF(hd_step)
	jne hd_read_error
	/* VERIFY must not touch the transfer buffer. */
	movw %bp, %di
	movw $0xa55a, %ax
	movw $2048, %cx
	rep stosw
	movb $5, OFF(hd_step)
	movw $0x0100, %ax
	call hd_int
	jc hd_read_error
	call hd_guard
	je 2f
hd_read_error:
	jmp hd_error
2:	movb $6, OFF(hd_step)
	movw OFF(hd_cyl), %cx
	decw %cx
	movw OFF(hd_hs), %dx
	subw $0x0101, %dx
	movw $0x2100, %ax
	call hd_int
	jc hd_error
	call hd_guard
	jne hd_error
	/* First invalid sector on the last track. BIOS status varies.
	 * Require a set carry and report the returned AH verbatim. */
	movb $7, OFF(hd_step)
	incb %dl
	movw $0x2100, %ax
	call hd_int
	jnc hd_error
	movb %ah, OFF(hd_end)
	call hd_guard
	jne hd_error
	call stop_clock
	say hd_label
	movb OFF(hd_unit), %al
	call hex_byte
	say hd_shape
	movw OFF(hd_size), %ax
	call hex_word
	movw OFF(hd_cyl), %ax
	call hex_word
	movw OFF(hd_hs), %ax
	call hex_word
	say hd_pass
	movb OFF(hd_end), %al
	call hex_byte
	jmp show_clock

hd_error:
	movb $1, OFF(failed)
	movb %ah, OFF(hd_end)
	say hd_failed
	movb OFF(hd_step), %al
	call hex_byte
	movb OFF(hd_end), %al
	call hex_byte
	jmp newline

/* AL=80h strips the absolute addressing bit from the selected unit. */
hd_int:
	xorb OFF(hd_unit), %al
	pushw %ds
	pushw %es
	pushw %bx
	pushw %cx
	pushw %dx
	pushw %bp
	int $0x1b
	popw %bp
	popw %dx
	popw %cx
	popw %bx
	popw %es
	popw %ds
	cld
	ret

hd_guard:
	pushw %ax
	pushw %cx
	movw %bp, %di
	movw $2048, %cx
	movw $0xa55a, %ax
	repe scasw
	popw %cx
	popw %ax
	ret

do_disk: .byte 0
hd_unit: .byte 0
hd_step: .byte 0
hd_end: .byte 0
hd_size: .word 0
hd_cyl: .word 0
hd_hs: .word 0
hd_skip: .ascii "HDD skip (boot unit is not 80h or A0h class)\r\n$"
hd_label: .ascii "HDD DA=$"
hd_shape: .ascii " B+C+HS=$"
hd_pass: .ascii " R+V=OK END=$"
hd_failed: .ascii "HDD failed step+AH=$"
