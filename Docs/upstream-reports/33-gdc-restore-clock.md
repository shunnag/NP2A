# Preserving raster timing across a state load

[0228](../../Patches/NP2kai/0228-gdc-restore-clock.patch) applies after
[0164](../../Patches/NP2kai/0164-gdc-blanking-clock.patch). The test
compares a running NP2A frame to the same frame after reloading a save.
It does not establish when a physical board consumes a new SYNC.

## Reproduction

Use the master 24 kHz parameters `10 4E 07 25 07 07 90 65`, a 2,457,600 Hz
base clock at 8x and a draw at the end of vertical blank. During the
pulse, send `0F` to port 62h followed by `10 4C 07 25 09 07 90 65` to 60h.
Both settings cover 106 characters per line. Let the controller finish
accepting the parameters and save before the display update.

Compare bits 5 and 6 at ports 60h and A0h at each guest clock with and
without reloading the state. In NP2A at `1ad6d0a9`, the remaining event
time and bit 5 matched. The first difference in bit 6 occurred at offset
584, with 120 differences in 6,335 samples at each port. The saved blank
threshold changed from 85,468 to 92,042 on load. After the fix it stayed
at 85,468 with zero differences on both ports. This held for both
controllers, CPU cores and IRQ2 settings.

## Cause and integration

I/O binding calls `gdc_updateclock` even if a display update is pending.
The registers already describe the next width. The events still follow
the current frame. Use the saved timing for the current frame when its
counters agree with the clock table, CPU rate and original rounding.
Restore the host rate too. Reset, missing line counts and invalid
combinations use the register calculation. No state layout change is
needed.

[The regression](../../Tests/CoreBench/Devices/gdc.inc) programs SYNC
one phase earlier and saves during the pulse. It checks the current
frame through the back porch and the new width at the display update.
It also changes the line count on the 72020 and checks the fallback
when the stored fractional timing is absent. Run
[`Scripts/test-core-devices`](../../Scripts/test-core-devices).

In [NP21/W rev108 beta 8](https://simk98.github.io/np21w/download.html),
check `iocore_bind` in `statsave.c` and `gdc_bind` in `io/gdc.c` first.
Its event schedule differs. Reproduce against its native counters before
porting any part of this change. The comparison here covers NP2A only.
