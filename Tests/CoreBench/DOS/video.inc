/* Sample both controllers. Time eight complete leading-edge intervals.
 * Poll counts are bounded even if VSYNC is absent. */
retrace:
	cmpb $0, OFF(do_gdc)
	je 1f
	movb $0x42, %ah
	movb $0xc0, %ch
	int $0x18
1:	pushw %es
	xorw %ax, %ax
	movw %ax, %es
	movb %es:0x54d, %al
	popw %es
	andb $4, %al
	movb %al, OFF(clock_mode)
	movw $0, OFF(edges)
	inb $0x60, %al
	movb %al, %ah
	inb $0xa0, %al
	movw %ax, %si
	call edge
	jc sync_error
	movw $0, OFF(high_ticks)
	call start_clock
	movw $8, %bp
2:	call edge
	jc sync_error
	decw %bp
	jnz 2b
	call stop_clock
	say sync_label
	movb OFF(clock_mode), %al
	call hex_byte
	say edge_label
	movw OFF(edges), %ax
	andw $0x6060, %ax
	call hex_word
	say high_label
	movw OFF(high_ticks), %ax
	call hex_word
	call show_clock
	jmp scan_counts
sync_error:
	movb $1, OFF(failed)
	say sync_bad
	ret
edge:
	movw $16, %bx
	xorw %cx, %cx
1:	inb $0x60, %al
	movb %al, %ah
	inb $0xa0, %al
	movw %ax, %dx
	xorw %si, %ax
	orw %ax, OFF(edges)
	movw %dx, %si
	/* Read the same timer port at each observed transition. Each
	 * individual pulse is much shorter than the 16-bit wrap time. */
	testb $0x20, %ah
	jz 3f
	inw $0x5c, %ax
	testb $0x20, %dh
	jnz 2f
	subw OFF(rising), %ax
	addw %ax, OFF(high_ticks)
3:	loop 1b
	decw %bx
	jnz 1b
	stc
	ret
2:	movw %ax, OFF(rising)
	clc
	ret
rising: .word 0
high_ticks: .word 0
high_label: .ascii " high=$"
clock_mode: .byte 0
edges: .word 0
sync_label: .ascii "SYNC 54D.2=$"
edge_label: .ascii " changes=$"
sync_bad: .ascii "SYNC master timeout\r\n$"

/* 8000h samples on each port. No data-dependent branches in the
 * measurement loop. IN instructions on the two ports are not simultaneous.
 * Print raw counts, not pass limits: clocks can alias the sampling rate. */
scan_counts:
	call start_clock
	xorw %bx, %bx
	xorw %si, %si
	xorw %di, %di
	xorw %bp, %bp
	movw $0x8000, %cx
1:	inb $0x60, %al
	movb %al, %ah
	inb $0xa0, %al
	shlb $1, %ah
	shlb $1, %ah
	adcw $0, %bx
	shlb $1, %ah
	adcw $0, %si
	shlb $1, %al
	shlb $1, %al
	adcw $0, %di
	shlb $1, %al
	adcw $0, %bp
	loop 1b
	call stop_clock
	movw %bx, OFF(hmaster)
	movw %di, OFF(hslave)
	movw %si, OFF(vmaster)
	movw %bp, OFF(vslave)
	say samples
	movw OFF(hmaster), %ax
	call hex_word
	movw OFF(hslave), %ax
	call hex_word
	say vcounts
	movw OFF(vmaster), %ax
	call hex_word
	movw OFF(vslave), %ax
	call hex_word
	jmp show_clock

samples: .ascii "SCAN n=8000 H=$"
vcounts: .ascii " V=$"
hmaster: .word 0
hslave: .word 0
vmaster: .word 0
vslave: .word 0

/* DX = status port. Wait for empty command FIFO and no drawing. */
idle:
	movw $0x4000, %cx
1:	inb %dx, %al
	andb $0x0d, %al
	cmpb $4, %al
	je 2f
	loop 1b
io_error:
	movb $1, OFF(failed)
	stc
	ret
2:	clc
	ret

/* Wait for each result byte. Record FIFO flags separately from the data
 * so a bad empty bit cannot leave any of the five CSRR bytes unread. */
cursor:
	call idle
	jc 3f
	addw $2, %dx
	movb $0xe0, %al
	outb %al, %dx
	subw $2, %dx
	movw $5, %bx
