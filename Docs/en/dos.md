# Run N98, G98 and T98 under PC-98 DOS

[Core performance and compatibility](performance.md) · [日本語](../ja/dos.md) · [Source](../../Tests/CoreBench/DOS)

Use the same `N98.COM` on a PC-98 and in NP2A to compare fixed amounts of work. The program prints checksums and timings. It ships without DOS, ROMs or disk images.

## On a PC-98

Start in text mode on a scratch disk. Running `N98` alone checks the CPU, memory and display timing without changing video mode or writing a file. Pick a fresh filename for redirection. DOS overwrites the target of `>`.

```bat
N98
N98 > RUN01.TXT
```

| Option | Requirements and effects |
| --- | --- |
| `/F` | **Requires a working 287 or later x87**. Saves the FPU state, tests rounding of 2.5 and a square root, times 8,192 additions and restores the state. |
| `/P` | **Requires a working 387 or later x87**. Includes `/F`, then checks remainders, extraction and scaling, negative packed decimal and directed rounding of pi. |
| `/W` | Requires DOS 3 or later and at least 64 KiB free. Creates a new `N98TEST.TMP` in the current directory, writes in 8 KiB blocks, closes, reopens and checks every byte. It reopens again for 16 seeks and a short read at EOF before deleting the file. An existing name fails the test. An interruption can leave the temporary file behind. |
| `/D` | Boot from a fixed disk supporting extended SENSE (AH=84h) and relative addressing. Reads the first sector two ways and issues VERIFY for the first, last and first invalid positions. No writes. Floppy boot reports `HDD skip`. |
| `/R` | **Boot from a standard 2HD with eight 1,024-byte sectors per track.** Leave it inserted. Reads 17 IDs, compares separate and multi-track reads and checks VERIFY. No writes. Fixed-disk boot reports `FDD skip`. |
| `/V` | New in N98 10. [Measure RAM and blue-plane transfers](#compare-ram-and-vram-with-the-same-word-count) with the charger off. Add `/E` on supported systems for GRCG and EGC timings. |
| `/G` | Uses BIOS INT 18h to select planar 640×400. Tests eight off-screen bytes of the blue plane and restores their contents, the cursor address and mask on normal completion. **Video mode and some drawing settings persist.** |
| `/X` | Includes `/G` and tests the μPD72020 write mask. Use only on compatible hardware. Leaves the mask open and normal addressing enabled. |
| `/L` | Includes `/G`. Draws a partial line, adds a dot without repositioning and replaces a pending command. Saves and restores the last 768 bytes of the blue plane. |
| `/H` | New in N98 9. Adds [four DGD comparisons](../upstream-reports/27-gdc-reset-pitch.md#dgd-and-vertical-steps) to `/G`. Start in standard text DOS with the charger off. Restores and checks the last 768 blue bytes. Resets zoom and leaves drawing settings changed. |
| `/C` | **For a PC-9821 with 16 colours, EGC and 09A0h readback.** Includes `/G`, then tests the mode lock and plane protection. Restores one off-screen word per plane and leaves the charger off. The tile data and plane mask persist. |
| `/E` | New in N98 8. **Same hardware and starting state as `/C`.** Tests CPU word transfers through the EGC. Running `/E` alone skips `/G`. Restores and rechecks 32 bytes per plane beyond 640×400 and leaves the charger off. EGC register settings persist. |
| `/B` | New in N98 8. Includes `/C` and shares its prerequisites. Compares CPU and GDC writes in extended mode. Saves and restores the same 32 bytes per plane as `/E`. EGC register settings persist. |

**Use N98 7 or later for `/C` on hardware.** Start in standard text DOS with the charger off and the EGC in compatible mode. Version 7 writes FFF0h to port 04A0h before clearing Ex, as specified by [NEC, p. 194](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=205). Earlier versions omitted that step. If Ex is already set, `/C` skips its mode and plane tests. The preceding `/G` check still changes the display mode.

Combine options as needed. Repeat each run with the same configuration. Record the computer model, CPU and clock, controller and 2.5/5 MHz setting, scan rate, DOS, resident programs, disk interface, arguments and complete output. Exit codes are 0 for success, 1 for a mismatch or I/O failure and 2 for an argument or memory problem.

## Reading the output

Guest numbers are hexadecimal. Divide `t` by 307,200 for seconds. The 24-bit ARTIC counter wraps after about 54.6 seconds. An unstable read or zero elapsed time prints `N/A`. Disregard timings on systems without this counter or when a measurement spans a full wrap.

| Row | Interpretation |
| --- | --- |
| CPU | Addition and subtraction flags `08940814` and signed division. The 65,536 multiply, add and rotate iterations produce `67C7`. |
| ALU | Signed product `FFFEA070`, decimal adjustments `3458`. The difference between the initial SP and the value pushed by `PUSH SP` is `0002` on the V30 and `0000` on the 286 and IA-32. |
| SHIFT | N98 6 rotates AL left and an odd-addressed word right through carry. It compares each CL count from 0 to 255 with an independent one-step model. `first` gives the first mismatching count. `FFFF` means all rotations matched. |
| RAM | Copy 8 KiB 128 times, expecting `782A`. Separately check overlapping backward moves and guards on both sides. |
| FPU / FILE | Expect `000200036001` and `OK`. File time includes checking and closing. DOS caching affects it. |
| 387 | `FPREM` and `FPREM1` quotient flags `42000100`, twice the reconstructed 12.5 and its exponent `00190003`, and scaling 8 by ±1.5 gives `00100004`. |
| 387 BCD | Add 1 to −123456789012345678 to get `80123456789012345677`. The low word of pi is `C234` rounded down and `C235` rounded up. |
| SEEK | Check data around 16 boundaries using the tag in each 128-byte chunk. A final read must return only the last 16 bytes and preserve the following byte. |
| HDD | `DA` identifies the boot unit. Read `B+C+HS` as 4, 4, 2 and 2 digits for bytes per sector, cylinders, heads and sectors per track. `END` gives the actual AH for the out-of-range command. |
| FDD | Read `HD+CHRN` as five bytes after VERIFY. The ST0 head bit comes first, then the next cylinder, head, sector and size code. `END` is AH from requesting one byte past the track with MT off. |
| SYNC | BIOS byte 054Dh bit 2, changed status bits and the combined time `high` in vertical sync over eight periods of total time `t`. The duty cycle is `high / t`. |
| SCAN | H and V count asserted status bits 6 and 5 over 32,768 samples. The first four digits are port 60h and the last four are A0h. Samples are sequential and depend on start phase and polling rate. |
| FIFO / WDAT | Low three CSRR status bits `0101`, masks `00083CC3`. Replace, complement, clear and set give `BDDB99998118BDDB`. A separate timer covers 16,384 masked words. |
| DRAW / burst / RDAT | Expect `FF1F00FC`, `FFFFFFFF00009999` and `9966A55A`. |
| WMASK | NP2A returns `3CC33C0300C0` with the μPD72020 and `FFFFFF1F00FC` with the μPD7220. Do not rely on this for hardware detection. |
| DDA | The partial line and following dot give `030000F00008`. The next word is `7ED9` at 2.5 MHz or `7F29` at 5 MHz, with masks `0010` then `0020`. Replacing the pending list gives `FFFF0000`. |
| CHG | The four mode reads give `gate=06`. In blue, red, green and intensity order the TDW words are `C35AB1B10303F0F0` and the RMW words are `425AC35A431AC2DA`. |
| EGC | NP2A shows the blue plane without prefetch (`first=C35A`), two rows with prefetch (`rows=694B2ACFBD4413F8`) and the swapped start offsets (`ctrl=2D5A3CA7`). The first mismatch gives `word` (00–3F across blue, red, green and intensity, 16 words each), `got` and `want`. [Hardware report and procedure](../upstream-reports/24-gdc-figures.md#cpu-word-transfers) |
| BUS | In N98 12, `/` separates the 68- and 84-pixel trials. Each group starts with the first word followed by five or six CPU writes. Red `p01`, green `p02` and intensity `p03` appear only when they differ from blue. DOS reports the raw words without grading them. [Procedure and limits](../upstream-reports/24-gdc-figures.md#observing-gdc-writes-in-extended-mode) |

N98 4 adds [fixed-disk BIOS checks](../upstream-reports/26-fixed-disk.md) with `/D`. The buffers start at physical 4 KiB boundaries. The program compares the two reads and checks that VERIFY leaves memory alone. A sample line is `HDD DA=80 B+C+HS=02000EB50811 R+V=OK END=78`. Real boards may return different error codes. The out-of-range test checks carry.

[Shift and rotate](../upstream-reports/31-i286-shifts.md) counts in labels are decimal. Results are hexadecimal. For a V30 with a `PUSH SP` delta of `0002`, expect `RCL32=0028 SHL33=0000 SAR255=FFFF sum=3D67`. For a 286 or later with a delta of `0000`, expect `RCL32=0081 SHL33=0002 SAR255=FFFF sum=FE74`. Undefined flags do not affect the DOS verdict.

N98 5 adds [floppy BIOS checks](../upstream-reports/29-floppy-bios.md) with `/R`. It reads the last sector on side zero and the first on side one of cylinder zero, then compares the two with a 2,048-byte multi-track read. VERIFY ends on side zero and must leave memory unchanged. A typical line is `FDD DA=90 ID+MT+V=OK HD+CHRN=0000010103 END=30`. The test accepts any rotational order. On error it prints AH, CX and DX for READ ID or the step number and AH for later commands.

The same `/R` run on 36 configurations before and after [1c3335e5](https://github.com/shunnag/NP2A/commit/1c3335e591570ad8feed32b7a67a1ac5f4bca5ee) caught a jump to the next cylinder every time before the fix. All 36 passed afterwards. All 72 kept the same whole-disk SHA-256. Physical PC-98 testing is pending.

On failure, the first byte of `step+AH` identifies the step. 01 is geometry, 02 and 03 are absolute and relative reads, 04 compares the data and 05 through 07 check the first, last and invalid positions including the buffer guard. The second byte is AH.

N98 3 introduced `/L` and `/C` to check the [GDC and charger fixes](../upstream-reports/24-gdc-figures.md). Address predictions assume a 40- or 80-word pitch at 640×400. If 09A0h cannot confirm the expected state, `/C` reports failure and skips its plane writes.

Since N98 2, the test with `/P` reproduces the [x87 cases](../upstream-reports/22-x87-instructions.md) in DOS. Build 23 passed `/F` but returned `scale=00170003` and `PI low=C000C000` under `/P`.

### Compare RAM and VRAM with the same word count

The [transfer test](../../Tests/CoreBench/DOS/vrtime.inc) requires N98 10 or later. **Start in standard planar text DOS with the charger off.** Avoid scroll or display modes and resident programs that use off-screen VRAM. Let the run finish without interrupting it.

- `N98 /V` uses the blue plane and leaves the display mode and charger alone.
- `N98 /V /E` requires a **PC-9821 with 16 colours, EGC and 09A0h readback** in EGC compatible mode. This runs the usual `/E` checks first and measures all four planes. The charger is off at exit. Tile and EGC register settings persist.

| Index | Field | Work |
| ---: | --- | --- |
| 0 | base | Measure overhead with zero iterations of `REP MOVSW` |
| 1–3 | RAM, toB, BtoB | `REP MOVSW` from RAM to RAM, RAM to blue, and blue to blue |
| 4 | fill | `REP STOSW` on blue |
| 5–6 | TDW, RMW | The same `REP STOSW` through the GRCG with tile and masked writes |
| 7 | EGC | Aligned `REP MOVSW` across four planes |

Each transfer moves 128 words per block for 256 blocks, or 32,768 CPU word operations. Four-plane operations write more bytes. Each timed region starts after setup and ends before teardown. Interrupts are masked for one block at a time. These are sums of raw ARTIC ticks. No overhead is subtracted and there is no hardware speed threshold.

The test saves 516 bytes at 7D7Eh–7F81h per plane. It checks source, destination and both guard words after each method and reads back the saved region after restoring it. Each bit of `VR check` flags a mismatch at the index above. The separate `restore` flag reports failed restoration. Both fields should read `00`.

N98 10 displayed `N/A` for all totals when RAM took a multiple of 256 ticks from 256 to 65,280. The zero check skipped the middle byte. N98 11 [checks all 24 bits](../../Tests/CoreBench/DOS/vr-report.inc). Repeat any N98 10 run that printed `N/A` to obtain new measurements.

Both N98 (since version 10) and G98 (since version 4) [read 005Eh, 005Ch and 005Eh as words](../../Tests/CoreBench/DOS/clock.inc), following the [ARTIC port description](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=102). They retry if the upper 16 bits change or if the two ports disagree on bits 8–15. After 16 unsuccessful attempts the programs report `N/A`.

## Compare observations from a PC-98 with NP2A

Check the [hardware requirements](#on-a-pc-98) first. Redirect one run to a new file under DOS, for example `N98 /V > VR.TXT`, `N98 /H > STEP.TXT` or `N98 /B > BUS.TXT`. Use N98 10 through 12 for `/V`, 9 through 12 for `/H` and 8 through 12 for `/B`, `/E`, `/G`, `/L`, `/C` or `/X`. You can combine groups in one run. Copy the original file to the Mac and run the matching command from the repository with Python 3.

```sh
Scripts/test-core-dos --read-n98 VR.TXT
Scripts/test-core-dos --read-n98 STEP.TXT
Scripts/test-core-dos --read-n98 BUS.TXT
```

- `/G` compares seven FIFO and drawing results. `/L` adds the interrupted line and next position. `/C` adds the gate and two four-plane writes. `/E` separates the initial write, the two prefetched rows and the control transfer. The first mismatch reported by DOS includes the plane and word within that plane, both zero-based decimal. A VRAM restoration failure is reported separately. Timings do not affect the comparison.
- The report retains failed 09A0h checks and GDC timeouts. A skipped transfer adds no samples. An early failure before the four reads can also give `gate=00`.
- `/X` reports which NP2A setting (μPD7220 or μPD72020) matches `WMASK`. A third pattern produces `DIFF`. This test cannot identify the chip in a physical PC.
- VR reports decimal ticks and milliseconds, including timing overhead. `time/RAM` divides each duration by the RAM copy duration for the same word count. Smaller ratios mean less time. The reader omits ratios if the clock is unavailable or a transfer or restoration check failed. No duration or missing count alone causes a failure.
- Each DGD setting has two independent step estimates in words. `data-step` uses the observed data and `EAD-step` uses the next address. A `?` means the pattern did not identify 20, 40 or 80. The mask is hexadecimal. The decimal `extra` counts changes outside the sampled words, or anywhere in the input for RDAT.
- BUS shows blue as `p00` and lists any planes that differ. `00F0=4` locates the marker at the fourth subsequent write. For N98 12, `advance` is the number of words advanced modulo 30, assuming both trials advance by the same whole number of words. Ambiguous data gives `?`.
- A difference from the [NP2A predictions](../ja/display-evidence.md) prints `DIFF` and both values, even after `N98:OK`. Exit status 0 means the observations match and DOS checks passed. Status 1 indicates a difference, a DOS failure or a nonzero VR check or restoration flag. Status 2 indicates an unreadable or incomplete input. The log omits the command line. Verify that it contains each group you requested. A difference alone cannot establish a hardware fault.

## Reproducing a run on the Mac

Use Xcode, Python 3 and the [DOS test script](../../Scripts/test-core-dos). The first command creates both a standalone executable and a ZIP with DOS-readable instructions. Existing files are never replaced.

```sh
Scripts/test-core-dos --output N98.COM --kit N98.zip
Scripts/test-core-dos --freedos /path/to/fd98_2hd.img \
  --freedos-hdi /path/to/FD98_HD_250M.hdi \
  --multiplier 1 --multiplier 8 --multiplier 96
```

Supply either or both of the [FreeDOS(98) 20220123](https://bauxite.sakura.ne.jp/software/dos/freedos.htm) 2HD and 250 MB HDI images. The runner verifies the SHA-256 of each private copy before adding the program to FAT12 or FAT16. It boots DOS and reads text VRAM. Host summaries show decimal ticks and H/V counts. The separate `ms` column measures wall time including boot.

With the internal BIOS at 24 kHz, [core 8050a2f3](https://github.com/shunnag/NP2A/commit/8050a2f3339b65f6a614affa58a406aaa8d790a1) passed 108 cases covering three CPUs, three disk paths, two controllers, two GDC clocks and three CPU multipliers. Three more checks preserved a pre-existing file. Both copies of the allocation table matched the original after cleanup. Every case used `/L`. Only IA-32 used `/P` and `/C`. The runner compares `/X` across both emulated models. Fixed disks also ran `/D`. Nine more runs of `/D` alone preserved the full images. All six copies shortened by one sector reported `06D0`.

| Multiplier | Eight periods | In sync | Masked 16,384-word transfer |
| --- | ---: | ---: | ---: |
| 1 | 43,552–43,562 | 787–801 | 3,786–3,813 |
| 8 | 43,555–43,556 | 790–794 | 3,651–3,655 |
| 96 | 43,555–43,556 | 791–793 | 3,633–3,634 |

All times in this table are NP2A ARTIC ticks. The nominal 8 of 440 lines (1.82%) agree with [NP21/W's hardware survey](https://simk98.github.io/np21w/docs/vsync.html). IRQ2 follows the leading edge used by most systems surveyed. The Xa10/C and Xe10 trailing-edge variants remain outside this model. Horizontal blank lasts 26 of 106 character periods. Bit 6 follows the [NEC status register description](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=107). N98 has yet to be measured on a physical PC-98.

### Compare VSync and IRQ2 with VSIRRCHK

Supply the original `VSIRRCHK.zip` or the enclosed `VSIRRCHK.COM` from [NP21/W’s hardware survey](https://simk98.github.io/np21w/docs/vsync.html) locally. Neither file ships with NP2A.

```sh
Scripts/test-core-dos --freedos /path/to/fd98_2hd.img \
  --vsirrchk /path/to/VSIRRCHK.zip --multiplier 8
```

The runner checks SHA-256 and boots a clean private copy without the resident drivers for each of 12 cases per multiplier. The COM prints hexadecimal counters. The runner reports decimal indices for GDC status bit 5 rising (`high`), PIC IRQ2 pending (`irq2`) and bit 5 falling (`low`). The fraction of samples with bit 5 set is `span`. [Results and comparison with hardware (Japanese)](../ja/display-evidence.md#同じプログラムによる修正前後の比較).

At 24 kHz the regression check allows one sample between the start and the request and a span above 1% and below 3%. This catches the older full-blanking pulse. Sampling costs vary, and some machines request IRQ2 at the end. Do not apply this test window to those machines or other scan rates.

### Compare EGC and GRCG timings with ReC98

Use the [original ZIP](https://rec98.nmlgc.net/blog/static/2025-09-10-benchmarks.zip?f7f047c9) from
[the ReC98 article](https://rec98.nmlgc.net/blog/2025-09-10#xfade-res-2025-09-10).

```sh
Scripts/test-core-dos --freedos /path/to/fd98_2hd.img \
  --blitperf /path/to/2025-09-10-benchmarks.zip
```

- The runner verifies the ZIP's SHA-256 and boots `xfade386.exe` and `wide386.exe` on separate, disposable floppy copies. It creates two striped 640 × 400 Pi images for the crossfade. No game assets are required.
- Both runs use IA-32, μPD72020 at 2.5 MHz, IRQ2 at the start of VSync and default VRAM waits. The CPU clocks are 1.9968 MHz × 8 and 2.4576 MHz × 27. The faster setting uses more draws to keep even the shortest step above one retrace.
- Each row gives the width, elapsed retraces for four methods and the same counts divided by the number of units in the heading. A unit is one crossfade or 128 wide sprites of height 40 (nominally 5,120 rows). These figures include clipping and page switching. The `HOST` line reports elapsed time on the Mac.

[Hardware results and NP2A measurements (Japanese)](../ja/display-evidence.md#合成と横長転送の所要時間) vary by model. The runner checks completion and table integrity. It does not grade speed or pixel accuracy.

## Compare the two panels with G98

Start `G98 /V`, `G98 /V2` or `G98 /V3` in standard 80-column text DOS. Press a key when done. `G98 /A`, `G98 /A2` and `G98 /A3` return automatically after a short display. Without arguments G98 only prints usage. All three tests select 640 × 400 digital colour and **overwrite graphics page 0**. G98 returns to text and leaves the new picture, palette and drawing settings in place.

The CPU draws the left panel and the GDC draws the right. G98 3 and later have three charts.

| Press a key | Automatic | Check | B/R/G sums |
| --- | --- | --- | --- |
| `/V` | `/A` | Spokes stop inside the octagon. Dashes and colours agree. | `D65D5757D371` |
| `/V2` | `/A2` | Both panels show 98. Check the small circles and slanted stripes. | `8049E35970D5` |
| `/V3` | `/A3` | Three bands of mountains and a sun, followed by the blue header. | `20896EB39F79` at 2.5 MHz, `F2A122BCA8D4` at 5 MHz |

The first release had a different header and reported `2888CF81FEB1` on the line chart. Numbers below the stripes give their width in dots. If only one orientation looks wrong, also check scanout and display scaling.

- Look for `diff bytes=0000` and `G98:OK`. For each plane G98 reads the first 32,000 bytes (32,768 for the third chart) as words. It rotates the running 16-bit sum left one bit before adding each word.
- `diff bytes` counts mismatches between the two 288 × 208 panels (288 × 82 in the first band on the third chart) across three planes. G98 reports the first right-hand address and both bytes. The display may still show errors with matching sums. Record the machine, CPU, GDC, clock rate, DOS version, full output and a photograph.
- `t` is in hexadecimal ARTIC ticks. On the left, `CPU software` covers the calculations and writes for 341 single-plane lines on the first chart or 56 lines on the third. `CPU bitmap load` times the transfer of the prepared second panel. On the right G98 times the commands and completion wait for each chart. The timers exclude the background, the 5 MHz copy and verification. Relative speeds depend on this picture and command sequence.

```sh
Scripts/test-core-dos --display --output G98.COM --kit G98.zip
Scripts/test-core-dos --display --freedos /path/to/fd98_2hd.img \
    --freedos-hdi /path/to/fd98_hd_250m.hdi --capture G98.png --capture-areas G98A.png \
    --capture-pitch G98P.png --multiplier 1 --multiplier 8 --multiplier 96
```

The Mac computes points from the line or circle equation and samples the source tiles directly. It checks 96,000 VRAM bytes (98,304 on the third chart) and all 256,000 output pixels twice, eight frames apart. After all tests pass, `--capture` saves the first verified line chart, `--capture-areas` saves the shapes chart and `--capture-pitch` saves the pitch chart. The runner compares the entire cloned disk before and after each test. Before the [line fix](../../Patches/NP2kai/0194-gdc-line-steps.patch) the emulator differed in 4,414 bytes and 6,736 pixels. Before the [arc and character changes](../upstream-reports/25-gdc-areas.md) the second chart differed in 1,992 bytes and 2,824 pixels. Both charts matched across 108 configurations after the changes.

### Check row addressing and wraparound

`/V3` sets PITCH to 128. Display fetches advance 256 bytes per row at 2.5 MHz and 128 bytes per row at 5 MHz. At 5 MHz, G98 compacts the rows after timing and makes a second copy of the 16 KiB band. At either rate you should see three full 128-line bands and a final 16-line header. The test turns off graphics output before returning to the standard BIOS pitch.

Before the [pitch fix](../upstream-reports/27-gdc-reset-pitch.md) all 54 configurations at 2.5 MHz had correct VRAM. Their screens were solid blue with 207,018 incorrect pixels. All 54 at 5 MHz matched. Both clocks passed after the fix. Measurements on a physical PC-98 are pending.

## Check cursor shape, pitch, columns and rules with T98

Use standard colour text DOS at 80 × 25 with 16 dots per row. Start at the top of text page zero with graphics off. Disable custom display drivers and resident programs that write to the screen. T98 temporarily overwrites the displayed text and attributes. It writes no files.

`T98 /V` waits for a key at each step. Esc exits early. `T98 /A` displays each stage for about 32 frames. With no arguments T98 prints instructions.

| Stage | What to look for | Setting |
| --- | --- | --- |
| 1 | T98 above a white block in a cyan box, eight colours and stripes below | 80 cells per row, cursor on all 16 lines |
| 2 | Only the white block changes to a three-dot-high underline | CCHAR starts at 13 instead of 0 |
| 3 | Each successive row shifts two cells to the right. The picture wraps. | PITCH changes from 80 to 78 |
| 4 | Alignment returns and the cursor disappears | Restore PITCH=80 and hide the cursor |
| 5 | The fine stripes and borders change | Select 40 columns with 05h at port 68h |
| 6 | Same picture as stage 4 | Select 80 columns with 04h |
| 7 | Vertical rules disappear while underlines remain | Select semigraphics with 01h |
| 8 | Rules return as in stage 4 | Select vertical rules with 00h |

Text memory stays constant across all eight stages. T98 restores and reads back 2,000 words and 2,000 attribute bytes. It restores the cursor position before printing. It restores 80 columns and resets the pitch and cursor to standard settings. Custom shapes and cursor hiding are lost. Inspect the screen even when T98 reports `T98:OK`.

```sh
Scripts/test-core-dos --text --output T98.COM --kit T98.zip
Scripts/test-core-dos --text --freedos /path/to/fd98_2hd.img \
    --freedos-hdi /path/to/fd98_hd_250m.hdi --capture T98.png \
    --capture-cursor T98C.png --capture-pitch T98P.png \
    --capture-wide T98W.png --capture-no-rules T98N.png \
    --multiplier 1 --multiplier 8 --multiplier 96
```

The Mac checks 6,000 bytes of text memory and 256,000 pixels twice per stage, eight frames apart. It computes the reference from reverse video, vertical rules, underlines and the cursor without using a font. The PNGs show the first verified configuration. Across 108 configurations the [pitch change](../upstream-reports/27-gdc-reset-pitch.md) corrected 98,666 pixels in stage three. The [cursor fix](../upstream-reports/28-text-cursor.md) corrected 104 pixels in stage two.

Version 2 adds stages 4–8. Before the [port 68h fix](../upstream-reports/30-attribute-scanout.md), all 108 cases differed by 20,341 pixels in stage 5 and 3,087 in stage 7. All eight stages matched in every configuration after the fixes. Stages 4, 6 and 8 must be identical. Physical PC-98 testing is pending.
