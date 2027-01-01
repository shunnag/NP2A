# Scanline splits and cached attribute colours

NP2kai `5939e0c6` and [NP21/W rev108β8](https://simk98.github.io/np21w/download.html)
share the two scanline counters in `vram/maketgrp.c` and the port 68h
redraw selection. These are source comparisons. The reproductions
below used NP2A. A physical system would help check the last section.

## Split positions

1. Set a planar screen with IM=0, PITCH=80, LR=1 and no skipped lines.
   Store different patterns at byte addresses 7FD0h and 0180h.
   Select those addresses in words (3FE8h and 00C0h). Set the first
   SCROLL length to five scanlines. Make the second area long enough
   to cover the rest of the screen.
2. Check the first byte on lines 0 to 5. Its source addresses in hex
   should be 7FD0, 7FD0, 0070, 0070, 0110 and 0180.
   Read the first five **display** lines even though a source row repeats.
3. Show the same image through a uniform text attribute and compare
   the split positions. Previously the second area started at line 10.
   If graphics started three lines below text, its first three output
   lines were consumed before graphics appeared.

[0220](../../Patches/NP2kai/0220-gdc-attribute-splits.patch) makes both
text widths follow the planar graphics counter, including per-area IM
and the two- or four-entry wrap. The extra tests with short total SL
and mixed IM check consistency with the existing planar renderer.
For a physical test keep the total length at least the display height
and use the IM setting appropriate to the board and clock.

## Changes without graphics writes

* [0221](../../Patches/NP2kai/0221-gdc-text-mode-redraw.patch) — put
  adjacent reversed cells in two colours. Write 05h then 04h to 68h.
  Check the colour at x=8 after each change. On an attribute with
  bit 4 set, switch 01h then 00h and check the vertical line.
* [0222](../../Patches/NP2kai/0222-gdc-attribute-pages.patch) — display
  both pages once in monochrome graphics with text enabled. Change the
  first text colour on page 0 and select page 1 at A4h. Both pages share
  the new colour. On solid plane 0 switch palette entry 1 from green to
  black and back. The picture must disappear and reappear on both pages.
* [0223](../../Patches/NP2kai/0223-gdc-text-output-mix.patch) — stop
  text with 0Ch at 62h, then start with 0Dh. Repeat through INT 18h
  with AH=0Dh then 0Ch, and with a master RESET followed by START.
  Check both graphics pages. Each transition should produce the same
  cached pixels as a fresh render in that mode. Check colour mode as a
  control. The text change alone must leave its graphics cache intact.

Run `Scripts/test-core-devices`. The [display tests](../../Tests/CoreBench/Devices/display.inc)
exercise 288 split configurations per core using 23 lines each, including
unchanged guard lines. Before 0220 the computed pattern differed in 160
configurations per core. Each graphics page, column width, redraw path,
controller, and sign of the back-porch difference is covered.

## Limits and references

These fixes retain the existing colour selection rule and the renderer
used when text is off. A hardware comparison should record digital
red-only, blue-only and green-only dots separately, the analog threshold
and the result of disabling text. The NEC composition examples use
white or green for selected entries and black otherwise. They do not
settle all of these combinations.

See the [NEC PC-9800 Technical Data Book, Hardware, pp. 173, 179–180, 183](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=190),
the [NEC µPD7220/7220A User's Manual, PRAM](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=51)
and [PC-9801 Bible, pp. 133, 143–144](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=146).
