# Run N98 under PC-98 DOS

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
| `/W` | Requires DOS 3 or later and at least 64 KiB free. Creates a new `N98TEST.TMP` in the current directory, writes in 8 KiB blocks, closes, reopens, checks every byte and EOF, then deletes it. An existing name fails the test. An interruption can leave the temporary file behind. |
| `/G` | Uses BIOS INT 18h to select planar 640×400. Tests eight off-screen bytes of the blue plane and restores their contents, the cursor address and mask on normal completion. **Video mode and some drawing settings persist.** |
| `/X` | Includes `/G` and tests the μPD72020 write mask. Use only on compatible hardware. Leaves the mask open and normal addressing enabled. |

Combine options as needed. Repeat each run with the same configuration. Record the computer model, CPU and clock, controller and 2.5/5 MHz setting, scan rate, DOS, resident programs, disk interface, arguments and complete output. Exit codes are 0 for success, 1 for a mismatch or I/O failure and 2 for an argument or memory problem.

## Reading the output

Guest numbers are hexadecimal. Divide `t` by 307,200 for seconds. The 24-bit ARTIC counter wraps after about 54.6 seconds. An unstable read or zero elapsed time prints `N/A`. Disregard timings on systems without this counter or when a measurement spans a full wrap.

| Row | Interpretation |
| --- | --- |
| CPU | Addition and subtraction flags `08940814` and signed division. The 65,536 multiply, add and rotate iterations produce `67C7`. |
| RAM | Copy 8 KiB 128 times, expecting `782A`. Separately check overlapping backward moves and guards on both sides. |
| FPU / FILE | Expect `000200036001` and `OK`. File time includes checking and closing. DOS caching affects it. |
| SYNC | BIOS byte 054Dh bit 2, changed status bits and the combined time `high` in vertical sync over eight periods of total time `t`. The duty cycle is `high / t`. |
| SCAN | H and V count asserted status bits 6 and 5 over 32,768 samples. The first four digits are port 60h and the last four are A0h. Samples are sequential and depend on start phase and polling rate. |
| FIFO / WDAT | Low three CSRR status bits `0101`, masks `00083CC3`. Replace, complement, clear and set give `BDDB99998118BDDB`. A separate timer covers 16,384 masked words. |
| DRAW / burst / RDAT | Expect `FF1F00FC`, `FFFFFFFF00009999` and `9966A55A`. |
| WMASK | NP2A returns `3CC33C0300C0` with the μPD72020 and `FFFFFF1F00FC` with the μPD7220. Do not rely on this for hardware detection. |

## Reproducing a run on the Mac

Use Xcode, Python 3 and the [DOS test script](../../Scripts/test-core-dos). The first command creates both a standalone executable and a ZIP with DOS-readable instructions. Existing files are never replaced.

```sh
Scripts/test-core-dos --output N98.COM --kit N98.zip
Scripts/test-core-dos --freedos /path/to/fd98_2hd.img \
  --freedos-hdi /path/to/FD98_HD_250M.hdi \
  --multiplier 1 --multiplier 8 --multiplier 96
```

Supply either or both of the [FreeDOS(98) 20220123](https://bauxite.sakura.ne.jp/software/dos/freedos.htm) 2HD and 250 MB HDI images. The runner verifies the SHA-256 of each private copy before adding the program to FAT12 or FAT16. It boots DOS and reads text VRAM. Host summaries show decimal ticks and H/V counts. The separate `ms` column measures wall time including boot.

With the internal BIOS at 24 kHz, [core 4ff36f0e](https://github.com/shunnag/NP2A/commit/4ff36f0e508cfd986ec47505910e1b29ce7da930) passed 108 cases covering three CPUs, three disk paths, two controllers, two GDC clocks and three CPU multipliers. Three more checks preserved a pre-existing file. Only IA-32 used `/F`. The runner compares `/X` across both emulated models.

| Multiplier | Eight periods | In sync | Masked 16,384-word transfer |
| --- | ---: | ---: | ---: |
| 1 | 43,554–43,562 | 780–802 | 3,785–3,813 |
| 8 | 43,555–43,557 | 791–794 | 3,651–3,654 |
| 96 | 43,555–43,556 | 791–794 | 3,633–3,634 |

All times in this table are NP2A ARTIC ticks. The nominal 8 of 440 lines (1.82%) agree with [NP21/W's hardware survey](https://simk98.github.io/np21w/docs/vsync.html). IRQ2 follows the leading edge used by most systems surveyed. The Xa10/C and Xe10 trailing-edge variants remain outside this model. Horizontal blank lasts 26 of 106 character periods. Bit 6 follows the [NEC status register description](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=107). N98 has yet to be measured on a physical PC-98.