read_data:
	movb $0, OFF(ready_bits)
1:	movw $4096, %cx
2:	inb %dx, %al
	testb $1, %al
	jnz 4f
	loop 2b
	jmp io_error
4:	andb $7, %al
	orb %al, OFF(ready_bits)
	addw $2, %dx
	inb %dx, %al
	subw $2, %dx
	movb %al, (%di)
	incw %di
	decw %bx
	jnz 1b
	call idle
3:	ret

/* Wait for space separately for each command and parameter. */
send:
	pushw %ax
	pushw %cx
	movw $0x4000, %cx
1:	inb $0xa0, %al
	testb $2, %al
	jz 2f
	loop 1b
	popw %cx
	popw %ax
	jmp io_error
2:	popw %cx
	popw %ax
	outb %al, %dx
	clc
	ret

/* A table entry contains parameter count, command, then parameters.
 * FF terminates a sequence. Input SI, output DX = A0h. */
issue:
	movw $0xa0, %dx
	call idle
	jc 4f
1:	lodsb
	cmpb $0xff, %al
	je 3f
	xorb %ah, %ah
	movw %ax, %cx
	lodsb
	movw $0xa2, %dx
	call send
	jc 4f
	movw $0xa0, %dx
	jcxz 1b
2:	lodsb
	call send
	jc 4f
	loop 2b
	jmp 1b
3:	clc
4:	ret

gdc_check:
	pushfw
	cli
	movw $0x60, %dx
	movw $OFF(master), %di
	call cursor
	jnc 1f
	popfw
	jmp gdc_error
1:	popfw
	movb OFF(ready_bits), %al
	movb %al, OFF(master_status)
	movw $0xa0, %dx
	movw $OFF(saved_raw), %di
	call cursor
	jnc 1f
	jmp gdc_error
1:	movb OFF(ready_bits), %al
	movb %al, OFF(slave_status)
	/* Invisible word on the blue plane after the 640 x 400 raster. */
	movw $OFF(dot_table), %si
	call issue
	jc bad_table
	movw $OFF(dot), %di
	call cursor
	jc bad_table
	movw $OFF(mask_table), %si
	call issue
	jc bad_table
	movw $OFF(mask), %di
	call cursor
	jc bad_table
	jmp good_table
bad_table:
	jmp restore_error
good_table:
	call wait_measure
	call graphics
	cmpb $0, OFF(do_figures)
	je 1f
	call figures
1:	cmpb $0, OFF(do_charger)
	je 1f
	call charger
1:	call restore_cursor
	jnc 1f
	jmp gdc_error
1:	call verify_graphics
	say wait_label
	call show_clock
	say fifo_label
	movw OFF(slave_status), %ax
	call hex_word
	say cursor_label
	movw OFF(dot), %ax
	call hex_word
	movb OFF(dot+2), %al
	andb $3, %al
	call hex_byte
	say masks
	movw OFF(dot+3), %ax
	call hex_word
	movw OFF(mask+3), %ax
	call hex_word
	call newline
	jmp graphics_results
restore_error:
	call restore_cursor
gdc_error:
	movb $1, OFF(failed)
	say gdc_bad
	ret

restore_cursor:
	/* Reconstruct dAD from the first bit if the previous mask was one-hot.
	 * A general MASK has no unique four-bit dAD. Restore the whole mask. */
	movw OFF(saved_raw), %ax
	movw %ax, OFF(saved_cursor)
	movw OFF(saved_raw+3), %ax
	movw %ax, OFF(saved_mask)
	xorb %cl, %cl
	testw %ax, %ax
	jz 2f
1:	shrw $1, %ax
	jc 2f
	addb $16, %cl
	jmp 1b
2:	movb OFF(saved_raw+2), %al
	andb $3, %al
	orb %cl, %al
	movb %al, OFF(saved_cursor+2)
	movw $OFF(restore_table), %si
	call issue
	jc 3f
	call idle
3:	ret

saved_raw: .space 5
master: .space 5
dot: .space 5
mask: .space 5
ready_bits: .byte 0
slave_status: .byte 0
master_status: .byte 0
dot_table: .byte 3,0x49,0xc0,0x7e,0x30,0xff
mask_table: .byte 2,0x4a,0xc3,0x3c,0xff
restore_table: .byte 3,0x49
saved_cursor: .space 3
	.byte 2,0x4a
saved_mask: .space 2
	.byte 0xff
