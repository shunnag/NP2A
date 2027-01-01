# GDC figure state, clipped line segments and cursor readback

Tested against NP2kai `5939e0c6` with the NP2A patch series.
The [NP21/W rev108β8 sources](https://simk98.github.io/np21w/download.html)
use the same division by DC in `gdcsub_vectl` and reset the parameters
after drawing. This is a source comparison. No physical PC-98 or
Windows build of NP21/W was used for the following tests.

## Replacing an unfinished command

Send `4C 0A 03 00 FA 3F EE 3F 06 00`, then `4C 02` without FIGD.
The first byte of each group is a command, the others are parameters.
A subsequent WDAT with one data pair should affect only one word,
even if the prior list specified a repeat count of 3. Check DC=0,
D=D2=8 and D1=DM=−1 immediately after the second list. The
[initialization change](../../Patches/NP2kai/0193-gdc-figure-defaults.patch)
also applies when the previous list was only partly loaded.

## Shortened line

Use the graphics controller in 640 × 400 planar mode with pitch 40
words. Clear the test area outside the visible blue plane. Send the
commands to A2h and their parameters to A0h, respecting FIFO space.

| Command | Parameters in hex | Purpose |
| --- | --- | --- |
| 49 | 88 7E E0 | Word 7E88h, dot 14 |
| 78 | FF FF | Solid pattern |
| 23 | — | Set |
| 4C | 09 05 00 FA 3F EE 3F 06 00 | First six dots of a line with Δx=12 and Δy=3 |
| 6C | — | Draw |
| E0 | — | Once idle, read five bytes from A2h |

The ordinate at step `i` is `floor((6i + 12) / 24)`. The first two
dots occupy row 0, the next four occupy row 1 and the next address
is on row 2. With a cleared background the little-endian words at
A800:7D10 and A800:7D62 should be 0300h and 00F0h. Expect
`D9 7E 00 10 00` from CURD. A following dot command without CURS
must use that position.

[The line patch](../../Patches/NP2kai/0194-gdc-line-steps.patch)
keeps the sign in bit 13 of the running error. DC controls the number
of steps. It may differ from the length used to compute D, D1 and D2.
For a single visible bit the two possible increments are constant.
For general masks, shifting bit 15 out to the right of the image
increments the word address. In reverse the carry comes from bit 0.
WMASK gates the write without changing the step.

## Graphics charger

[0195](../../Patches/NP2kai/0195-gdc-charger-planes.patch) covers GDC
writes on boards where the charger can act on the controller bus.
For a minimal example, on a PC-9821 with the EGC in compatible mode,
start with C35Ah at A800:0400. Write 81h to 7Ch, then 5Ah, B1h, 03h
and F0h to 7Eh. Set the GDC at EAD=4200h and draw a solid dot. Turn
off the charger before reading VRAM. The blue word must still be
C35Ah because bit 0 of the plane mask inhibits blue. The old TDW
callback wrote 5A5Ah. Use writable test memory and restore it after
the experiment.

In RMW mode, a set bit in the input selects the tile bit. With the
charger active, the GDC reads zero before the logical operation, so
CLEAR sends zero. TDW ignores the input data. In extended mode, a
word with several bits set must advance the EGC once. With the
charger disabled at 7Ch the extension latch alone must not redirect
a write. An original GRCG that only sees CPU accesses is a separate
case. This patch retains the existing board selection.

The two compatible modes cover 512 combinations per core. Another
512 cases vary plane inhibition, EGC enable at 7Ch, page, drawing
command and logical operation. A separate test uses the BIOS line
helper across a byte boundary. For the register and GDC read path,
see [PC-9801 Bible, pp. 448 and 464](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=466).

## EGC selection

Output `07 04 06 05` to 6Ah. The last write is locked out.
On a PC-9821 select index 7 at 09A0h and read bit 0. It should be
zero. Now issue `07 05` and check that both readback and the VRAM
dispatch select the extension. Test both directions. The original
code updated the latch on the locked write, so the second request
looked redundant and the memory path never changed.

[0196](../../Patches/NP2kai/0196-egc-mode-gate.patch) checks the
write gate before changing the latch. An authorized selection also
repairs a mismatch between the latch and the effective dispatch.
The [mode table in PC-9801 Bible, p. 141](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=143)
identifies 06h and 07h as the disable and enable commands.

## Checks and limits

Run [Scripts/test-core-devices](../../Scripts/test-core-devices).
[The figure tests](../../Tests/CoreBench/Devices/figures.inc)
compare a 4 KiB region against coordinates obtained directly from
the slope for 3,072 cases on each CPU core. They also check dirty
bytes, 14-bit counter and error limits, plane carry, 20-bit wrap,
a stationary write mask, rotating multi-bit masks and chained draws.
Timing here checks the existing guest busy interval, not chip pins.
The INT 18h coordinate helpers and undocumented combinations of figure
bits retain their old entry points.

See NEC's [µPD7220/7220A User's Manual, pp. 4-8–4-13](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=38)
for the last address step, FIGS defaults and decision rule.
For the PC-98 command names and octants see
[PC-9801 Bible, pp. 146–149](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=148).
