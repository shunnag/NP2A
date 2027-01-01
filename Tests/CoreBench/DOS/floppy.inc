/* Read-only probe for a PC-98 DOS boot floppy, MFM 2HD, 8 x 1024.
 * Only READ ID, READ DATA and VERIFY are issued to this unit. */
floppy_check:
	xorw %ax, %ax
	movw %ax, %es
	movb %es:0x584, %al
	pushw %ds
	popw %es
	movb %al, OFF(fd_unit)
	andb $0xfc, %al
	cmpb $0x90, %al
	je 1f
	say fd_skip
	ret
1:	movb $1, OFF(fd_step)
	movw %ds, %ax
	movb $4, %cl
	shlw %cl, %ax
	addw $OFF(buffer_a), %ax
	negw %ax
	andw $4095, %ax
	addw $OFF(buffer_a), %ax
	movw %ax, %bp
	call start_clock
	/* Two tracks' worth of IDs plus one on track zero. Do not assume the
	 * rotational order or a particular first ID on a real drive. */
	movb $17, OFF(fd_ids)
	movb $0x5a, %ah
fd_id:
	xorw %cx, %cx
	xorw %dx, %dx
	xorw %bx, %bx
	call fd_int
	jc fd_bad_id
	cmpw $0x0300, %cx
	jne fd_bad_id
	cmpw $1, %dx
	jb fd_bad_id
	cmpw $8, %dx
	ja fd_bad_id
	movb $0x4a, %ah
	decb OFF(fd_ids)
	jnz fd_id
	jmp fd_pair
fd_bad_id:
	/* Report what the BIOS returned, including a success status with
	 * an ID from the wrong track. Preserve the caller's text segment. */
	movb $1, OFF(failed)
	movb %ah, OFF(fd_end)
	movw %cx, OFF(fd_idr)
	movw %dx, OFF(fd_idr+2)
	say fd_bad_label
	movb OFF(fd_end), %al
	call hex_byte
	movw OFF(fd_idr), %ax
	call hex_word
	movw OFF(fd_idr+2), %ax
	call hex_word
	jmp newline
fd_pair:
	/* Read both sides separately into the first 2048 bytes. */
	incb OFF(fd_step)
	movb $0x56, %ah
	movw $8, %dx
	call fd_single
	jc fd_bad_read
	addw $1024, %bp
	incb OFF(fd_step)
	movb $0x56, %ah
	movw $0x0101, %dx
	call fd_single
	jc fd_bad_read
	subw $1024, %bp
	call fd_invert
	/* A multi-track read into the second half must match the pair. */
	addw $2048, %bp
	incb OFF(fd_step)
	movb $0xd6, %ah
	movw $2048, %bx
	movw $0x0300, %cx
	movw $8, %dx
	call fd_int
	jc fd_bad_read
	movw %bp, %di
	subw $2048, %bp
	movw %bp, %si
	movw $1024, %cx
	repe cmpsw
	jne fd_bad_read
	jmp fd_verify
fd_bad_read:
	jmp fd_error
fd_verify:
	/* VERIFY with MT stops on the last sector of head zero. Save the
	 * selected head and the next ID from the BIOS result area. */
	call fd_invert
	addw $2048, %bp
	incb OFF(fd_step)
	movb $0xd1, %ah
	movw $8, %dx
	call fd_single
	jc fd_bad_read
	subw $2048, %bp
	movw %bp, %si
	movw $1024, %cx
1:	lodsw
	notw %ax
	cmpw 2046(%si), %ax
	jne fd_bad_read
	loop 1b
	xorw %ax, %ax
	movb OFF(fd_unit), %al
	andw $3, %ax
	shlw $1, %ax
	shlw $1, %ax
	shlw $1, %ax
	addw $0x564, %ax
	movw %ax, %si
	xorw %ax, %ax
	movw %ax, %es
	movb %es:(%si), %al
	andb $4, %al
	movb %al, OFF(fd_idr)
	movw %es:3(%si), %ax
	movw %ax, OFF(fd_idr+1)
	movw %es:5(%si), %ax
	movw %ax, OFF(fd_idr+3)
	pushw %ds
	popw %es
	/* Single track, no retry. One extra byte must return carry. */
	incb OFF(fd_step)
	movw $1025, %bx
	movw $0x0300, %cx
	movw $8, %dx
	movb $0x76, %ah
	call fd_int
	jnc fd_error
	movb %ah, OFF(fd_end)
	call stop_clock
	say fd_label
	movb OFF(fd_unit), %al
	call hex_byte
	say fd_pass
	movw $OFF(fd_idr), %si
	movw $5, %cx
1:	lodsb
	pushw %si
	pushw %cx
	call hex_byte
	popw %cx
	popw %si
	loop 1b
	say fd_stop
	movb OFF(fd_end), %al
	call hex_byte
	jmp show_clock
fd_error:
	movb $1, OFF(failed)
	movb %ah, OFF(fd_end)
	say fd_failed
	movb OFF(fd_step), %al
	call hex_byte
	movb OFF(fd_end), %al
	call hex_byte
	jmp newline

fd_invert:
	movw %bp, %si
	leaw 2048(%bp), %di
	movw $1024, %cx
1:	lodsw
	notw %ax
	stosw
	loop 1b
	ret

fd_single:
	movw $1024, %bx
	movw $0x0300, %cx
fd_int:
	movb OFF(fd_unit), %al
	pushw %ds
	pushw %es
	pushw %bp
	int $0x1b
	popw %bp
	popw %es
	popw %ds
	cld
	ret

do_floppy: .byte 0
fd_unit: .byte 0
fd_step: .byte 0
fd_ids: .byte 0
fd_idr: .space 5
fd_end: .byte 0
fd_skip: .ascii "FDD skip (boot unit is not 90h to 93h)\r\n$"
fd_bad_label: .ascii "FDD failed ID AH+CX+DX=$"
fd_label: .ascii "FDD DA=$"
fd_pass: .ascii " ID+MT+V=OK HD+CHRN=$"
fd_stop: .ascii " END=$"
fd_failed: .ascii "FDD failed step+AH=$"
