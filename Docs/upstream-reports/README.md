# NP2kai向け報告の草稿 · Draft upstream reports

[ドキュメント一覧 / Documentation](../README.md) · [パッチ一覧 / Local patches](../../Patches/NP2kai/README.md) · [個別の適用順 / Application order](../../Patches/NP2kai/review.md)

上流への報告用にまとめた英語の技術メモです。番号は草稿の整理用です。パッチの適用状況は各パッチの`Upstream-Status`を参照してください。

These are working notes for upstream. Draft numbers are independent of patch numbers. Check each patch’s `Upstream-Status` for its reporting status.

| Draft | Topic | Related NP2A patch |
| --- | --- | --- |
| [1](1-opna-reset-fmgen-leak.md) | fmgen chip lifetime across OPNA resets | [0001](../../Patches/NP2kai/0001-opna-reset-fmgen-leak.patch) |
| [2](2-opl3-bind-two-generators.md) | Two generators playing the same OPL3 notes | [0002](../../Patches/NP2kai/0002-opl3-bind-one-generator-with-mame.patch) |
| [3](3-guest-reachable-exit.md) | Core exit handling | Handled in the port |
| [4](4-oplgen-read-past-oplcfg.md) | OPL envelope decay | [0005](../../Patches/NP2kai/0005-oplgen-decay-end.patch) |
| [5](5-stream-table-full.md) | Sound stream capacity | [0003](../../Patches/NP2kai/0003-sound-room-for-32-streams.patch) |
| [6](6-ymfm-opl3-key-request.md) | Held notes when loading into a new machine | [0010 (retired)](../../Patches/NP2kai/retired/0010-ymfm-opl3-key-request.patch), [current adapter](../../Sources/NP2Core/ymfm/np2_opl.cpp) |
| [7](7-i286-v30-reset.md) | V30 selection lost during i286 reset | [0011](../../Patches/NP2kai/0011-i286-preserve-v30-on-reset.patch) |
| [8](8-vram-access.md) | Planar VRAM dword reads and alignment of display buffers | [0016](../../Patches/NP2kai/0016-perf-planar.patch), [0019](../../Patches/NP2kai/0019-perf-extended-video.patch), [0023](../../Patches/NP2kai/0023-perf-vram-dword.patch) |
| [9](9-i286-single-step.md) | Early INT 1 after rearming single-step mode | [0025](../../Patches/NP2kai/0025-i286-single-step.patch) |
| [10](10-gpib-reset.md) | GP-IB ROM handles left open on reset | [0146](../../Patches/NP2kai/0146-gpib-reset-open.patch) |
| [11](11-select-roms.md) | Select external ROMs per device while sharing a directory | [0147](../../Patches/NP2kai/0147-optional-external-roms.patch) |
| [12](12-font-transfer.md) | Compare generated glyphs in memory with the original file loader | [0148](../../Patches/NP2kai/0148-memory-font.patch) |
| [13](13-short-rom-reads.md) | Preserve existing memory when a fixed-size ROM read stops early | [0149](../../Patches/NP2kai/0149-rom-complete-read.patch) |
| [14](14-pci-rom-window.md) | A read-only PCI ROM window on PC-9821, with checks for the neighbouring memory | [0150](../../Patches/NP2kai/0150-pci-rom-window.patch) |
| [15](15-i286-lock-prefix.md) | 80286 segment overrides and REP are lost before LOCK | [0151](../../Patches/NP2kai/0151-i286-lock-prefix.patch) |
| [16](16-i286-trap-boundaries.md) | 80286 trap delivery around SS loads, HLT and clearing TF | [0153](../../Patches/NP2kai/0153-i286-trap-boundaries.patch) |
| [17](17-i286-visible-flags.md) | 80286 real-mode FLAGS on register reads, stack operations and interrupt entry | [0154](../../Patches/NP2kai/0154-i286-visible-flags.patch) |
| [18](18-v30-visible-flags.md) | Native V30 PSW on AH readback and on software, maskable and non-maskable interrupt entry | [0155](../../Patches/NP2kai/0155-v30-visible-flags.patch) |
| [19](19-i286-word-pairs.md) | Signed bounds, far loads and the different return addresses for a V30 range trap and an 80286 fault | [0156](../../Patches/NP2kai/0156-i286-word-pairs.patch) |
| [20](20-i286-segment-end.md) | Real-mode word limits, partial REP faults, ModR/M checks and V30 POP | [0166](../../Patches/NP2kai/0166-i286-string-limits.patch)–[0171](../../Patches/NP2kai/0171-v30-pop-memory.patch) |
| [21](21-i286-multiply-divide.md) | Native V30 and real-mode 286 multiply, divide frames and ASCII adjustment | [0172](../../Patches/NP2kai/0172-i286-group3-word-limits.patch)–[0177](../../Patches/NP2kai/0177-v30-arithmetic-flags.patch) |
| [22](22-x87-instructions.md) | Extended constants, signed integer and BCD conversion, tag words, comparisons, partial remainders, scaling and stores | [0179](../../Patches/NP2kai/0179-ia32-x87-constant-loads.patch)–[0188](../../Patches/NP2kai/0188-ia32-x87-store-rounding.patch) |
| [23](23-bios-memory.md) | IA-32 CPU masks, BIOS page history and text VRAM transfers | [0189](../../Patches/NP2kai/0189-ia32-unsigned-cpu-masks.patch)–[0191](../../Patches/NP2kai/0191-ia32-bios-text-writes.patch) |
| [24](24-gdc-figures.md) | GDC command defaults, partial lines, rotating masks, the address after drawing and graphics charger controls | [0193](../../Patches/NP2kai/0193-gdc-figure-defaults.patch)–[0196](../../Patches/NP2kai/0196-egc-mode-gate.patch) |
| [25](25-gdc-areas.md) | GDC rectangle pitch, circle radius, character replacement and plain VRAM drawing paths | [0197](../../Patches/NP2kai/0197-gdc-rectangle-path.patch)–[0201](../../Patches/NP2kai/0201-gdc-figure-bits.patch) |
| [26](26-fixed-disk.md) | Fixed-disk VERIFY, retry policy, CHS, SCSI SENSE and image end checks | [0202](../../Patches/NP2kai/0202-bios-disk-verify.patch)–[0207](../../Patches/NP2kai/0207-disk-image-geometry.patch) |
| [27](27-gdc-reset-pitch.md) | GDC RESET, SYNC pitch, 16-entry FIFO, 72020 PH and text refresh | [0208](../../Patches/NP2kai/0208-gdc-reset-parameters.patch)–[0212](../../Patches/NP2kai/0212-gdc-master-pitch-redraw.patch), [0226](../../Patches/NP2kai/0226-gdc-sync-pitch.patch) |
| [28](28-text-cursor.md) | Cursor shape changes and underline colours in double-width text | [0213](../../Patches/NP2kai/0213-text-wide-underline.patch) · [0214](../../Patches/NP2kai/0214-text-cursor-shape.patch) |
| [29](29-floppy-bios.md) | Floppy padding, final ID, end of cylinder, drive masks and repeated READ ID | [0215](../../Patches/NP2kai/0215-bios-floppy-padding.patch)–[0219](../../Patches/NP2kai/0219-bios-floppy-request-eot.patch) |
| [30](30-attribute-scanout.md) | Graphics splits, text mode switches and attribute colours on both pages | [0220](../../Patches/NP2kai/0220-gdc-attribute-splits.patch)–[0223](../../Patches/NP2kai/0223-gdc-text-output-mix.patch) |
| [31](31-i286-shifts.md) | 286 and V30 counts, shift and rotate results, flags and timing | [0224](../../Patches/NP2kai/0224-i286-shift-results.patch) · [0225](../../Patches/NP2kai/0225-i286-shift-cycles.patch) |
| [32](32-gdc-irq-edge.md) | VSYNC status edges, per-board IRQ2 timing and rearming | [0163](../../Patches/NP2kai/0163-gdc-vsync-pulse.patch) · [0227](../../Patches/NP2kai/0227-gdc-vsync-irq-edge.patch) |
| [33](33-gdc-restore-clock.md) | Horizontal blank after a state load with a pending SYNC change | [0164](../../Patches/NP2kai/0164-gdc-blanking-clock.patch) · [0228](../../Patches/NP2kai/0228-gdc-restore-clock.patch) |
| [34](34-gdc-raster-edge.md) | Reading both GDC status ports at a pending frame event | [0163](../../Patches/NP2kai/0163-gdc-vsync-pulse.patch) · [0164](../../Patches/NP2kai/0164-gdc-blanking-clock.patch) · [0229](../../Patches/NP2kai/0229-gdc-raster-edge.patch) |
