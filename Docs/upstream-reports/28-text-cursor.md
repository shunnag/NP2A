# Text cursor limits and the final double-width underline

## Stationary cursor

On a standard 80 × 25 screen, place a steady block cursor at address
0051h (second row, second column). Use master commands at 62h and
parameters at 60h. Wait for FIFO space before each byte.

| Command | Parameters | What to check |
| --- | --- | --- |
| CURS 49h | 51h 00h | Keep this position for the entire test. |
| CCHAR 4Bh | 8Fh 20h 7Bh | The cursor covers lines 0 through 15. |
| CCHAR 4Bh | 8Fh 2Dh 7Bh | Only lines 13 through 15 remain highlighted. |
| CCHAR 4Bh | 8Fh 2Dh 73h | Only lines 13 and 14 remain highlighted. |

Leave text memory untouched between frames. In NP2kai `5939e0c6` the
second and third CCHAR commands can leave a stale block. The refresh
compares the address and visible phase. Neither changed.
[0214](../../Patches/NP2kai/0214-text-cursor-shape.patch) marks the cell
when the start or end scanline changes. It requests no full redraw and
ignores changes to just the rate bits. Cursor movement and blink use
the existing refresh path. The test uses row two to avoid the original
7220's [first-row restriction](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=72).

### Reproduce on DOS

Run [T98 /V](../en/dos.md#check-cursor-shape-and-row-pitch-with-t98)
in standard 80 × 25 colour DOS with graphics off. It uses cursor
address 03E7h in the middle of the display. The second picture should
lose 8 × 13 white pixels. The third changes the pitch to 78. All 6,000
bytes of text and attributes stay identical. The last step also checks
[master PITCH invalidation](27-gdc-reset-pitch.md).

| NP2A revision | Wrong pixels after CCHAR | Wrong pixels after PITCH |
| --- | ---: | ---: |
| 378d01da (before 0214) | 104 | 0 |
| e8aec387 | 0 | 0 |

Both rows use the same T98.COM and 108 configurations. Use
`Scripts/test-core-dos --text` with a FreeDOS(98) image to compare
two samples of each screen against a separate per-pixel calculation.

## Double-width text

The internal 1024-dot line has 64 double-width cells. Underline the
last cell and vary its colour from 0 to 7. The last twelve dots begin
at x=1012. The old frame renderer uses colour element 127, although
only elements 0 through 63 were initialised. This particular defect
is outside the normal 640-dot crop. The cursor issue above is visible
inside it.

[0213](../../Patches/NP2kai/0213-text-wide-underline.patch) selects
element 63. [NP21/W rev108β8](https://simk98.github.io/np21w/download.html)
already uses this index in its scanline path. Its frame path still
uses the full-width index. Check both paths when updating.

## Reproduction in NP2A

Run `Scripts/test-core-devices`. [attributes.inc](../../Tests/CoreBench/Devices/attributes.inc)
checks 8, 10, 16 and 20 scanline cells, both blink phases, row wrap,
hidden and inverted glyphs, rule colours and both text widths. The
cursor test calls the normal frame renderer after each master command
and covers either half of a kanji. The left half selects both cells.
The right half selects the second cell only.

The attribute and cursor diagrams in the [PC-9800 Series Technical Data
Book, Hardware, pp. 171–174](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=182)
are useful references. These are emulator checks. Physical PC-98
measurements are pending.
