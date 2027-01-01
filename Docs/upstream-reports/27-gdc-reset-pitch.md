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