fifo_label: .ascii "FIFO CSRR=$"
cursor_label: .ascii " EAD=$"
masks: .ascii " masks=$"
gdc_bad: .ascii "GDC protocol timeout\r\n$"

/* Save four words outside 640 x 400. Each trial has identical initial
 * data. Bit-symmetric bytes isolate the logic function from bus order. */
graphics:
	pushw %es
	movw $0xa800, %ax
	movw %ax, %es
	movw $0x7d80, %di
	movw $OFF(old_vram), %si
	movw $4, %cx
1:	movw %es:(%di), %ax
	movw %ax, (%si)
	addw $2, %si
	addw $2, %di
	loop 1b
	movw $OFF(written), %di
	movb $0x20, OFF(operation)
2:	movw $0xa55a, %es:0x7d80
	movw $OFF(write_table), %si
	call issue
	jnc 3f
	jmp finish_vram
3:	call idle
	jnc 4f
	jmp finish_vram
4:	movw %es:0x7d80, %ax
	movw %ax, (%di)
	addw $2, %di
	incb OFF(operation)
	cmpb $0x24, OFF(operation)
	jne 2b

	xorw %ax, %ax
	movw %ax, %es:0x7d80
	movw %ax, %es:0x7d82
	movw $OFF(line_table), %si
	call issue
	jnc 8f
	jmp finish_vram
8:
	call idle
	jnc 8f
	jmp finish_vram
8:
	movw %es:0x7d80, %ax
	movw %ax, OFF(line)
	movw %es:0x7d82, %ax
	movw %ax, OFF(line+2)

	/* DC=1 repeats the first word once. The next pair is one more word. */
	movw $0x9999, %es:0x7d80
	movw $0x9999, %es:0x7d82
	movw $0x9999, %es:0x7d84
	movw $0x9999, %es:0x7d86
	movw $OFF(stream_table), %si
	call issue
	jnc 8f
	jmp finish_vram
8:
	call idle
	jnc 8f
	jmp finish_vram
8:
	movw %es:0x7d80, %ax
	movw %ax, OFF(stream)
	movw %es:0x7d82, %ax
	movw %ax, OFF(stream+2)
	movw %es:0x7d84, %ax
	movw %ax, OFF(stream+4)
	movw %es:0x7d86, %ax
	movw %ax, OFF(stream+6)

	cmpb $0, OFF(do_wmask)
	je 1f
	call wmask_probe
1:
	/* RDAT counts words, without WDAT's initial repetition. */
	movw $0x9966, %es:0x7d80
	movw $0xa55a, %es:0x7d82
	movw $OFF(read_table), %si
	call issue
	jnc 8f
	jmp finish_vram
8:
	movw $OFF(readback), %di
	movw $4, %bx
	call read_data
	jnc finish_vram
	/* A new command cancels unread RDAT output. */
	movb $0x4c, %al
	outb %al, $0xa2
finish_vram:
	movw $OFF(old_vram), %si
	movw $0x7d80, %di
	movw $4, %cx
	rep movsw
	popw %es
	ret
write_table:
	.byte 3,0x49,0xc0,0x7e,0
	.byte 2,0x4a,0xc3,0x3c
	.byte 3,0x4c,2,0,0
	.byte 2
operation: .byte 0x20
	.byte 0xff,0xff,0xff
line_table:
	.byte 3,0x49,0xc0,0x7e,0x30
	.byte 2,0x78,0xff,0xff
	.byte 0,0x20
	.byte 9,0x4c,0x0a,18,0,0xee,0x3f,0xdc,0x3f,0,0
	.byte 0,0x6c,0xff
stream_table:
	.byte 3,0x49,0xc0,0x7e,0
	.byte 2,0x4a,0xff,0xff
	.byte 3,0x4c,2,1,0
	.byte 4,0x20,0xff,0xff,0,0,0xff
read_table:
	.byte 3,0x49,0xc0,0x7e,0
	.byte 2,0x4a,0xff,0xff
	.byte 3,0x4c,2,2,0
	.byte 0,0xa0,0xff
old_vram: .space 8
written: .space 8
stream: .space 8
readback: .space 4
line: .space 4
logic_label: .ascii "WDAT R/X/C/S=$"
line_label: .ascii "DRAW line=$"
stream_label: .ascii "WDAT burst=$"
read_label: .ascii "RDAT=$"

