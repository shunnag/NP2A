# Sampling GDC status at a pending frame event

[0229](../../Patches/NP2kai/0229-gdc-raster-edge.patch) · [Device test](../../Tests/CoreBench/Devices/gdc.inc) · [PC-98 measurements](../ja/display-evidence.md)

## Reproduction

The IA-32 implementation charges 12 clocks before reading an immediate byte port
in [IN_ALIb](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i386c/ia32/instructions/data_trans.c#L1546-L1553).
An instruction can reach a frame event before the scheduler dispatches it.
Read ports 60h and A0h at that instant, dispatch the event and sample again
at the same guest time. Compare bits 5 and 6 only.

The counts below are for one run of the raster test in NP2A at
[fce20a1e](https://github.com/shunnag/NP2A/commit/fce20a1ecbb2d30fd010c9c2570a0d00ee2e25ff).
Each pair compares two samples at one instant. The test uses four timings on
each GDC plus a zero-count timing on the 72020, both IRQ2 settings, CPU
multipliers 1, 8 and 96, and both ports. The same counts occurred on both
CPU cores in each of the three device configurations.

| Observation | Before | With 0229 |
| --- | ---: | ---: |
| Bit 5 at VSYNC assertion and deassertion | 216 / 216 | 0 / 216 |
| Bit 6 with VH set at entry to and exit from vertical blank | 120 / 120 | 0 / 120 |
| Bit 6 with VH set 1 to 12 clocks into vertical blank | 720 / 720 | 0 / 720 |
| Horizontal blank at the end of the first raster in each of the three blanking phases | 324 / 324 | 0 / 324 |

The last two rows use additional probes. The regression in
`Scripts/test-core-devices` samples offsets 0, 1, 12 and one raster clock
count minus 1. At the end of the frame it samples only offset 0.
These are internal consistency checks. They do not measure the bus sampling
instant on a physical PC-98.

## FreeDOS(98) comparison

Run [VSIRRCHK.COM](https://simk98.github.io/np21w/docs/vsync.html) on both
IRQ2 settings, 13 multipliers, three CPU modes, both GDC models and both
GDC clocks. At 308 of 312 settings, all three sample indices matched
fce20a1e. On V30 at 96× with trailing IRQ2, the first high sample moved
from 14659 to 14660 in all four GDC combinations. IRQ2 and the first low
sample stayed at 14918. The trace shows a read exactly at the end of the
preceding pulse. Reverting just `remain <= 0` to `remain < 0` in the pulse
check restored the original indices for all 24 settings at 96×. The polling
loop takes different paths. Its sample numbers do not measure pulse duration.

## Integration

- After 0163 and 0164, derive both edges from the same rounded positions
  in the scheduler and the status reader. Reuse the latched pulse and back
  porch inside vertical blank. A read does not dispatch an event, alter
  the interrupt request or advance the GDC phase.
- Keep the signed offset through the horizontal calculation. Distinguish
  an event one clock late from an absent event. Both give
  `nevent_getremain(NEVENT_FLAMES) == -1`.
- The [NEC manual, Appendix E](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=83)
  distinguishes fixed horizontal blank on the 7220 from the VH selector
  on the 7220A. NP2A keeps its two existing models and the 72020 VH setting.
- In [NP21/W rev108β8](https://simk98.github.io/np21w/download.html),
  `gdc_getvsyncstatus` tests for a clock strictly past the event and uses
  `screenvsyncrise` and `screenvsyncfall`. Check equality and late reads on
  that scheduler before porting. Retain its own timing model and IRQ2 policy.
