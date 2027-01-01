/* G98 - dual raster PC-98 display check.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
 * Real-mode 8086. Run in ordinary 80-column DOS, not over other graphics.
 */
.text
.code16
#define OFF(x) (x-origin+0x100)
.macro say msg
	movw $OFF(\msg), %dx
	movb $9, %ah
	int $0x21
.endm

origin:
	cld
	movw $0x81, %si
	xorw %cx, %cx
	movb 0x80, %cl
	jcxz help
1:	lodsb
	cmpb $' ', %al
	loope 1b
	cmpb $'/', %al
	jne help
	jcxz help
	lodsb
	decw %cx
	andb $0xdf, %al
	cmpb $'V', %al
	je 2f
	cmpb $'A', %al
	jne help
	incb OFF(automatic)
2:	jcxz start
	cmpb $'2', (%si)
	jne 4f
	incb OFF(areas)
	jmp 5f
4:	cmpb $'3', (%si)
	jne 3f
	incb OFF(wide)
5:	incw %si
	decw %cx
3:	jcxz start
	lodsb
	cmpb $' ', %al
	loope 3b
	jne help
	jmp start
help:
	say usage
	movw $0x4c02, %ax
	int $0x21

start:
	cmpw $OFF(program_end)+1024, %sp
	jb help
	say banner
	movw $0xa0, %dx
	call idle
	jnc 1f
	jmp timeout
1:	movb $0x41, %ah
	int $0x18
	movw $0xc000, %cx
	movb $0x42, %ah
	int $0x18
	cld
	xorw %ax, %ax
	movw %ax, %es
	testb $4, %es:0x54d
	jz 1f
	movb $80, OFF(screen_pitch)
1:	outb %al, $0x7c
	outb %al, $0x6a
	outb %al, $0xa6
	outb %al, $0xa4
	movb $0x04, %al
	outb %al, $0xae
	movb $0x15, %al
	outb %al, $0xaa
	movb $0x26, %al
	outb %al, $0xac
	movb $0x37, %al
	outb %al, $0xa8
	movb OFF(screen_pitch), %al
	movb %al, OFF(display_words)
	cmpb $0, OFF(wide)
	je 1f
	call setup_pitch
1:	call background
	call start_clock
	cmpb $0, OFF(areas)
	jne 1f
	call software
	jmp 2f
1:	movw $OFF(area_rows), %si
	call blit
2:	call stop_clock
	movw OFF(elapsed), %ax
	movw %ax, OFF(cpu_ticks)
	movw OFF(elapsed+2), %ax
	movw %ax, OFF(cpu_ticks+2)
	/* Draw with a word stride while graphics output is off. */
	movw $OFF(draw_pitch), %si
	call issue
	jc restore
	call idle
	jc restore
	call start_clock
	movw OFF(device), %si
	cmpb $0, OFF(areas)
	je 1f
	movw $OFF(area_commands), %si
1:	call issue
	jc restore
	cmpb $0xff, (%si)
	jne 1b
	call idle
	jc restore
	call stop_clock
restore:
	cmpb $0, OFF(failed)
	jne restore_error
	call set_display
	jc restore_error
	cmpb $0, OFF(wide)
	je 1f
	cmpb $80, OFF(screen_pitch)
	jne 1f
	call compact_rows
1:	call compare
	pushw %ds
	popw %es
	cmpb $0, OFF(wide)
	je 2f
	say ready_wide
	jmp 3f
2:	say ready
3:	movb $0x0d, %ah
	int $0x18
	movb $0x40, %ah
	int $0x18
	cmpb $0, OFF(automatic)
	jne 1f
	xorb %ah, %ah
	int $0x18
	jmp finish
1:	call frames
finish:
	movb $0x41, %ah
	int $0x18
	movb $0x0c, %ah
	int $0x18
	cmpb $0, OFF(wide)
	je 1f
restore_error:
	movb OFF(screen_pitch), %al
	movb %al, OFF(display_words)
	call set_display
