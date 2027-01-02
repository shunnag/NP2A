/* Print the 24-bit transfer totals. Base may be zero. Use the
 * RAM copy as the clock check for both rows, also in clock-test.S. */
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
	/* OR only set the flags for AL. A middle byte alone is valid. */
	testw %ax, %ax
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
vr_planes: .word 0
vr_times: .space 32
vr_errors: .byte 0
vr_restore_bad: .byte 0
vr_label: .ascii "VR 32K words base RAM toB BtoB fill=$"
vr_cg: .ascii " TDW RMW EGC=$"
vr_check: .ascii "VR check=$"
vr_restored: .ascii " restore=$"
vr_na: .ascii "N/A$"
vr_space: .ascii " $"
