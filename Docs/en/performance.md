# Core performance and compatibility

[Documentation](../README.md) · [日本語](../ja/performance.md) · [Patch list](../../Patches/NP2kai/README.md) · [App tests](testing.md)

NP2A reduces the time the Mac needs to perform the same work while preserving the guest clock and display refresh schedule. Normal builds include the patched sources. No settings changes are needed.

## Comparing DOS with a physical PC-98

[PC-98 DOS tests](dos.md) cover CPU, x87, memory, disk and GDC measurements with N98 and visual checks of graphics and text with G98 and T98.

## Changes in build 14

- During PC-9821 startup, `RDTSC` could wrap from near the 64-bit limit to zero. [0104](../../Patches/NP2kai/0104-ia32-reset-tsc.patch) restores the time already charged through the next event when the CPU resets.
- [0100](../../Patches/NP2kai/0100-ia32-x87-zero.patch) prevents a shift by 64 on a 64-bit value during x87 normalization. This includes additions and subtractions of signed zeros. The sign and existing exception flags are preserved.
- [0105](../../Patches/NP2kai/0105-ia32-x87-precision.patch) applies guest precision control to the four basic arithmetic operations and square root. **Programs selecting a 24-bit or 53-bit significand can now produce different results.** The default remains 64 bits. The saved state format is unchanged.
- [0106](../../Patches/NP2kai/0106-perf-ia32-x87.patch) speeds up x87 operations on PC-9821. On an M4 Max, the thirteen x87 workloads on the mainline core ran 1.08–1.57× as fast, with a median speedup of **1.21×**. See [operations, checks and measurements](x87.md).

## Changes in build 13

