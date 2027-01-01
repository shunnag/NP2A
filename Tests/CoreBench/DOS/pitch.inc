/* The BIOS selects 40 or 80 for ordinary 640-dot display fetches.
 * Use a display PITCH of 128 in both cases. While the display is off,
 * CPU and GDC always draw into 128 rows of 128 words. */
setup_pitch:
	movw $16384, OFF(plane_words)
	movw $256, OFF(stride)
	movw $(36*256+2), OFF(first_byte)
	movw $82, OFF(panel_rows)
	movw $OFF(pitch_rows), OFF(art)
	movw $OFF(pitch_lines), OFF(vectors)
	movw $OFF(pitch_commands), OFF(device)
	movw $OFF(pitch_expected), OFF(reference)
	movb $128, OFF(row_words)
	movb $128, OFF(display_words)
	ret

/* At 5 MHz the display advances 128 bytes per row. Compact the
 * finished rows and repeat the 16 KiB band. Read each line before
 * overwriting any of it. The controller has finished at this point.
 * This copy is outside both measurements. */
compact_rows:
	movw $128, OFF(stride)
	movw $(36*128+2), OFF(first_byte)
	movw $OFF(fast_expected), OFF(reference)
	pushw %ds
	movw $0xa800, %ax
1:	movw %ax, %ds
	movw %ax, %es
	movw $256, %si
	movw $128, %di
2:	movw $64, %cx
	rep movsw
	addw $128, %si
	cmpw $0x4000, %di
	jb 2b
	xorw %si, %si
	movw $8192, %cx
	rep movsw
	addw $0x800, %ax
	cmpw $0xc000, %ax
	jb 1b
	popw %ds
	ret
