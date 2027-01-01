# GDC command queues, display pitch and redraw

NP2kai `5939e0c6` and [NP21/W rev108β8](https://simk98.github.io/np21w/download.html)
use 32 entries for pending input, zero parameters for command 00h,
and an eight-bit mask after converting pitch. The text pitch entry
does not trigger a redraw in either tree. These are source comparisons.
The results below are from NP2A. A physical board trace is still welcome.

## Command ports

Use 62h for master commands and 60h for data or status. The corresponding
slave ports are A2h and A0h. In a disposable emulator test, issue CURD (E0h),
read one of its five bytes, then send RESET (00h). The selected controller
must discard the four remaining bytes. Any queued input must also be
discarded. A slave reset cancels the slave drawing event. A master reset
leaves it pending.

[0208](../../Patches/NP2kai/0208-gdc-reset-parameters.patch) accepts up
to eight new timing bytes. A subsequent command ends this parameter list.
Unspecified timing values survive RESET. On the 72020, 01h and 09h also
reset the controller, with the display disabled and enabled respectively.
Avoid rewriting sync timing on an unfamiliar monitor.

[0209](../../Patches/NP2kai/0209-gdc-input-fifo.patch) changes the visible
capacity. Queue 15 then 16 PRAM bytes without an intervening status read.
The first status read in each case reports FIFO FULL clear then set.
The second read observes an empty input queue after deferred work has run.
A prior save can hold 32 entries. The backing array retains that capacity.
The test does not predict occupancy at a given bus cycle on hardware.
Input is serviced at a full batch boundary. Deliberate overrun, FIFO
drain rate and the external sync source of RESET2/3 remain unmodelled.

## Vertical addressing

1. Select the 72020. Set PH (bit 6 of SYNC parameter 5) for graphics
   and send PITCH (47h) with 28h. Set EAD to 4040h, direction 0 and
   MASK to FFFFh. Disable the charger and allow all bits to be written.
2. Write two words via WDAT with DC=1. The word addresses are 4040h
   and 4168h. CURD returns 4290h. Repeat from 4040h with RDAT and DC=2.
   For a two-dot FIGD use dAD=0, D=-1 and D1=0. Check the same addresses.
3. On the 7220 or with PH clear the second word is at 4068h and the
   final EAD is 4090h. Repeating at 7FFFh tests a plane crossing.
4. With PH clear and a display pitch of 128 words, distinguish rows at
   byte offsets 0 and 256. The old eight-bit mask repeated the first row.
   Change only the master pitch in a stable text screen and check whether
   the text on the following rows moves without any TRAM writes.

[0210](../../Patches/NP2kai/0210-gdc-drawing-pitch.patch) decodes PH for
drawing. [0211](../../Patches/NP2kai/0211-gdc-display-pitch.patch) uses
that decoder for scanout and preserves the upper bits during unit conversion.
The existing even-address alignment and choice of units per mode remain.
[0212](../../Patches/NP2kai/0212-gdc-master-pitch-redraw.patch) is a
separate one-entry fix for the master dirty table.

## Active width and pitch

[0226](../../Patches/NP2kai/0226-gdc-sync-pitch.patch) handles a second way
of loading PITCH. See [NEC's µPD7220A diagram, p. 3-14](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=113)
and [Pitch Specification, p. 3-17](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=116).
The programmed active width is two less than the width in words.
Both RESET and SYNC load the pitch. Use the low byte of AW + 2.
On the 72020, parameter 5 supplies PH as before. The exact time of
the update in a truncated command is an emulation choice.

Reproduce this on the test ports in [controller.inc](../../Tests/CoreBench/Devices/controller.inc).
Select the master or the slave. Write `47h 60h` (pitch 96), then
a full SYNC with parameter 2 equal to 38 and PH clear. Repeat both
commands. The old core retained 96. Both runs should now give 40,
even though the second SYNC supplies no new timing values.
Check that a later PITCH still overrides the width. An opcode
alone or just the first parameter leaves the low byte intact.
The test also checks the next address and VRAM after WDAT, RDAT
and FIGD without sending PITCH after RESET.

[display.inc](../../Tests/CoreBench/Devices/display.inc) drives the same
pattern via direct registers and via SYNC on both command ports.
Counting mismatches against the address formula in the latter path
gave the following totals. The builds differed only by 0226.
Each row counts samples in internal buffers across the test grid.
It includes off-screen cells and repeated draws.

| Buffer | Samples | Before | After |
| --- | ---: | ---: | ---: |
| Planar | 2,293,760 | 1,007,724 | 0 |
| PC-9821 extended | 3,440,640 | 2,949,120 | 0 |
| Text | 4,587,520 | 3,356,672 | 0 |
| Attribute-coloured graphics | 4,587,520 | 2,830,768 | 0 |

The grid uses widths 40, 80, 126, 128 and 254, two GDC models,
both clock settings, all four combinations of PH, full and incremental
redraw, and both pages where available. Treat the high bits and stress
widths as register tests. Do not send the synthetic timings to a monitor.

The hunk applies and reverses by itself on NP2kai `5939e0c6` and,
after converting the patch to LF, on NP21/W rev108β8. Both trees
already handle SYNC. For RESET with timing bytes, include 0208 and
its prerequisites. For master pitch invalidation, include 0212.

## DGD and vertical steps

[NEC, µPD7220A, pp. 3-17–18](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=116)
places GD at bit 6 of FIGS P3, for graphics drawing in mixed mode.
It does not specify a bitmap-only pitch reduction there. The [QX-10
experiment](https://github.com/mamedev/mame/pull/12943) concerns WDAT
in mixed mode. The [PC-98 Windows 3.0A clock report](https://github.com/86Box/86Box/issues/9348)
led to the same contributor changing drawing pitch in both
[86Box](https://github.com/86Box/86Box/pull/9353) and
[MAME](https://github.com/mamedev/mame/pull/17094). These are software
observations. NP2kai `5939e0c6` and NP21/W rev108β8 convert the drawing
address using a fixed 40 words in `io/gdc_pset.c`. A 40-word step alone
cannot demonstrate whether a controller halved an 80-word pitch.

Use [N98 9 /H](../en/dos.md) with the charger off. The BIOS sets up
640 × 400. The [probe](../../Tests/CoreBench/DOS/dgd.inc) leaves its
pitch and sync parameters alone. Record the model, GDC clock,
`SYNC 54D.2` and all four DGD lines. The samples use GD clear then set.
Start at blue EAD 007F40h. Read each group as follows.

* FIGD and GCHRD draw two pixels downwards. WDAT writes two words.
  Sample the words at offsets 0, 20, 40 and 80.
* RDAT returns two words. The input at those same offsets is
  `8181 4242 2424 1818`. Each byte is invariant under bit reversal.
* The next six digits after `@` are the cursor address and the last four
  are MASK. The expected address for a step of 20, 40 or 80 words is
  `007F68`, `007F90` or `007FE0`. The count after `+` covers changes
  outside the four offsets, or the entire band for RDAT.

A different stride is useful data. Only the host runner checks the
model's predictions. No PC-98 hardware capture is available yet.

With the built-in BIOS, NP2A (`1efb97e6`) steps
40 words at 2.5 MHz and 80 at 5 MHz on both sides of all four pairs.
A guest program run across the 108 DOS configurations confirmed this.
For emulator-only negative controls, move each of the eight starting
words by one in a separate build. Only that sample changes. Setting
a stride of 30 or 128 instead of 20, 40 or 80 leaves one extra word
in each drawing and write test. A forced restore mismatch and a
short RDAT both return failure.

## Verification and porting

Run `Scripts/test-core-devices`. See [controller.inc](../../Tests/CoreBench/Devices/controller.inc)
for the port transactions and [display.inc](../../Tests/CoreBench/Devices/display.inc)
for an independent scanout pattern. It crosses the end of text and graphics
memory on both pages. It checks full and incremental redraw, 40 and 80
columns, monochrome attribute mixing, planar pixels, and PC-9821 packed
pixels in single and double banks. The packed modes run on the IA-32 core.

For an independent port of 0211, also check the extra text renderer
in NP21/W. In NP2A the context of 0019 excludes the pitch calculation.
This allows 0211 to land upstream first without changing the optimised
blitter. The plus and minus lines in 0019 are unchanged.

References include the NEC [µPD7220/7220A User's Manual, pp. 4-28 and 5-1–5-2](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=58)
and [Appendix E](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=83),
and the NEC [1989 Intelligent Peripheral Devices Data Book, pp. 3-13–3-14 and 3-31](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=112).
