/* /H. Measure the vertical step with FIGS P3 bit 6 clear and set.
 * Keep the BIOS pitch. The blue plane ends with 384 off-screen words.
 * EAD 7F40h is in the middle, with room on both sides of each probe.
 * No particular stride, cursor or pixel result is required on hardware. */
dgd:
	pushw %es
	movw $0xa800, %ax
	movw %ax, %es
	cld
	movw $0x7d00, %si
	movw $OFF(buffer_a), %di
	movw $384, %cx
1:	movw %es:(%si), %ax
	movw %ax, (%di)
	addw $2, %si
	addw $2, %di
	loop 1b

	movw $OFF(dgd_lists), %si
	movw $OFF(dgd_results), %di
2:	call dgd_trial
	jc dgd_abort
	cmpw $OFF(dgd_reset), %si
	jb 2b
	/* Leave a fresh, short vector for subsequent operations. */
	call issue
	jc dgd_abort
	call idle
	jnc dgd_restore
dgd_abort:
	/* Cancel unread RDAT / CSRR bytes before restoring the saved area. */
	movb $0x4c, %al
	outb %al, $0xa2
	movw $0xa0, %dx
	call idle
	stc
dgd_restore:
	pushfw
	movw $OFF(buffer_a), %si
	movw $0x7d00, %di
	movw $384, %cx
	rep movsw
	movw $OFF(buffer_a), %si
	movw $0x7d00, %di
	movw $384, %cx
	repe cmpsw
	je 1f
	movb $1, OFF(failed)
1:	popfw
	popw %es
	jnc 1f
	jmp gdc_error
1:	movw $OFF(dgd_results), %si
	say dgd_line
	call dgd_pair
	say dgd_glyph
	call dgd_pair
	say dgd_write
	call dgd_pair
	say dgd_read
	jmp dgd_pair

/* SI runs through eight command lists. DI advances through the saved
 * samples, the five raw CSRR bytes and a count of unexpected writes. */
dgd_trial:
	pushw %di
	movw $0x7d00, %di
	xorw %ax, %ax
	movw $384, %cx
	rep stosw
	popw %di
	cmpw $OFF(dgd_reads), %si
	jb 1f
	call dgd_tags
	call issue
	jc 3f
	movw $4, %bx
	call read_data
	jc 3f
	call cursor
	jc 3f
	call dgd_tags
	jmp 2f
1:	call issue
	jc 3f
	pushw %di
	addw $8, %di
	call cursor
	popw %di
	jc 3f
	.irp pos,0,20,40,80
	movw %es:0x7e80+2*\pos, %ax
	movw $0, %es:0x7e80+2*\pos
	movw %ax, (%di)
	addw $2, %di
	.endr
	addw $5, %di
2:	xorw %ax, %ax
	movw $0x7d00, %bx
	movw $384, %cx
4:	cmpw $0, %es:(%bx)
	je 5f
	incw %ax
5:	addw $2, %bx
	loop 4b
	movw %ax, (%di)
	addw $2, %di
	clc
3:	ret

/* The four RDAT markers survive either byte or bit order. Undo them
 * after reading so the guard count covers the entire input band. */
dgd_tags:
	xorw $0x8181, %es:0x7e80
	xorw $0x4242, %es:0x7e80+2*20
	xorw $0x2424, %es:0x7e80+2*40
	xorw $0x1818, %es:0x7e80+2*80
	ret

dgd_pair:
	call dgd_sample
	movb $' ', %dl
	movb $2, %ah
	int $0x21
	call dgd_sample
	jmp newline
dgd_sample:
	cmpw $OFF(dgd_results)+6*15, %si
	jae 1f
	call pair_hex
1:	call pair_hex
	movb $'@', %dl
	movb $2, %ah
	int $0x21
	movb 2(%si), %al
	call hex_byte
	lodsw
	call hex_word
	incw %si
	lodsw
	call hex_word
	movb $'+', %dl
	movb $2, %ah
	int $0x21
	lodsw
	jmp hex_word

dgd_lists:
	/* FIGD. Straight down, two dots. */
	.irp gd,0,0x40
	.byte 3,0x49,0x40,0x7f,0
	.byte 2,0x78,0xff,0xff
	.byte 0,0x23
	.byte 9,0x4c,8,1,\gd,0xff,0x3f,0xfe,0x3f,0,0
	.byte 0,0x6c,0xff
	.endr
	/* GCHRD. One pixel per row, two rows, no zoom. DIR 6 steps
	 * left along a row and down to the next. */
	.irp gd,0,0x40
	.byte 3,0x49,0x40,0x7f,0
	.byte 1,0x46,0
	.byte 2,0x7e,0xff,0xff
	.byte 0,0x23
	.byte 7,0x4c,0x16,1,\gd,1,0,1,0
	.byte 0,0x68,0xff
	.endr
	/* WDAT repeats once. RDAT counts two words. */
	.irp gd,0,0x40
	.byte 3,0x49,0x40,0x7f,0
	.byte 2,0x4a,0xff,0xff
	.byte 3,0x4c,0,1,\gd
	.byte 2,0x20,0xff,0xff,0xff
	.endr
dgd_reads:
	.irp gd,0,0x40
	.byte 3,0x49,0x40,0x7f,0
	.byte 2,0x4a,0xff,0xff
	.byte 3,0x4c,0,2,\gd
	.byte 0,0xa0,0xff
	.endr
dgd_reset:
	.byte 3,0x4c,2,0,0,0xff
dgd_line: .ascii "DGD FIGD=$"
dgd_glyph: .ascii "DGD GCHRD=$"
dgd_write: .ascii "DGD WDAT=$"
dgd_read: .ascii "DGD RDAT=$"
do_dgd: .byte 0
dgd_results: .space 6*15+2*11