1:	cmpb $0, OFF(failed)
	je report
timeout:
	say io_timeout
	jmp fail

set_display:
	movw $OFF(restore_pitch), %si
	call issue
	jc 1f
	call idle
1:	ret

report:
	cmpb $0, OFF(areas)
	jne 1f
	say cpu_label
	jmp 2f
1:	say bitmap_label
2:	movw $OFF(cpu_ticks), %si
	call show_clock_at
	cmpb $0, OFF(areas)
	jne 1f
	say gdc_label
	jmp 2f
1:	say area_label
2:	call show_clock
	say checks
	movw OFF(signatures), %ax
	call hex_word
	movw OFF(signatures+2), %ax
	call hex_word
	movw OFF(signatures+4), %ax
	call hex_word
	say differences
	movw OFF(mismatches), %ax
	call hex_word
	call newline
	cmpw $0, OFF(mismatches)
	je 1f
	say first
	movw OFF(segment), %ax
	call hex_word
	say offset_label
	movw OFF(address), %ax
	call hex_word
	say data_label
	movw OFF(values), %ax
	call hex_word
	call newline
	jmp fail
1:	cmpb $0, OFF(bad_sum)
	jne fail
	say success
	movw $0x4c00, %ax
	int $0x21
fail:
	say error
	movw $0x4c01, %ax
	int $0x21

/* Clear the region used by this chart. Each run is offset, width in
 * bytes, number of scanlines, then one copy of the span. */
background:
	movw $0xa800, %dx
	xorw %ax, %ax
1:	movw %dx, %es
	xorw %di, %di
	movw OFF(plane_words), %cx
	rep stosw
	addw $0x800, %dx
	cmpw $0xc000, %dx
	jb 1b
	movw OFF(art), %si
blit:
	movw $3, %bp
1:	lodsw
	movw %ax, %es
2:	lodsw
	cmpw $0xffff, %ax
	je 4f
	movw %ax, %di
	lodsw
	movb %ah, %bl
	xorb %ah, %ah
	movw %si, %dx
3:	movw %dx, %si
	movw %ax, %cx
	rep movsb
	subw %ax, %di
	addw OFF(stride), %di
	decb %bl
	jnz 3b
	jmp 2b
4:	decw %bp
	jnz 1b
	ret

/* Independent fixed-point plotter. BX = x, DI = stride*y, BP = remainder,
 * DX = rotating pattern. Increment the minor axis at half a pixel. */
software:
	movw OFF(vectors), %si
1:	lodsw
	testw %ax, %ax
	jz 5f
	movw %ax, %es
	movw (%si), %bx
	movw 2(%si), %di
	movw 4(%si), %ax
	movw %ax, OFF(remaining)
	movw 8(%si), %bp
	movw 20(%si), %dx
2:	rorw $1, %dx
	jnc 3f
	pushw %di
	movw %bx, %ax
	movb %al, %cl
	andb $7, %cl
	shrw $1, %ax
	shrw $1, %ax
	shrw $1, %ax
	addw %ax, %di
	movb $0x80, %al
	shrb %cl, %al
	orb %al, %es:(%di)
	popw %di
3:	addw 12(%si), %bx
	addw 14(%si), %di
	addw 6(%si), %bp
	cmpw 10(%si), %bp
	jb 4f
	subw 10(%si), %bp
	addw 16(%si), %bx
	addw 18(%si), %di
4:	decw OFF(remaining)
	jnz 2b
	addw $22, %si
	jmp 1b
5:	ret

/* Check the three complete planes, then the two 288-dot-wide panels.
 * Record the first mismatch at the right-hand (GDC) address. */
compare:
	movw $0xa800, %ax
	xorw %si, %si
1:	movw %ax, %es
	xorw %di, %di
	xorw %dx, %dx
	movw OFF(plane_words), %cx
