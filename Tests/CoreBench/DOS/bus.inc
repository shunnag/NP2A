/* /B: report a transfer boundary without using internal counters.
 * Only NP2A's test runner checks a predicted bus value. A PC-9821
 * may give other answers. Keep the raw words in that case.
 * The caller waits for the slave, verifies FF2 and disables IRQs. */
bus_probe:
	/* AX = transfer length minus one. DI selects the half of each pair. */
	pushw %es
	movw %ax, OFF(bus_length)
	movw $12, OFF(bus_bytes)
	cmpw $67, %ax
	je 1f
	movw $14, OFF(bus_bytes)
1:	movw $0, OFF(bus_case)
bus_next:
	pushw %di
	call egc_prepare
	movw $0x04ac, %dx
	xorw %ax, %ax
	outw %ax, %dx
	movw $0x04ae, %dx
	movw OFF(bus_length), %ax
	outw %ax, %dx
	movw OFF(bus_case), %bx
	testw %bx, %bx
	jnz 1f
	/* The same four dots as GDC MASK=9005h, in CPU order. */
	movw $0x09a0, %es:0x7e00
	jmp bus_tail
1:	movw $OFF(bus_figure), %si
	cmpw $2, %bx
	je 2f
	movw $OFF(bus_write), %si
	movw OFF(bus_commands)(%bx), %ax		/* WDAT 20h, 21h, 22h, 23h. */
	movb %al, OFF(bus_operation)
2:	call issue
	jc bus_finish
	call idle
	jc bus_finish
bus_tail:
	/* No register changes or VRAM reads between the GDC operation
	 * and the aligned writes. Expect one partial word per period. */
	movw $0xffff, %ax
	movw %ax, %es:0x7e02
	movw %ax, %es:0x7e04
	movw %ax, %es:0x7e06
	movw %ax, %es:0x7e08
	movw %ax, %es:0x7e0a
	cmpw $83, OFF(bus_length)
	jne 1f
	movw %ax, %es:0x7e0c
1:	clc
bus_finish:
	pushfw
	call egc_finish
	popfw
	popw %di
	jc bus_error
	cmpb $0, OFF(egc_restore_error)
	jne bus_error
	pushw %ds
	popw %es
	movw $OFF(egc_got), %si
	movw $4, %bx
1:	movw OFF(bus_bytes), %cx
	shrw $1, %cx
	rep movsw
	addw $32, %si
	subw OFF(bus_bytes), %si
	/* Store 6+7 words per plane so that both observations fit on
	 * the same 80-column row when all four planes agree. */
	addw $26, %di
	subw OFF(bus_bytes), %di
	decw %bx
	jnz 1b
	addw $2, OFF(bus_case)
	cmpw $12, OFF(bus_case)
	je 1f
	jmp bus_next
1:	popw %es
	clc
	ret
bus_error:
	popw %es
	stc
	ret

/* Print blue for every case. If other planes differ, identify
 * each additional trace by plane number (1=R, 2=G, 3=I). */
bus_report:
	pushw %es
	pushw %ds
	popw %es
	cld
	movw $OFF(bus_results), %si
	xorw %bx, %bx
bus_row:
	say bus_label
	movw OFF(bus_names)(%bx), %dx
	movb $9, %ah
	int $0x21
	pushw %si
	call bus_words
	popw %di
	movw $1, %bp
1:	pushw %di
	pushw %si
	movw $13, %cx
	repe cmpsw
	popw %si
	popw %di
	jne 3f
	addw $26, %si
	jmp 2f
3:	say bus_plane
	movw %bp, %ax
	call hex_byte
	say bus_equals
	call bus_words
2:	incw %bp
	cmpw $4, %bp
	jb 1b
	call newline
	addw $2, %bx
	cmpw $12, %bx
	jb bus_row
	popw %es
	ret

bus_words:
	movw $6, %cx
	call bus_part
	say bus_separator
	movw $7, %cx
bus_part:
1:	lodsw
	call hex_word
	loop 1b
	ret

bus_figure:
	.byte 3,0x49,0x00,0x7f,0
	.byte 2,0x4a,0x05,0x90
	.byte 2,0x78,0xff,0xff
	.byte 0,0x23
	.byte 3,0x4c,2,0,0
	.byte 0,0x6c,0xff
bus_write:
	.byte 3,0x49,0x00,0x7f,0
	.byte 2,0x4a,0x05,0x90
	.byte 3,0x4c,2,0,0
	.byte 2
bus_operation: .byte 0x20
	.byte 0xff,0xff,0xff

bus_commands: .word 0,0,0x20,0x21,0x22,0x23
bus_names:
	.word OFF(bus_cpu),OFF(bus_fig),OFF(bus_replace)
	.word OFF(bus_xor),OFF(bus_clear),OFF(bus_set)
bus_label: .ascii "BUS $"
bus_separator: .ascii "/$"
bus_cpu: .ascii "CPU=$"
bus_fig: .ascii "FIG=$"
bus_replace: .ascii "REP=$"
bus_xor: .ascii "XOR=$"
bus_clear: .ascii "CLR=$"
bus_set: .ascii "SET=$"
bus_plane: .ascii " p$"
bus_equals: .ascii "=$"
do_bus: .byte 0
.balign 2
bus_case: .word 0
bus_bytes: .word 0
bus_length: .word 0
bus_results: .space 6*4*(12+14)
