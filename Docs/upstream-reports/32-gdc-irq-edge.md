# Selecting the VSYNC edge for IRQ2

[0163](../../Patches/NP2kai/0163-gdc-vsync-pulse.patch) separates the
vertical sync pulse from the surrounding blanking intervals.
[0227](../../Patches/NP2kai/0227-gdc-vsync-irq-edge.patch) adds a choice
of edge for an armed interrupt. Apply them in that order on NP2kai.
The [NP21/W rev108 beta 8 source](https://simk98.github.io/np21w/download.html)
already selects the edge at build time. See `GDC_VSYNC_IRQ_ON_FALL`,
`screenvsyncrise` and `screenvsyncfall` in `pccore.c`. To offer a live
setting there, replace the two build-time tests with one decision stored
at the start of the pulse. Keep a single path that requests IRQ2.

## Hardware evidence

The [NP21/W survey, table 1](https://simk98.github.io/np21w/docs/vsync.html)
compares the master GDC's status bit 5 with the request register of the
master PIC. Here “start” means the status bit becomes one. The counts
are loop indices, not times at the display connector.

| Machine | Start | End | IRQ2 requested |
| --- | ---: | ---: | ---: |
| BX2 | 4,963 | 5,045 | 4,963 |
| Xa10/K at 24 kHz | 7,725 | 7,868 | 7,725 |
| Xa10/C | 8,544 | 8,702 | 8,702 |
| Xe10/4 | 11,030 | 11,224 | 11,225 |

This does not establish a rule based on the CPU or the GDC model.
The choice is independent of the controller and display capture settings.
The common leading edge stays the default. An integrating port can define
`GDC_IRQ_AT_END` to a boolean expression in its compiler header.
NP2A exposes it as the per-machine setting `VSIRQEND`.

## Reproduction

Download the original VSIRRCHK archive linked in the survey.
The [DOS check](../../Scripts/test-core-dos) verifies the program and
runs it on fresh FreeDOS(98) disk copies for both settings.

```sh
Scripts/test-core-dos --freedos /path/to/fd98_2hd.img \
  --vsirrchk /path/to/VSIRRCHK.zip --multiplier 8
Scripts/test-core-devices
```

On IA-32 at 8× and 2.5 MHz, the leading-edge run gave start 3001,
end 3052 and request 3001. Selecting the trailing edge gave 3000,
3049 and 3049. The procedure reads two ports sequentially. Branches
affect the sampling rate. Compare the request with the transitions
within one run.

Across IA-32, 286 and V30, both controllers and both GDC clocks,
all 156 default runs at multipliers 1, 2, 3, 4, 6, 8, 12, 16, 24,
32, 48, 64 and 96 retained the previous three counts. At the trailing
edge 152 runs matched the falling transition exactly. Four IA-32 runs
at 2× saw the request one iteration before it.

## Timing and state

At each pulse start, latch the preference in the unused master byte
`gdc.m.reserved`. A live edit during the pulse must not move an
already selected edge. On the selected transition consume the arm
flag once. This keeps the frame event identifiers and save layout.
Check for other uses of that byte before porting.

The [core test](../../Tests/CoreBench/Devices/gdc.inc) changes the setting,
writes port 64h and restores state during the pulse. At 24 kHz with a
2.4576 MHz base clock and 8× multiplier, active display, front porch,
pulse and back porch lasted 316771, 5543, 6335 and 19799 CPU clocks
respectively on both settings. The pulse still lasts eight lines.

On a trailing-edge configuration a write to 64h inside a pulse arms
its end. On a leading-edge configuration it arms the next pulse.
This is an emulator prediction. A separate timed write experiment on
PC-98 hardware would be needed to confirm the rearming rule.
