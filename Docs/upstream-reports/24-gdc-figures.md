# GDC figure state, clipped line segments and cursor readback

Tested against NP2kai `5939e0c6` with the NP2A patch series.
The [NP21/W rev108β8 sources](https://simk98.github.io/np21w/download.html)
use the same division by DC in `gdcsub_vectl` and reset the parameters
after drawing. See the [FreeDOS(98) comparison](#freedos98-comparison)
for a separate run on the published binary. Physical PC-98
observations are still needed.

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

[NEC, PC-9800 Technical Data Book, Hardware, pp. 191–194](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=202)
documents the active-low plane enables and GDC access in compatible
mode on an EGC board. The following bus details are the NP2A model.
They need a physical comparison. In RMW mode, a set input bit selects
the tile bit. With the charger active, the GDC reads zero before the
logical operation, so CLEAR sends zero. TDW ignores the input data.
In extended mode, a word with several bits set advances the EGC once.
With the charger disabled at 7Ch the extension latch alone must not
redirect a write. An original GRCG that only sees CPU accesses is a separate
case. This patch retains the existing board selection.

The two compatible modes cover 512 combinations per core. Another
512 cases vary plane inhibition, EGC enable at 7Ch, page, drawing
command and logical operation. A separate test uses the BIOS line
helper across a byte boundary. For the register and GDC read path,
see [PC-9801 Bible, pp. 448 and 464](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=466).

## CPU word transfers

[ReC98](https://rec98.nmlgc.net/blog/2023-03-05) reports a hardware difference from T98-Next
when the source bit offset exceeds the destination offset. The first
read provides too few pixels for the first write. An extra read at
the start of each row supplies the missing bits.

Run [N98 8 with /E](../en/dos.md) separately from /C. In standard
planar text DOS on a supported PC-9821, start with CG off and Ex clear.
The [probe](../../Tests/CoreBench/DOS/egc.inc) uses aligned words at
7E00h–7E1Fh on all four planes, saves and checks the restored data,
and leaves EGC register settings in place. Its CPU reads select the
source for ROP F0h. It issues no GDC drawing commands.

* Set 04ACh to 0036h and 04AEh to 28 decimal for a 29-pixel copy.
  Without prefetch, the first read supplies 10 of the 13 pixels needed.
  NP2A leaves the blue destination unchanged at C35Ah.
* Prefetch one word before each pair of read/write operations on two
  rows. Do not touch the ports between rows. NP2A gives 694B 2ACF and
  BD44 13F8 on blue. The test checks every word on all four planes.
* Exchange the offsets and copy 23 pixels without prefetch. This
  checks the partial masks at both ends.

These values still need comparison on a physical machine. They leave
the number of EGC shifts per GDC write open.

## Observing GDC writes in extended mode

[Run N98 8 /B](../en/dos.md) under the same conditions as /C. It includes
/C. The [probe](../../Tests/CoreBench/DOS/bus.inc) sets both bit offsets
to zero, selects the bus as the source, and requests 68 pixels. Each
trial starts with 5A39h on all planes and zeros in the next five words.
Use a CPU write of 09A0h as a control. Compare a FIGD SET and each WDAT
operation with MASK=9005h. These select four pixels. Without a VRAM
read or a change to EGC registers, write FFFFh to five successive words
using the CPU. Read all planes after disabling CG. Restore and check
the original words.

NP2A gives 0000h for CLEAR and 09A0h otherwise. After a single 16-pixel
write the remaining 52 pixels take three full words and four bits of
the fourth. The five follow-up words are FFFF FFFF FFFF 00F0 FFFF.
Four independent writes instead would leave only the first word
partial. N98 12 repeats the test with 84 pixels and six subsequent
writes. A slash separates both sets of words. In NP2A the marker now
lands at position five. DOS reports the raw results without grading them.

For a period of p words, a marker at position i (counting from 1)
means the initial operation advanced by −i modulo p. Assuming the same
whole-word advance in both runs, periods five and six distinguish 0
from 5, but 0 and 30 remain indistinguishable. Keep both raw strings
in case the advance depends on the programmed length. The reader
reports `?` for inconsistent first words or an unexpected tail.

In NP2A, substituting 0 through 31 CPU writes for the control gave the
expected residue in all 32 trials. A physical result is still needed.

## EGC selection

Start in compatible mode on a PC-9821 with EGC and mode readback.
Use [N98 7 or later](../en/dos.md). Earlier versions omitted the
plane mask write required by [NEC, p. 194](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=205).
Wait for drawing to finish, select 16 colours and enable CG at 7Ch.
The following four steps test both directions of the write gate.
Read bit 0 at selector 07h on 09A0h after each step. The selectors
are in [PC-9801 Bible, table 3-3](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=435).

1. Send `06 05` to 6Ah. Expect 0 because changes are locked.
2. Send `07 05` to 6Ah. Expect 1.
3. Write FFF0h as a word to 04A0h. Send `06 04` to 6Ah. Expect 1.
4. Send `07` to 6Ah, write FFF0h to 04A0h again, then send `04` to 6Ah.
   Expect 0. Relock the gate and disable CG before ordinary VRAM accesses.

The old code updated the latch on the first locked write. Step 2
then looked redundant and the memory path never changed. In NP2A
the initial plane mask already happens to be FFF0h. A separate I/O
trace of the DOS test confirmed both word writes before the two
04h requests. The tests do not establish how an actual board would
behave if a write were omitted.

[0196](../../Patches/NP2kai/0196-egc-mode-gate.patch) checks the
write gate before changing the latch. An authorized selection also
repairs a mismatch between the latch and the effective dispatch.
The [mode table in PC-9801 Bible, p. 141](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=143)
identifies 06h and 07h as the disable and enable commands.

## FreeDOS(98) comparison

Run [N98 12](../en/dos.md) in this order on a fresh copy of the same FreeDOS(98) boot disk.

```dos
N98 /B /H /E /V >PAIR.TXT
N98 /L /X >LINE.TXT
N98 /C >GDC.TXT
```

We compared NP2A `48832857` (IA-32) and the official NP21/W rev108β8
x64 binary under CrossOver, with an 8× clock multiplier. Select both
GDC models and use DIP bytes `3E E3 7B` and `3E 63 7B`. Check the
reported 54Dh bit 2 before comparing. Both values of `GRCG_EGC`
tested on NP21/W (default 2 and explicit 3) gave these same observations.

| N98 field | NP2A | NP21/W |
| --- | --- | --- |
| 09A0h gate | `06` | `0C` |
| FIFO CSRR, masks | `0101`, `00083CC3` | `0505`, `00000000` |
| WDAT clear, burst | `8118`, `FFFFFFFF00009999` | `2442`, `FFFFFFFF99999999` |
| RDAT | `9966A55A` | `00000000` |
| DDA dots at 2.5 / 5 MHz | `030000F00008` at both clocks | `020000800060` / `020000600000` |
| DDA next at 2.5 / 5 MHz | `7ED900100020` / `7F2900100020` | `7E8800000000` at both clocks |
| DDA restart | `FFFF0000` | `FFFFFFFF` |
| WMASK on 7220 / 72020 | `FFFFFF1F00FC` / `3CC33C0300C0` | `FFFFFF1F00FC` on both |

FIFO EAD (`7EC000`) and DRAW line (`FF1F00FC`) agreed. On NP21/W,
the first and third mode reads changed while locked. In `io/gdc.c`,
`gdc_o6a` changes `mode2` before it checks the write gate and
`gdc_i9a0` reads that latch. N98 therefore stopped before the charger
transfers. PAIR also reported a GDC protocol timeout with no DGD rows.
Keep these missing samples separate from word differences. Run
`Scripts/test-core-dos --read-n98` on each file. These are emulator
observations only. In particular the two mask patterns are accepted
as alternatives, so compare them against the selected model by hand.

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
