# Rectangles, arcs and character fills through the PC-98 graphics GDC

The cases below use I/O commands. The INT 18h coordinate helpers
have separate entry points and are outside these changes. NP2kai
`5939e0c6` and the [NP21/W rev108β8 sources](https://simk98.github.io/np21w/download.html)
use an XY plotter for these commands. The measurements below are
from NP2A. Hardware measurements and a Windows port are still pending.

## Three short reproductions

Use a disposable planar page, disable the charger and allow writes
to all bits. Stop graphics output before changing PITCH. Save and
restore the display pitch separately. Send commands to A2h and data
to A0h, checking FIFO space. Wait until idle before each CURD (E0h).
The first two examples use a solid pattern (78h with FFh FFh).

| Operation | Parameters | Expected result |
| --- | --- | --- |
| [Rectangle](../../Patches/NP2kai/0197-gdc-rectangle-path.patch) | Set pitch 43, cursor at 4800h bit 0, XOR (21h), FIGS (4Ch) with type 40h and DC, D, D2, D1, DM of 3, 8, 26, −1, 8. Start FIGD (6Ch). | A 27 × 9 outline with 68 dots. Consecutive rows are 86 bytes apart. All four corners remain. CURD returns to 4800h with MASK=0001h. |
| [Arc](../../Patches/NP2kai/0198-gdc-arc-radius.patch) | Pitch 40, cursor at 4800h bit 0, SET (23h), type 20h and values 6, 7, 14, −1, 1. Start FIGD. | The first dot is masked. In rows 1–6 the visible x offsets are 0, 0, 1, 1, 2, 3. The next position is row 7, x=4. CURD returns 4918h with MASK=0010h. |
| [Character](../../Patches/NP2kai/0199-gdc-character-fill.patch) | Start on FFh bytes at 4800h bit 0, pitch 40, zoom 1, REPLACE (20h). Load PRAM bytes 8–15 with `00 00 00 00 00 00 04 11` via 78h. Issue FIGS with type 12h, DC=1, D=D2=5, then GCHRD (68h). | Expect 8Fh at A800:1000 and 27h at A800:0FB0. The low three bits of each byte remain set. CURD points at 47B0h with MASK=0001h. |

FIGS values following the type byte are little-endian 14-bit fields.
For an arc with radius `r` the documented settings are `D=r−1`,
`D2=2(r−1)`, `D1=−1`. The controller starts on an axis. The older
lookup table took D as the radius and clamped the step count. This
dropped the last sample in the second example. The new midpoint
calculation uses DC even when DM covers the whole interval. The
first visible point still uses pattern bit 0. Exact pattern phase on
masked steps would benefit from a logic trace on a physical board.

For GCHRD, PRAM bit 0 of byte 15 is the first source pixel. On the
return trip a five-pixel row traverses bits 4 to 0. Skipping zero
bits left old pixels on a nonzero background in REPLACE mode.
The scan reverses after every output row, including zoom copies.
The existing 768 source-pixel cap per dimension remains in force.
Nonstandard D1 for arcs and mismatched D/D2 for tiles are unverified.

## Testing and porting

[Device tests](../../Tests/CoreBench/Devices/areas.inc) are compiled
into private copies of both cores by [test-core-devices](../../Scripts/test-core-devices).
Each core checks 1,536 rectangles, 1,024 arcs, 1,280 character cases
and 2,048 horizontal edge cases. The reference uses absolute coordinates,
squared distances and independent pixel masks. It also checks CURD,
busy time, page selection, the blue/red plane boundary and the charger.
For the DOS comparison, see the [G98 instructions](../en/dos.md).

The [horizontal span](../../Patches/NP2kai/0200-gdc-tile-words.patch)
and [single-dot address](../../Patches/NP2kai/0201-gdc-figure-bits.patch)
optimisations can be reviewed separately. Run the tests before and
after applying them. Only ordinary VRAM is eligible. In particular,
grouping writes on the EGC bus could change the number of times that
its internal state advances. The guest's busy interval continues to
count output pixels, including zero bits.

See the NEC [logic unit](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=26),
[figure definitions](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=44)
and [circle endpoint discussion](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=79),
plus [PC-9801 Bible, pp. 147–149](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=149).