2:	rolw $1, %dx
	addw %es:(%di), %dx
	addw $2, %di
	loop 2b
	movw %dx, OFF(signatures)(%si)
	movw OFF(reference), %bx
	cmpb $0, OFF(areas)
	je 9f
	movw $OFF(area_expected), %bx
9:	cmpw (%bx,%si), %dx
	je 3f
	movb $1, OFF(bad_sum)
3:	movw OFF(first_byte), %di
	movw OFF(panel_rows), %bp
4:	movw $36, %cx
5:	movb %es:(%di), %ah
	movb %es:40(%di), %al
	cmpb %ah, %al
	je 7f
	cmpw $0, OFF(mismatches)
	jne 6f
	movw %es, OFF(segment)
	leaw 40(%di), %bx
	movw %bx, OFF(address)
	movw %ax, OFF(values)
6:	incw OFF(mismatches)
7:	incw %di
	loop 5b
	subw $36, %di
	addw OFF(stride), %di
	decw %bp
	jnz 4b
	addw $2, %si
	movw %es, %ax
	addw $0x800, %ax
	cmpw $0xc000, %ax
	jb 1b
	ret

/* At least 31 full frames for unattended tests. Bound every poll, even
 * if this board has no vertical sync or the signal is stuck high. */
frames:
	movw $64, %bx
	xorb %ah, %ah
1:	xorw %cx, %cx
2:	inb $0x60, %al
	andb $0x20, %al
	cmpb %ah, %al
	je 3f
	loop 2b
	jmp io_error
3:	xorb $0x20, %ah
	decw %bx
	jnz 1b
	ret

#include "pitch.inc"
#include "clock.inc"
#include "idle.inc"
#include "issue.inc"

usage: .ascii "G98:USAGE  PC-98 DOS  /V wait for key  /A auto return\r\n"
       .ascii "Lines: /V or /A    Rectangles, circles and tiles: /V2 or /A2\r\n"
       .ascii "128-word pitch: /V3 or /A3\r\n"
       .ascii "Sets 640x400 8 colors, changes palette and overwrites graphics page 0.\r\n$"
banner: .ascii "G98:BEGIN  PC-98 DOS 3  hex ARTIC ticks (307200 Hz)\r\n$"
ready_wide: .ascii "G98:READY 32K\r\n$"
ready: .ascii "G98:READY\r\n$"
bitmap_label: .ascii "CPU bitmap load$"
area_label: .ascii "GDC shapes+wait$"
cpu_label: .ascii "CPU software$"
gdc_label: .ascii "GDC FIGD+wait$"
checks: .ascii "B/R/G sums=$"
differences: .ascii " diff bytes=$"
first: .ascii "First GDC address=$"
offset_label: .ascii ":$"
data_label: .ascii " CPU/GDC=$"
io_timeout: .ascii "Controller or vertical sync timeout.\r\n$"
error: .ascii "G98:FAIL\r\n$"
success: .ascii "G98:OK\r\n$"
crlf: .ascii "\r\n$"
elapsed_label: .ascii " t=$"
missing: .ascii "N/A\r\n$"
automatic: .byte 0
areas: .byte 0
wide: .byte 0
failed: .byte 0
no_clock: .byte 0
bad_sum: .byte 0
draw_pitch: .byte 1,0x47
row_words: .byte 40,0xff
restore_pitch: .byte 0,0x20,1,0x46,0,1,0x47
display_words: .byte 40,0xff
screen_pitch: .byte 40
.balign 2
plane_words: .word 16000
stride: .word 80
first_byte: .word 112*80+2
panel_rows: .word 208
vectors: .word OFF(cpu_lines)
art: .word OFF(static_rows)
device: .word OFF(commands)
reference: .word OFF(expected)
remaining: .word 0
t0: .space 4
elapsed: .space 4
cpu_ticks: .space 4
signatures: .space 6
mismatches: .word 0
segment: .word 0
address: .word 0
values: .word 0
#include "chart.inc"
program_end:
