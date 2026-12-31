# GP-IB reset leaks an open ROM on two early returns

## Scope and evidence

The reset function in [NP2kai at 5939e0c](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/cbus/gpibio.c#L321-L363) matches the one in [NP21/W rev108β8](https://simk98.github.io/np21w/download.html) after decoding and line-ending conversion. The latter's nested source ZIP has SHA-256 `59fa63ce755474d18d5c6b0f0e49e14ff99c1a6a489eb2b986ca85e82e0f78b1`. This affects builds calling `gpibio_reset` with `SUPPORT_GPIB`.

## Reproduction without firmware

Use a disposable ROM directory with a dummy 8 KiB `gpib.rom`. No code from it should run. Break just after each reset or call the reset function directly.

1. Clear bit 5 of memory switch 4 (`memsw[3] & 0x20`). Observe the open descriptor count before and after four resets. The original opens the file before testing that bit, so it leaks one handle per call.
2. Set the bit and repeat with a short image. The failed length check also returns before the close.
3. With the bit set and a full image, check the 8 KiB at D4000h and the corresponding write mask. Keep the missing-file case disabled.

## Small change to review

[0146](../../Patches/NP2kai/0146-gpib-reset-open.patch) checks the memory switch first and closes the handle immediately after reading, before branching on the byte count. The address, board settings and normal read stay the same. It can be applied on its own to the pinned NP2kai tree. [The device test](../../Tests/CoreBench/Devices/rom.inc) uses a disposable image and checks mapping, machine switches and descriptor stability on both cores.

The optional per-machine file selection hook is isolated in [0147](../../Patches/NP2kai/0147-optional-external-roms.patch). It can be omitted from an upstream fix. This change leaves the unfinished GP-IB device emulation alone.