The standard cores use [19 groups of changes tested separately in NP2A-RS](https://github.com/shunnag/NP2A/blob/161632b024ffb253cd2829fa0a4a3962478d448c/Docs/RS/port.md). Three improve performance. They cover accesses to the last page of conventional RAM (0068), repeated EGC fills (0078) and REP MOVS and STOS across pages (0099). The latter two check the latch behaviour or physical memory layout before batching writes. The RS processor, JIT and multiprocessing remain on the experimental branch.

The fixes cover IA-32 instructions and exceptions, the IDE BIOS work area, [audio and device timing at high multipliers](settings.md#base-clock-and-multiplier) and the high-resolution timer on resume. We resumed `mixed` and `pg-copy` states from build 12 in build 13 and found identical results for the next 48 frames. Keep the original states if you plan to downgrade. The older timer code can produce different results when reading newer states.

The [hardware comparison](https://github.com/shunnag/NP2A/blob/v0.86.104.260905.20/Docs/core-vectors.tsv) matched the build 12 report. The two versions of the core with and without optimisations agreed on all 697,240 executions. The same 541 cases differed from the hardware recordings. The tables in the next section cover changes through build 12 and exclude the three new optimisations.

## Results on Apple Silicon

[CPU time in the app](#process-cpu-time-during-real-time-playback) · [Frame uploads](#handing-frames-to-metal-in-np2a) · [Hardware recordings](#comparison-with-hardware-recordings) · [Reproduction](#reproducing-the-comparison) · [Standalone patch](#test-the-patch-on-upstream-np2kai)

During real-time playback at 96 kHz on an M4 Max, patches 0038–0047 and shared textures reduced median process CPU time in the standard app by 7.7% on PC-9821 and 6.4% on PC-9801. This workload combines arithmetic, memory access, video and FM. Four of five pairs on PC-9821 and three of five on PC-9801 used less CPU time.

The tables below measure the core alone. One reference keeps the 14 optimisations through 0037. The other removes all 24. **Patches 0038–0047** use the build through 0037 as their reference. PC-9821 times were `mixed` (1,200 frames) 503.82 → 467.25 ms and `score` (4,800 frames) 503.62 → 48.92 ms. Processing fewer host instructions during retrace polling accounts for much of the playback gain. Both sides use the same synthesizer and emit the same sample count.

Both NP2A core comparisons used macOS 27.4, Xcode 27.3, arm64 Release, NP2kai `5939e0c`, fixes 0011 and 0025, ymfm-fix, CPU multiplier 8 and 44,100 Hz. We alternated order per pair and divided median reference time by median optimised time. Values below 1× indicate a longer run. OS tests cover 2,200 frames from boot. Other tests measure a fixed interval after warm-up.

### Effects of 0038–0047

Seven pairs per row in the initial pass. [Times and rechecks for all 100 cases](../core-bench-incremental-m4-max.tsv).

| Workload | PC-9821 | PC-9801 80286 | PC-9801 V30 |
| --- | ---: | ---: | ---: |
| Arithmetic, RAM, VRAM and FM (`mixed`) | 1.078× | 1.048× | 1.035× |
| FreeDOS(98) boot and commands (`freedos`) | 1.165× | 1.058× | 1.112× |
| ELKS boot to login prompt (`elks`) | 2.518× | 1.591× | 1.395× |
| FM and SSG with retrace waits (`score`) | 10.295× | 1.002× | 1.002× |
| Integer arithmetic and branches (`alu`) | 1.280× | 0.995× | 0.992× |
| 8-bit arithmetic and branches (`alu8`) | 1.074× | 1.008× | 1.004× |
| RAM reads and writes (`data`) | 1.130× | 1.042× | 1.054× |
| High memory code and data (`hma`) | 1.467× | 1.021× | 0.996× |
| Stack access (`stack`) | 1.161× | 1.119× | 0.973× |
| x87 arithmetic (`x87`) | 0.977× | — | — |
| Protected-mode arithmetic (`pm-alu`) | 1.100× | — | — |
| Protected-mode data (`pm-data`) | 1.139× | — | — |
| Paged arithmetic (`pg-alu`) | 1.170× | — | — |
| Paged data (`pg-data`) | 1.336× | — | — |
| 32-bit VRAM reads and writes (`vram32`) | 1.141× | — | — |
| Repeated partial updates (`sparse`) | 1.158× | 1.051× | 1.029× |
| Scattered cells (`scatter`) | 1.166× | 1.108× | 1.105× |
| Spaced runs of cells (`stripes`) | 1.346× | 1.240× | 1.193× |
| Text over graphics (`overlay`) | 2.907× | 2.944× | 2.948× |
| Vertical retrace polling (`retrace`) | 6.232× | 1.003× | 0.996× |
| Paged retrace polling (`pg-retrace`) | 76.564× | — | — |
| RAM fill and copy (`copy`) | 0.992× | 0.991× | 1.005× |
| Backward copy (`reverse`) | 0.968× | 1.006× | 1.007× |
| Scan and compare (`strings`) | 1.013× | 1.006× | 1.004× |
| Interrupt wait (`idle`) | 0.995× | 0.993× | 0.999× |
| Interrupt wait with FM (`fm`) | 1.004× | 0.995× | 0.995× |

### Rechecks

We rechecked every workload with a ratio below 1× or a coefficient of variation (sample standard deviation divided by mean) over 4% on either side, on every applicable CPU. We always included `x87`, `pm-alu`, `alu8`, `hma`, `mixed`, `overlay`, `vram32`, `idle` and `fm`. Each recheck used nine pairs at twice the frame count except for the fixed OS interval. The initial readings stand. Rechecks follow at the end of each TSV. Small changes can include measurement noise.

23 of 100 cases took longer initially. Of 53 cases rechecked, 19 took longer both times.

The table includes every case slower initially and below 0.98× on recheck, plus the lowest recheck. The time difference covers all frames in that run.

| CPU | Workload | Initial | Recheck | Frames in recheck | Extra time |
| --- | --- | ---: | ---: | ---: | ---: |
| PC-9821 | `reverse` | 0.968× | 0.971× | 7,200 | 0.727 ms |
| V30 | `stack` | 0.973× | 0.977× | 2,400 | 14.191 ms |
| PC-9821 | `x87` | 0.977× | 0.978× | 2,400 | 7.236 ms |

### Combined effects of all 24 optimisations

This comparison starts with an NP2A build with all performance patches omitted. The table uses the initial five pairs. [All 100 results and rechecks](../core-bench-m4-max.tsv).

| Workload | PC-9821 | PC-9801 80286 | PC-9801 V30 |
| --- | ---: | ---: | ---: |
| Arithmetic, RAM, VRAM and FM (`mixed`) | 1.580× | 1.715× | 1.677× |
| FreeDOS(98) boot and commands (`freedos`) | 1.787× | 1.568× | 1.398× |
| ELKS boot to login prompt (`elks`) | 3.894× | 2.270× | 1.792× |
| FM and SSG with retrace waits (`score`) | 19.487× | 1.096× | 1.101× |
| Integer arithmetic and branches (`alu`) | 1.793× | 1.719× | 1.719× |
| 8-bit arithmetic and branches (`alu8`) | 2.211× | 2.011× | 2.048× |
| RAM reads and writes (`data`) | 1.464× | 1.472× | 1.462× |
| High memory code and data (`hma`) | 2.089× | 1.890× | 1.930× |
| Stack access (`stack`) | 3.767× | 1.684× | 1.498× |
| x87 arithmetic (`x87`) | 1.192× | — | — |
| Protected-mode arithmetic (`pm-alu`) | 1.471× | — | — |
| Paged data (`pg-data`) | 1.628× | — | — |
| 32-bit VRAM reads and writes (`vram32`) | 1.614× | — | — |
| Scattered cells (`scatter`) | 4.816× | 5.078× | 5.033× |
| Spaced runs of cells (`stripes`) | 3.238× | 3.200× | 3.037× |
| Text over graphics (`overlay`) | 7.926× | 7.326× | 7.348× |
| Vertical retrace polling (`retrace`) | 11.041× | 1.489× | 1.429× |
| Paged retrace polling (`pg-retrace`) | 141.627× | — | — |
| Text updates (`text`) | 9.380× | 7.894× | 7.790× |
| Full planar updates (`full`) | 13.523× | 11.790× | 11.767× |
| GRCG tiles (`tiles`) | 13.462× | 11.049× | 11.017× |
| 256-colour updates (`packed`) | 10.146× | — | — |
| RAM fill and copy (`copy`) | 62.902× | 45.987× | 45.844× |
| Overlapping copy (`overlap`) | 77.681× | 43.342× | 43.092× |
| Scan and compare (`strings`) | 32.962× | 22.832× | 22.816× |
| Paged copy (`pg-copy`) | 50.993× | — | — |
| Paged scan (`pg-scan`) | 96.207× | — | — |
| Paged comparison (`pg-compare`) | 33.832× | — | — |
| Interrupt wait (`idle`) | 1.977× | 1.044× | 1.049× |
| Interrupt wait with FM (`fm`) | 1.224× | 1.004× | 1.009× |

Median time fell in all 100 initial cases and all 30 rechecks.

[Individual paired times](../core-bench-samples-m4-max.tsv) cover both NP2A references and the SDL3 run below. Repeated transfers and uninterrupted polling show particularly large ratios. The effect in an application depends on its workload. These results cannot predict frame rates at normal speed or power use.

## Changes and limits

- **Vertical retrace on the PC-9821.** The IA-32 core recognises a short loop that reads GDC port 60h or A0h, tests bit 5 with `TEST` or `AND` and jumps back to the same `IN`. It checks privileges, the bound handler and the command FIFO, then accounts for whole iterations before the next event, including I/O bus cycles. The final port read samples horizontal sync and leaves the original flags and cycle budget. A required I/O bitmap check or extra instruction keeps the ordinary path.
- **IA-32 instructions and memory.** The decoder keeps the next instruction pointer within a validated 4 KiB code page and reads live bytes each time. It handles common arithmetic, immediates, shifts, branches and some real-mode stack operations, near calls and returns. Paged operands must have valid segments, sufficient permissions and an existing translation into ordinary RAM. Page walks, device accesses, faults and boundary cases go through upstream handlers. The Darwin build also saves less signal-mask state for synchronous exceptions. Byte registers use the original lookup table. Register-immediate `TEST` stays in the loop only when the whole instruction fits on the same page. Ordinary table entries such as x87 can dispatch immediately.
- **80286 and V30.** The register path reads the opcode and ModR/M together. The main memory handlers calculate the 24 effective address forms directly, respecting SS for BP, segment overrides, signed displacements and 16-bit wrap. High-memory accesses check A20 and the memory map. V30-specific instructions retain their own handlers. The `83h` register form fetches its ModR/M and signed immediate together when both bytes share a RAM window.
- **Transfers and searches.** REP handling accounts for the remaining clocks, direction, overlap and access boundaries. The two cores also recognise forward real-mode `STOS` / `LOOP` and `SCAS` / `LOOPE` in ordinary RAM. A store that could change the loop remains scalar. The original handlers execute the final iteration to set flags and determine the stopping point. The 80286 and V30 check only four entries in the normal dispatch table. Single stepping and DMA keep their usual paths.
- **Partial updates and text over graphics.** For each group of 16 cells the renderer expands one to three changed cells individually. For denser changes NEON selects between expanded pixels and the previous contents. Before using a smaller text table the renderer verifies all 16 background combinations for each of the eight text colours. The VRAM bank, read and write waits, EGC and GRCG semantics stay intact.
- **Sound and disks.** PCM compaction runs only when a write needs space at the front of the queue. The same rule covers mixing, recording and padding. Buffer capacity and disk handling stay unchanged. Both builds include the same [ymfm-fix optimisations](sound.md). The sound guide measures their contribution separately.

### Alternatives we tested

These were short experiments against a matched control for each prototype. The table at the top reports results for the retained implementation.

| Prototype | Observation | Decision |
| --- | --- | --- |
| Cache decoded IA-32 instructions and revalidate the bytes | One variant reached 1.57× on `pg-data`, 0.75× on `alu8`, 0.72× on `hma` and 0.89× on FreeDOS(98). Remapping and modified code also need validation. | Carry the position within a page and read live instruction bytes at every step. |
| Check every 80286 opcode for short loops | `alu` fell to 0.94×. A broader dispatch prototype reached just 0.74× on `alu8`. | Limit checks to four ordinary string handlers and compute addresses only where needed. |
| Enumerate all dirty cells individually | At 95% dirty the plane conversion test fell to 0.78×. | Process sparse masks individually and use NEON selection for denser masks. |
| Prepare a page loop even for ordinary IA-32 table entries | Against 0037, `x87` went from 162.85 ms to 191.86 ms. An x87-specific branch placement took `alu8` down to 0.95× its control. | Dispatch ordinary entries on arrival, reuse the register table for bytes and keep register-immediate `TEST` in the loop. |
| Specialise high memory stores on the 80286 and V30 | The 80286 `hma` test gained about 0–2% and some versions lost about 5% on `mixed`. | Focus on fetches and retain the original arithmetic table for `83h`. |

See the [patch list](../../Patches/NP2kai/README.md#パッチ一覧) and the notes at the start of each patch for the conditions.

### Handing frames to Metal in NP2A

The emulator may overwrite the source on the next frame. On unified memory with a compatible row pitch, NP2A copies the finished image once into a shared buffer and reads it as a texture. Frames held by readers or pending GPU work stay immutable. Each pool holds up to five frames of the current size. If the pool is busy or alignment fails, NP2A can still use the regular copy path. This change belongs to the NP2A frontend and is separate from the standalone NP2kai patch.

| Screen | Regular copy | Default path | Speed ratio |
| --- | ---: | ---: | ---: |
| 640 × 400 | 41.38 µs | 16.61 µs | 2.49× |
| 640 × 480 | 50.21 µs | 19.48 µs | 2.58× |
| 800 × 600 | 80.52 µs | 29.59 µs | 2.72× |
| 1024 × 768 | 135.75 µs | 48.67 µs | 2.79× |
| 633 × 401 | 44.06 µs | 43.83 µs | 1.01× |

[Individual trials](../metal-bench-m4-max.tsv) show CPU time per frame to publish an image and acquire it in the renderer, both paths in the same Release build. Each trial warms up 100 frames then measures 1,000. The table gives medians of seven trials with alternating order. A 633 × 401 frame misses this Mac’s 16-byte row alignment, exercising the copy path in both runs. These figures exclude GPU rendering, display waits and emulation.

### Time through draw completion

[Presenting to a Metal layer](../metal-draw-m4-max.tsv) took about 8.33 ms per frame at the median for both paths in all five cases, even with display sync disabled. Of 141 samples collected in one second, 135 showed [`nextDrawable()`](https://developer.apple.com/documentation/quartzcore/cametallayer/nextdrawable%28%29) waiting for the next render target. We waited for GPU completion every three frames. All 25,200 draws succeeded. The display timing obscures differences in rendering work.

We then [rendered offscreen](../metal-offscreen-m4-max.tsv) with the same shaders into a preallocated target at twice the width and height. We timed each frame from publication through GPU completion. The last column uses [`gpuStartTime`](https://developer.apple.com/documentation/metal/mtlcommandbuffer/gpustarttime) and [`gpuEndTime`](https://developer.apple.com/documentation/metal/mtlcommandbuffer/gpuendtime) from the completed command buffer.

| Input → output | Filter | Regular copy | Default path | Speed ratio | GPU time (copy → default) |
| --- | --- | ---: | ---: | ---: | ---: |
| 640 × 400 → 1280 × 800 | `nearest` | 336.04 µs | 274.84 µs | 1.223× | 73.50 → 69.21 µs |
| 640 × 400 → 1280 × 800 | `linear` | 335.24 µs | 276.81 µs | 1.211× | 73.03 → 69.42 µs |
| 640 × 400 → 1280 × 800 | `sharpBilinear` | 335.22 µs | 280.74 µs | 1.194× | 73.91 → 69.50 µs |
| 1024 × 768 → 2048 × 1536 | `sharpBilinear` | 545.34 µs | 380.95 µs | 1.432× | 139.36 → 129.89 µs |
| 633 × 401 → 1266 × 802 | `sharpBilinear` | 346.65 µs | 334.04 µs | 1.038× | 74.67 → 73.91 µs |

Both tests used 60 warm-up frames and averaged the next 300. The table shows medians across seven pairs with alternating order. These measurements exclude CPU readback and physical display latency. For 633 × 401 both paths use regular uploads, so we treat that difference as measurement variation.

On a second [offscreen run](../metal-offscreen-recheck-m4-max.tsv), `sharpBilinear` reached 1.229× at 640 × 400 and 1.453× at 1024 × 768. At 633 × 401 both paths used regular uploads and the order reversed at 0.980×. The [layer recheck](../metal-draw-recheck-m4-max.tsv) again took about 8.33 ms per frame under all conditions. All 100,800 draws across the two runs succeeded, including warm-up frames.

Set `NP2A_BENCH_LAYER=1` alongside `NP2A_BENCH_RENDERER=1` below to include the longer layer test.

```sh
NP2A_BENCH_RENDERER=1 swift test -c release --filter RendererBenchmarks
swift test --sanitize thread --filter RendererTests
```

## Reproducing the comparison

As of build 24, `mixed` brings SI back into a 32 KiB window every 260 stores.
The earlier disk wrote a word at FFFFh on pass 253. On a 286 this can trigger
interrupt 13 and leave only a sustained FM note. Feed the same updated disk to
both builds. The core check requires continued progress before saving and
after loading. The app check also requires fresh frames near the end.

On a Mac with the submodules checked out, run the following commands from the repository root. They require Xcode and Python 3.9 or later. The tests supply their own boot media and run without third-party operating systems or ROMs.

```sh
Scripts/test-core-clocks
Scripts/test-core-pcmp
Scripts/test-core-x87
Scripts/test-core-x87-ops
Scripts/benchmark-core --repeat 0 --stress 12800
Scripts/benchmark-core --baseline-through 47 --repeat 0 --stress 12800 --video-waits --rate 96000
Scripts/benchmark-core --core v30 --case mixed --case irq --repeat 3
Scripts/benchmark-core --repeat 5 --frames 1200 --stress 30000 --show-samples
Scripts/benchmark-core --case score --repeat 5 --frames 4800 --stress 0 --show-samples
Scripts/benchmark-core --baseline-through 37 --repeat 7 --frames 1200 --stress 30000 --show-samples
Scripts/benchmark-core --baseline-through 37 --case score --repeat 7 --frames 4800 --stress 0 --show-samples
Scripts/benchmark-core --asan --video-waits --multiplier 16 --rate 96000 --stress 15000
```

[The script](../../Scripts/benchmark-core) checks the patched sources and creates two Release builds in temporary directories. It regenerates the reference sources with only the patches named `-perf-` removed. Both builds include [the V30 fix in 0011](../../Patches/NP2kai/0011-i286-preserve-v30-on-reset.patch) and [the repeated single-step fix in 0025](../../Patches/NP2kai/0025-i286-single-step.patch). Each pair runs the same CPU. The installed app and user settings are left alone. See [exporting a standalone patch](../../Patches/NP2kai/README.md#上流に適用する--standalone-patch) to apply just the optimisations to an upstream NP2kai checkout.

- `--baseline-through 99` isolates 0106. Use `47` for the last four optimisations, `37` for the last fourteen or omit the option for all 28. To reproduce the ten-patch comparison in the earlier tables, use `--baseline-through 37` at the build 12 tag.
- `Scripts/test-core-clocks` checks audio, MIDI, serial timing and long waits with two base clocks, 25 multipliers and six audio rates. Synthetic disks check the timestamp immediately after reset and which I/O addresses can reset the CPU. `resume.S` reads the RF bit in protected-mode frames for faults, software interrupts and traps during and after REP. A second boot interrupts ordinary REP execution with the PIT.
- `sep.S` enters the kernel with SYSENTER from protected and virtual 8086 modes on Neko Processor II, then returns with SYSEXIT. It checks #GP for null selectors and #UD on a preset without SEP.
- `Scripts/test-core-pcmp` checks SSE4.2 string comparisons. Add `--rosetta` to run the x86_64 tests as well on a Mac with Rosetta.
- `Scripts/test-core-x87` checks zero normalization, arithmetic, comparisons, conversions and exception flags with ASan and UBSan at three precisions and in all four rounding modes. Use `--rosetta` to also test the x86_64 build with UBSan, without the Apple silicon square root estimate. Run the optional MPFR check separately.
- `Scripts/test-core-x87-ops` runs decoded guest instructions and checks extended constants, integer and BCD conversions, comparisons, partial remainders and environment saves. [Examples](../upstream-reports/22-x87-instructions.md)
- `--repeat 0` runs only the consistency checks. Manual CI combines this with `--stress 12800`. `--asan` builds both versions with AddressSanitizer and skips timing.
- Repeat `--core` and `--case` to select multiple targets or tests. `pc9821` runs IA-32, `pc9801` runs the 80286 and `v30` runs the V30. The `pm-` cases use protected mode, and `pg-` also enables paging. Use `--stress 0` to skip the randomised internal tests.
- `--show-samples` appends each pair of elapsed times in milliseconds in `before/after` order. The SDL3 comparison supports the same option.
- `--video-waits` changes VRAM waits and enables display synchronisation, raster palettes, scanlines and LCD mode.

## Identify the active CPU on screen

Create a bootable 2HD image from the [diagnostic boot sector](../../Tests/CoreBench/cpu-check.S). The command will leave an existing file intact.

```sh
Scripts/benchmark-core --write-cpu-check PC98-CPU-CHECK.hdm
```

1. Select the CPU in NP2A. Save any work, insert the image in FDD 1 and reset.
2. A V30 displays `8086 / V30` and `0002h`. The 80286 and the PC-9821 display `80286 or later` and `0000h`. The test uses the [difference in PUSH SP behaviour described in PC-9801 Bible](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=21). It groups CPUs with the same behaviour together.
3. Check that the forward copy, reverse copy and compare, overlapping copy and byte search tests all show `PASS`. Eject the disk and reset to exit. The diagnostic makes no disk writes.

The `--case cpu-check` test also boots this image and checks the CPU family and all four results. Earlier builds reported the 80286 result even with V30 selected. See the [reset fix](../upstream-reports/7-i286-v30-reset.md) for details.

## Check video RAM and the GRCG on screen

The [video diagnostic](../../Tests/CoreBench/video-check.inc) requires 16 colours, two graphics pages and a GRCG.

```sh
Scripts/benchmark-core --write-video-check PC98-VIDEO-CHECK.hdm
Scripts/benchmark-core --case video-check --repeat 0 --stress 0
```

The first command creates a disk. Boot it as described for the CPU diagnostic. Expect four `PASS` results for independent VRAM pages, tile writes, masked read-modify-write and plane write protection. Disabling the GRCG causes the last three checks to fail. The diagnostic writes to VRAM and leaves the disk unchanged.

The second command runs the same checks automatically. The upstream test script also accepts `--case video-check`. This additional test is outside the default 153 cases and the timing tables. It has yet to be tested on a physical PC-98.

## What the tests compare

Each [boot sector](../../Tests/CoreBench/boot.S) runs from a read-only 2HD floppy image. Including the CPU diagnostic, the full suite checks 153 cases across three CPUs and times 103 of them. With the default CPU multiplier of 8, the script compares 560 frames from power-on.

1. Each frame is checked for emulated time, CPU state including remaining cycles, conventional RAM, text and graphics VRAM, dirty flags, display dimensions and pixels, PCM content and sample count. Larger regions use CRC32. The comparison masks an undefined reserved field in the IA-32 segment descriptors. Extended RAM is included in the final check.
2. Additional checks cover guest progress, the active CPU, audible FM output, timer interrupts during REP and the precise state at segment and page faults. The workloads also exercise instruction pointer wraparound, the stack, self-modifying code, page remapping, aliases, EGC and GRCG. Protected-mode reads, writes, scans and comparisons at privilege level 3 test fault addresses, flags and restart positions.
3. In `mixed`, `pg-copy` and selected x87 workloads including precision control and page faults (`SAVE_CASES` in the [script](../../Scripts/benchmark-core)), both builds load each other's states and their own. The script compares 48 frames after resumption. Save files contain host pointers and padding, so the test compares execution results.
4. [Test-only code](../../Tests/CoreBench/inspect.c) varies direction, overlap, scan and comparison stop positions, banks, waits, drawing ranges and colours with a fixed seed. A single-instruction probe varies all 256 ModR/M bytes (displacements for branches) across 44 opcodes on each CPU. On IA-32 it also tests with and without the operand-size override. The 80286 and V30 tests also fetch instructions in high memory as A20 changes, across 32 KiB boundaries and with IP wrapping from FFFFh to 0000h. Use at least `--stress 12800` to cover every combination. With `--stress 30000`, 19 groups for IA-32, 11 for the 80286 and nine for the V30 provide 1,170,000 comparisons. Build 13 adds fresh-machine checks for EGC latches and pixels, and REP transfers across adjacent, aliased and disjoint pages. Only the temporary builds include the probe.
5. The `hma` disk relocates code into the high memory area above 1 MiB and runs it across a 32 KiB boundary. Internal tests also vary A20, ITF ROM banks, NEC and Epson memory maps and Cirrus windows while checking instruction fetch and data access near boundaries.
6. The `vram32` disk writes and reads back dwords on both drawing pages of the PC-9821. A stride of 77 bytes varies the alignment and exercises accesses across 32 KiB plane boundaries.
7. `pg-code` places the second byte of `ADD`, `IN` and `TEST` on an absent page. It checks the faulting IP, address and unchanged register, maps a different physical page and verifies that ADD runs exactly once. The `pg-user-*` tests deny a read of port A0h at CPL 3, check the unchanged AL and saved instruction pointer on #GP, then grant access and retry the same instruction. `step-popf` and `step-iret` repeatedly arm the trap flag through POPF and IRET. `step` single-steps an ADD and checks the saved instruction pointer, result and flags. In `ip-wrap` and `pm-cs`, the opcode and operand straddle the 16-bit IP boundary and the code segment limit respectively. A `LOOP` target beyond the limit must raise a fault without changing the counter.
8. The audio test alternates resets, recording and writes around the output block and capacity boundaries. It checks every stereo sample against an independent queue, verifies the length of the recorded WAV files and compares their CRC32 values between builds.
9. For instruction sequences, the probe runs from the same state one instruction at a time and compares that result with normal execution at the end of a slice. It varies GDC state, event timing, I/O handler replacement, self-modification, SIB addressing, stack operations and branch faults. It also checks 16-bit addresses on the 80286 and V30 against an independent calculation. When the probe sets up CS directly with `USE_CPU_EIPMASK`, it also updates the instruction pointer mask stored outside the CPU state.
10. `scatter` changes scattered cells, `stripes` changes spaced runs on each line, `overlay` combines text and graphics, and `pg-retrace` polls for retrace with paging enabled. The separate `--case score` plays the [listening test](../../Tests/CoreBench/sound-check.S) with retrace waits and changes of pitch and instrument.

After each workload passes, new processes boot and warm up before timing begins. Pairs alternate execution order, and each build's median wall time is reported. Timings cover running frames, getting the framebuffer and draining PCM. They exclude CRC calculations, Metal presentation and real-time pacing. Short workloads run for more frames. Timed runs must also agree on emulated time, sample count and guest progress.

Patch 0025 addresses [an early INT 1 on repeated single steps](../upstream-reports/9-i286-single-step.md) on the 80286 and V30. It is included in the NP2A app and on both sides of the NP2A comparison. The standard upstream timing run excludes it.

## Comparison with hardware recordings

**Both builds produced identical results and cycle charges for all 697,240 instructions tested.** The 524 differences from the recordings occurred in both builds. These CPU recordings do not test software on a physical PC-98 or measure bus timing.

| Source | Core | Executed | Matched recording | Differences in both builds |
| --- | --- | ---: | ---: | ---: |
| [Harris N80C286-12](https://github.com/SingleStepTests/80286/tree/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642) | 80286 | 113,743 | 113,743 | 0 |
| [NEC V30 μPD70116C-8](https://github.com/wickerwaka/nuV30/tree/5375b6a089eadd2562180d7b062d719948d747f2/tests/v30/v0.1) | V30 | 17,349 | 17,349 | 0 |
| [Intel 386EX](https://github.com/SingleStepTests/80386/tree/96d4dca7dca4111928391204e0bec7b15ebae757) | IA-32 | 305,268 | 304,746 | 522 |
| [NEC V20 μPD70108](https://github.com/SingleStepTests/v20/tree/ac81c1125c0450da88b5bb420f015584afee58c9) | V30, shared instructions | 260,880 | 260,878 | 2 |

For 0046 and 0047 we added 36 files covering `F6/F7` register and memory `TEST` on the 386EX and `83h` on the 80286, V30 and V20. All 65,599 eligible cases agreed between builds. At the time, eight 80286 prefix cases and 26 386EX SIB cases in this addition differed from hardware in both builds. Only the 26 SIB differences remain in this subset.

- [0151](../upstream-reports/15-i286-lock-prefix.md) resolved all 17 previous 80286 differences by retaining the segment override or repeat prefix across `LOCK` in the same instruction. V30 behaviour is unchanged.
- All 522 differences on the 386EX use a SIB byte with no index register and a scale other than one. The [suite notes](https://github.com/SingleStepTests/80386#undefined-behavior) describe these encodings as undefined and report that the 386EX scales the base register. All 573 such cases remain in the comparison.
- The two V20 differences involve descending `REP MOVSW` with a source word spanning offset `ffffh`. The V20 results alone do not establish how a V30 behaves. The V30 dataset lacks `PUSH SP`, so we checked the CPU discriminator separately with the boot disk and the V20 and 80286 recordings.

The [per-opcode report](../core-vectors.tsv) includes exclusions from the 1,626,500 records in 577 files. We exclude exceptions, accesses outside 640 KiB of conventional RAM, prefixes beyond the upstream decoder limit and NEC REPC/REPNC on the V20. We compare eight general registers, IP, defined arithmetic flags, DF and the entire 640 KiB RAM image reconstructed from the initial values and recorded writes. Cycle counts are compared between builds only.

For 9,663 executions of `IN AL, imm8` the test also requires exactly one read from the specified port. The 80286, 386EX and V20 rigs return FFh. The V30 rig supplies a word in [`iord`](https://github.com/wickerwaka/nuV30/blob/5375b6a089eadd2562180d7b062d719948d747f2/tests/v30/v0.1/README.md). The harness selects the low byte for even ports and the high byte for odd ports.

The first run downloads about 416 MiB from pinned revisions and verifies a digest covering filenames and compressed data. Omit `--download` for offline runs. Differences between builds fail the test. Adding `--strict` also fails on the inherited discrepancies above.

```sh
Scripts/test-core-vectors --data out/cpu-vectors --download --report out/core-vectors.tsv
Scripts/test-core-vectors --data out/cpu-vectors --cpu v30 --strict
```

The separate [80286 FLAGS check](../upstream-reports/17-i286-visible-flags.md) exercises five instructions outside the totals above.
The PC-98 memory map admits 9,711 records. With `--ram-bus` the temporary cores map RAM through 10FFFFh
to replay all 25,000. Compare the 16 visible FLAGS bits, general and segment registers, IP and memory.

```sh
Scripts/test-core-vectors --data out/cpu-vectors --download --i286-flags --strict
Scripts/test-core-vectors --data out/cpu-vectors --i286-flags --ram-bus --strict
```

The [native V30 PSW check](../upstream-reports/18-v30-visible-flags.md) adds INT 3, INT, INTO, external interrupts and NMI to those five instructions.
The PC-98 map admits 1,896 records. A test-only 1 MiB RAM map admits all 4,400.
For external interrupts and NMI, replay the one to three NOPs consumed from the instruction queue and check registers and stack on entry. The test omits pin timing.

```sh
Scripts/test-core-vectors --data out/cpu-vectors --download --v30-flags --strict
Scripts/test-core-vectors --data out/cpu-vectors --v30-flags --ram-bus --strict
```

The [word-pair checks](../upstream-reports/19-i286-word-pairs.md) compare signed limits,
addresses at the end of a segment and exception frames. The PC-98 map admits 3,781
80286 and 27 V30 cases. The test RAM map admits all 15,000 and 80 respectively.

```sh
Scripts/test-core-vectors --data out/cpu-vectors --download --i286-pairs --ram-bus --strict
Scripts/test-core-vectors --data out/cpu-vectors --download --v30-pairs --ram-bus --strict
```

The [word and fault checks](../upstream-reports/20-i286-segment-end.md) compare partial
string operations, saved flags, restart addresses and adjacent bytes. Test RAM
covers 244,998 80286 and 6,500 V30 records. The regular map covers 89,536 and
2,570 respectively. The `revoked` column counts two withdrawn 80286 records.

```sh
for suite in i286-strings i286-words i286-modrm v30-words
do
    Scripts/test-core-vectors --data out/cpu-vectors --download --strict "--$suite" --ram-bus
    Scripts/test-core-vectors --data out/cpu-vectors --strict "--$suite"
done
```

The [arithmetic suites](../upstream-reports/21-i286-multiply-divide.md) compare quotient
limits, original dividends, saved IP and every flag in the exception frame.
Undefined bits refer to the particular recorded chips. Test RAM covers 100,000
80286 and 9,000 V30 cases. The conventional map covers 37,397 and 4,094.

```sh
Scripts/test-core-vectors --data out/cpu-vectors --download --strict --i286-arithmetic --ram-bus
Scripts/test-core-vectors --data out/cpu-vectors --download --strict --v30-arithmetic --ram-bus
```

The [shift and rotate suites](../upstream-reports/31-i286-shifts.md) cover immediate,
CL and fixed one-bit forms. Test RAM covers 240,000 records for the 286
and 24,000 for the V30. The regular map covers 91,526 and 10,649.
Undefined flags are compared to the recorded chips.

```sh
for suite in i286-shifts v30-shifts
do
    Scripts/test-core-vectors --data out/cpu-vectors --download --strict "--$suite" --ram-bus
    Scripts/test-core-vectors --data out/cpu-vectors --strict "--$suite"
done
```

## Testing with operating systems

These optional tests use `fd98_2hd.img` from the [FreeDOS(98) 2HD archive](https://bauxite.sakura.ne.jp/software/dos/freedos.htm) `fd98_2hd144_20220123.zip` and `fd1232-pc98.img` from [ELKS 0.9.2](https://github.com/ghaerr/elks/releases/tag/v0.9.2). The [ELKS PC-98 guide](https://tyama501.github.io/elks98doc/) describes the supported machines and disk formats. Neither image is included in the repository.

```sh
Scripts/benchmark-core --freedos /path/to/fd98_2hd.img --elks /path/to/fd1232-pc98.img --repeat 5 --show-samples
Scripts/benchmark-core --baseline-through 37 --freedos /path/to/fd98_2hd.img --elks /path/to/fd1232-pc98.img --repeat 7 --show-samples
```

You can also specify just one image. The script checks its size and SHA-256 and mounts a temporary copy read-only. Use the default multiplier of 8. These runs are separate from the synthetic tests and compare and time 2,200 frames from power-on. The FreeDOS(98) test types `ver`, `dir`, `mem` and `echo np2a ready`, then checks the memory summary and final response in text VRAM. The ELKS test checks the version and login prompt.

To verify disk writes, extract `FD98_HD_250M.hdi` from `fd98_hd_250m_20220123.zip` on the same FreeDOS(98) page.

```sh
Scripts/benchmark-core --freedos-hdi /path/to/FD98_HD_250M.hdi
```

Each run boots a fresh temporary copy, first on the internal drive (IDE on PC-9821 or SASI on PC-9801), then on SCSI #0. The test copies `command.com` to `np2a.tmp` during 2,100 frames, checks the name and size, and compares SHA-256 over the entire modified disk. It skips timing and only reads the original file.

## Test the patch on upstream NP2kai

Measurements in this section use the upstream audio engine. [Checks with ymfm-fix](sound.md) keep the change of synthesizer separate from the core optimisations.

On an Apple silicon Mac, the [standalone test](../../Scripts/test-core-patch) extracts two copies of the pinned upstream sources. It applies the exported performance patch to one copy. This requires Xcode, Git, make and Python 3.9 or later.

```sh
Scripts/test-core-patch --case mixed --case hma --case score
Scripts/test-core-patch
Scripts/test-core-patch --sdl3
Scripts/test-core-patch --sdl3 --repeat 5 --show-samples
Scripts/test-core-patch --ubsan
```

`--case score` runs a changing FM and SSG phrase paced by vertical retrace. In addition to checking agreement, the harness verifies that note positions stay within 1–64 and advance during the last 200 frames. This adds three machine cases for SDL3 or two pixel formats for Libretro to the configurations listed below.

By default the script builds both upstream Libretro cores (IA-32). At `5939e0c` this requires C++17 and two extra sources, `ymzadpcmc.c` and `ymzadpcmg.c`. Both builds use the same make arguments and supplemental makefile in a temporary directory. The upstream sources and Makefile stay intact.

The [test frontend](../../Tests/CoreBench/libretro.c) boots 76 images in both RGB565 (Cirrus off) and XRGB8888 (Cirrus on). For each configuration it compares 1,150 frames before and after applying the patch. Checks cover display dimensions, pixels, audio content and sample count, guest progress and the RAM regions used by the tests. Pixels, audio and RAM are compared with CRC32.

`--sdl3` requires CMake 3.19 or later, Ninja, SDL3 and SDL3_ttf. The tests used SDL 3.4.22 and SDL3_ttf 3.2.2. If CMake cannot find a dependency, set `CMAKE_PREFIX_PATH` to its installation prefix. It builds the upstream `sdlnp2kai` and `sdlnp21kai` executables with a [frame recorder](../../Tests/CoreBench/sdl.c) and uses SDL's dummy audio and video drivers. After the PC-9821 and 80286 comparisons, the script applies 0011 to both copies and runs the V30 tests. Each comparison covers the CPU type, remaining clock cycles, test RAM, text and graphics VRAM, rendered dimensions, pixel format and pixel CRC32 for 1,150 frames.

With `--sdl3 --repeat 5`, timing runs in separate processes after the per-frame comparison. Each process warms up for 1,150 frames and times 1,200 calls to `pccore_exec` with drawing requested on every frame. Builds alternate order across pairs. The reported times are medians of the sums of those calls. Timed runs also compare final CPU type, remaining cycles, guest progress and memory.

Selected results from [91 SDL3 timings on the M4 Max](../core-bench-sdl3-m4-max.tsv). On the 80286 and PC-9821 we compared the pinned upstream revision with the same sources plus the performance patch. Both V30 builds also include 0011.

| Workload | PC-9821 | PC-9801 80286 | PC-9801 V30 |
| --- | ---: | ---: | ---: |
| Arithmetic, RAM, VRAM and FM (`mixed`) | 1.390× | 1.450× | 1.431× |
| Integer arithmetic and branches (`alu`) | 1.758× | 1.981× | 1.983× |
| 8-bit arithmetic and branches (`alu8`) | 2.411× | 2.410× | 2.380× |
| RAM reads and writes (`data`) | 1.453× | 1.442× | 1.552× |
| High memory code and data (`hma`) | 1.755× | 1.114× | 1.103× |
| Stack access (`stack`) | 3.775× | 1.500× | 1.490× |
| x87 arithmetic (`x87`) | 1.189× | — | — |
| Paged data (`pg-data`) | 1.666× | — | — |
| 32-bit VRAM reads and writes (`vram32`) | 1.308× | — | — |
| Repeated partial updates (`sparse`) | 1.314× | 1.270× | 1.275× |
| Scattered cells (`scatter`) | 1.485× | 1.477× | 1.470× |
| Spaced runs of cells (`stripes`) | 1.457× | 1.481× | 1.455× |
| Text over graphics (`overlay`) | 1.814× | 1.746× | 1.748× |
| Vertical retrace polling (`retrace`) | 12.502× | 1.627× | 1.647× |
| Paged retrace polling (`pg-retrace`) | 634.100× | — | — |
| Text updates (`text`) | 2.596× | 2.278× | 2.294× |
| Full planar updates (`full`) | 2.618× | 2.444× | 2.441× |
| GRCG tiles (`tiles`) | 2.246× | 2.133× | 2.139× |
| RAM fill and copy (`copy`) | 105.906× | 82.602× | 82.605× |
| Overlapping copy (`overlap`) | 120.631× | 69.910× | 69.161× |
| Scan and compare (`strings`) | 43.851× | 35.183× | 35.563× |
| Paged copy (`pg-copy`) | 61.905× | — | — |
| Paged scan (`pg-scan`) | 100.670× | — | — |
| Interrupt wait (`idle`) | 5.513× | 0.912× | 0.832× |
| Interrupt wait with FM (`fm`) | 5.518× | 0.879× | 0.875× |

The table retains the original five pairs. For [nine additional pairs](../core-bench-sdl3-check-m4-max.tsv), we included every workload below 1× or with a coefficient of variation over 4% on either side, plus `mixed`, `vram32`, `fm` and `idle`. Rechecks covered all applicable CPUs, also at 1,200 frames.

4 of 91 cases took longer initially. Of 17 cases rechecked, 4 took longer both times.

The table includes every case slower initially and below 0.98× on recheck, plus the lowest recheck. The time difference covers all frames in that run.

| CPU | Workload | Initial | Recheck | Frames in recheck | Extra time |
| --- | --- | ---: | ---: | ---: | ---: |
| V30 | `idle` | 0.832× | 0.881× | 1,200 | 42.37 µs |
| V30 | `fm` | 0.875× | 0.889× | 1,200 | 31.58 µs |
| 80286 | `fm` | 0.879× | 0.899× | 1,200 | 29.24 µs |
| 80286 | `idle` | 0.912× | 0.924× | 1,200 | 26.79 µs |

The `idle` and `fm` cases on SDL3 time only `pccore_exec`, including interrupt waits. NP2A includes framebuffer and PCM retrieval. Audio engines, timing boundaries and presentation differ, so these data cannot rank the two applications against each other.

`--ubsan` runs the SDL3 tests with UndefinedBehaviorSanitizer on the sources changed by the performance patch. It also instruments the original `fpemul_softfloat3.cpp` to keep the compilation of trigonometric functions comparable. It stops on the first diagnostic. This checks for regressions in the [VRAM read and display alignment issues](../upstream-reports/8-vram-access.md) observed in the original build.

## Verified configurations

### Build 14 (through patch 0106)

On an M4 Max, the builds with and without optimisations agreed on all 153 cases across PC-9821, 80286 and V30. Internal comparisons also matched for 499,200 cases at 44.1 kHz and 249,600 cases with AddressSanitizer, multiplier 16, 96 kHz and display sync. The [hardware comparison](../core-vectors.tsv) matched build 13. We checked x87 precision separately [against SoftFloat3 and MPFR](x87.md).

On upstream NP2kai, the exported performance patch matched the reference in 152 Libretro cases, 150 SDL3 cases including the single-step fix and 144 SDL3 cases with UBSan. The [Windows 2000 setup test](testing.md#check-windows-2000-setup-for-pc-9800) used the NP2A core and stopped at the licence prompt.

### Through build 12

The following results cover the 137 cases used through build 12 on the same M4 Max. Only the performance patches differ within each pair.

| Configuration | Scope |
| --- | --- |
| NP2A at 44,100 Hz | 137 synthetic and 12 OS and disk I/O cases, plus 1,110,000 internal comparisons |
| AddressSanitizer, multiplier 16, 96,000 Hz, display sync | 137 cases and 555,000 internal comparisons |
| UndefinedBehaviorSanitizer on the optimised sources | 137 cases and 555,000 internal comparisons |
| Display sync at multiplier 2 and 11,025 Hz, and multiplier 20 and 96,000 Hz | 137 cases each |
| MIDI, fmgen and SB16 disabled, 22,050 Hz, display sync | 137 cases and 473,600 internal comparisons |
| x86_64 builds under Rosetta | 137 cases and 473,600 internal comparisons. No Intel hardware timing |
| Multiplier 1 at 11,025 Hz and 100 at 48,000 Hz | 56 selected cases each, including interrupts, boundaries and transfers |
| arm64 with NEON paths disabled at 88,200 Hz | 137 cases and 473,600 internal comparisons |
| Legacy memory access and upstream bulk REP configurations | Each ran 137 cases and 473,600 internal comparisons |
| Alternate IA-32 dispatch options and the 16-bit core without `VAEG_FIX` | 65 and 72 cases respectively, with 473,600 internal comparisons in total |
| Upstream SDL3 and Libretro | 131 standard SDL3 checks, 140 with 0025, playback and UBSan. 128 Libretro checks including playback |
| Upstream with the [sound patch](sound.md) | 140 SDL3 and 130 Libretro cases per engine, including playback |

The standard Debug and Release builds and the optional fmgen Debug build each passed 264 Swift tests. Normal runs skipped the external SoundFont download and the opt-in renderer benchmark. We ran the benchmark separately. The build without MIDI, fmgen and SB16 passed 219 tests and skipped 46. All five renderer tests passed under Thread Sanitizer.

The signed standard build `0.86.104.260905.11` and the fmgen build `0.86.104.260905.11f` each ran 660 frames in each machine mode with generated disks and a windowless Metal layer. Each build shared all 45 screen updates on the PC-9821 and all 27 on the PC-9801 with no dropped frames. The iOS checks cover the NP2Kit build and its symbols.

### Real-time runs at 96 kHz

[Measurements from the standard build 0.86.104.260905.11](../np2a-96khz-m4-max.tsv) cover 1,800 frames per generated boot disk in the signed app. The main screen’s 120 Hz display link drove a windowless Metal layer at 1,920 × 1,200 using `sharpBilinear`. We measured sound before muting it. `mixed` runs arithmetic, video updates and FM. `overlay` composites text and graphics. `score` plays FM and SSG while polling vertical retrace.

| Machine | Workload | Speed | Acquired / published | Failed draw requests | Audio underruns | Discarded audio frames |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| PC-9821 | `mixed` | 100.02% | 1,595 / 1,595 | 0 | 0 | 0 |
| PC-9801 | `mixed` | 100.03% | 1,617 / 1,618 | 0 | 0 | 0 |
| PC-9821 | `overlay` | 99.98% | 1,067 / 1,067 | 0 | 0 | 0 |
| PC-9821 | `score` | 100.06% | 233 / 233 | 0 | 0 | 0 |

100% means real time at the configured clock. The app publishes new images only on screen changes. Every acquired image used a shared buffer. These runs do not measure display latency or compare perceived sound with a physical PC-98.

### Process CPU time during real-time playback

We repeated the four scenarios on the standard build in [five alternating pairs](../np2a-app-cpu-m4-max.tsv) each. The reference uses the same sources through optimisation 0037 and ordinary texture uploads. The current build uses patches through 0047 and shared textures. Both use ymfm-fix. We timed 1,800 frames starting at guest boot on the same disk.

| Machine | Workload | Through 0037, copy | Through 0047, shared | CPU time change |
| --- | --- | ---: | ---: | ---: |
| PC-9821 | `mixed` | 3.002 s | 2.772 s | -7.7% |
| PC-9801 | `mixed` | 2.518 s | 2.357 s | -6.4% |
| PC-9821 | `overlay` | 1.266 s | 0.863 s | -31.8% |
| PC-9821 | `score` | 1.117 s | 0.650 s | -41.8% |

The change above compares medians. The smallest and largest changes below compare individual pairs.

| Machine | Workload | Pairs taking less CPU time | Minimum change | Maximum change |
| --- | --- | ---: | ---: | ---: |
| PC-9821 | `mixed` | 4/5 | -14.8% | +0.5% |
| PC-9801 | `mixed` | 3/5 | -23.7% | +5.1% |
| PC-9821 | `overlay` | 5/5 | -37.6% | -19.3% |
| PC-9821 | `score` | 5/5 | -42.4% | -28.5% |

Totals for each set of 20 runs appear below. Skipped updates count images replaced before the renderer acquired them. An image still pending at shutdown can leave a gap between published and acquired counts without incrementing that counter.

| Version | Acquired | Published | Skipped | Failed draws | Underruns | Discarded audio frames | Pacer resyncs |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0037 | 22,560 | 22,565 | 1 | 0 | 0 | 0 | 0 |
| 0047 | 22,560 | 22,565 | 3 | 0 | 0 | 0 | 0 |

`CLOCK_PROCESS_CPUTIME_ID` measures total CPU time for emulation, rendering, audio and the other threads in the process. Values are medians of five runs. A negative change means fewer CPU seconds. This includes guest boot and excludes app setup, pauses and GPU execution. We did not measure power consumption.

```sh
Scripts/build-mac --test
Scripts/benchmark-app --baseline-through 37 --repeat 5 > app-times.tsv
```

## Compatibility limits

Batching accounts for the next scheduled event, memory boundaries, transfer direction and device behaviour. The original paths handle cases that need individual side effects or faults. On arm64, NEON expands bitplanes and converts palette indices. The changes do not skip guest instructions or display frames.

These comparisons detect differences from the reference NP2kai build in the tested scenarios. They cannot establish equivalence with physical machines or cover every program and peripheral. The V30 selection fix deliberately changes previous behaviour. See [Modes and settings](settings.md) for older save states.