graphics_results:
	say logic_label
	movw $OFF(written), %si
	call four_words
	say line_label
	movw $OFF(line), %si
	call two_words
	say stream_label
	movw $OFF(stream), %si
	call four_words
	say read_label
	movw $OFF(readback), %si
	call two_words
	cmpb $0, OFF(do_wmask)
	je 1f
	say wm_label
	movw OFF(wmword), %ax
	call hex_word
	movw $OFF(wmline), %si
	jmp two_words
1:	ret
four_words:
	lodsw
	call hex_word
	lodsw
	call hex_word
two_words:
	lodsw
	call hex_word
	lodsw
	call hex_word
	jmp newline

/* Optional /X: use on the emulator or a 72020 in legacy planar mode.
 * Restore the reset value (allow all bits, PN clear) before returning. */
wmask_probe:
	movw $0, %es:0x7d80
	movw $OFF(wmask_table), %si
	call issue
	jc wmask_done
	call idle
	jc wmask_done
	movw %es:0x7d80, %ax
	movw %ax, OFF(wmword)
	movw $0, %es:0x7d80
	movw $0, %es:0x7d82
	movw $OFF(line_table), %si
	call issue
	jc wmask_done
	call idle
	jc wmask_done
	movw %es:0x7d80, %ax
	movw %ax, OFF(wmline)
	movw %es:0x7d82, %ax
	movw %ax, OFF(wmline+2)
wmask_done:
	movw $OFF(unmask_table), %si
	call issue
	ret
wmask_table:
	.byte 3,0x5a,0xc3,0x3c,0
	.byte 3,0x49,0xc0,0x7e,0
	.byte 2,0x4a,0xff,0xff
	.byte 3,0x4c,2,0,0
	.byte 2,0x20,0xff,0xff,0xff
unmask_table: .byte 3,0x5a,0xff,0xff,0,0xff
wm_label: .ascii "WMASK word+line=$"
wmword: .word 0
wmline: .space 4
do_wmask: .byte 0

/* A full 14-bit repeat count, without changing any pixel. SET with
 * zero data is a no-op even if a device ignores the zero mask. */
wait_measure:
	call start_clock
	movw $OFF(wait_table), %si
	call issue
	jc wait_finish
	movw $128, %bx
	xorw %cx, %cx
1:	inb $0xa0, %al
	andb $0x0d, %al
	cmpb $4, %al
	je wait_finish
	loop 1b
	decw %bx
	jnz 1b
	movb $1, OFF(failed)
wait_finish:
	call stop_clock
	ret
wait_table:
	.byte 3,0x49,0xc0,0x7e,0
	.byte 2,0x4a,0,0
	.byte 3,0x4c,2,0xff,0x3f
	.byte 2,0x23,0,0,0xff
wait_label: .ascii "WDAT 16384 masked$"

verify_graphics:
	movw OFF(slave_status), %ax
	expect 0x0101
	movw OFF(dot), %ax
	expect 0x7ec0
	xorw %ax, %ax
	movb OFF(dot+2), %al
	andw $3, %ax
	expect 0
	movw OFF(dot+3), %ax
	expect 8
	movw OFF(mask+3), %ax
	expect 0x3cc3
	movw OFF(written), %ax
	expect 0xbddb
	movw OFF(written+2), %ax
	expect 0x9999
	movw OFF(written+4), %ax
	expect 0x8118
	movw OFF(written+6), %ax
	expect 0xbddb
	movw OFF(line), %ax
	expect 0xff1f
	movw OFF(line+2), %ax
	expect 0x00fc
	movw OFF(stream), %ax
	expect 0xffff
	movw OFF(stream+2), %ax
	expect 0xffff
	movw OFF(stream+4), %ax
	expect 0
	movw OFF(stream+6), %ax
	expect 0x9999
	movw OFF(readback), %ax
	expect 0x9966
	movw OFF(readback+2), %ax
	expect 0xa55a
	cmpb $0, OFF(do_wmask)
	je 9f
	movw OFF(wmword), %ax
	cmpw $0xffff, %ax
	je 8f
	expect 0x3cc3
	movw OFF(wmline), %ax
	expect 0x3c03
	movw OFF(wmline+2), %ax
	expect 0x00c0
	ret
8:	movw OFF(wmline), %ax
	expect 0xff1f
	movw OFF(wmline+2), %ax
	expect 0x00fc
9:	ret
