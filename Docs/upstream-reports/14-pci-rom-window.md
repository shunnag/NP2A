# Expose the PCI BIOS at port 063Ch without swapping the D8 memory block

## Problem

In [NP2kai at 5939e0c](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/io/pcidev.c) and [NP21/W rev108β8](https://simk98.github.io/np21w/download.html) a reset can load 32 KiB of `pci.rom` or `bank0.bin` into `pcidev.biosrom`. The input and output registrations for 063Ch are commented out. Checking the file name and buffer alone can miss this. With different synthetic PCI and IDE images, writing 01h or FDh to the port still exposed IDE on NP2A build 19.

## What the sources establish

* [GETITF98 ROM map](https://www7b.biglobe.ne.jp/~marimo9821/knowhow/rommap.html) describes 32 KiB dump blocks through 043Fh. This is the unit of the file read.
* The [Xa200 investigation of 23 January 2022, 16:54](https://ematei.s602.xrea.com/cgi-bin/bbs39_ris3/bbs39.cgi?mode=past&mon=1&year=2022) and its [selection diagram](https://ematei.s602.xrea.com/cgi-bin/bbs39_ris3/bbsdata/1794-0.png) associate bits 1 and 0 of 063Ch with PCI/PnP BIOS when set to 01, with C-bus PnP configuration at 11. They also describe higher-priority chipset memory control.
* [NP2kai's PC-9821 configuration](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/pccore.h) reserves D8000h–DBFFFh for IDE. The memory tracing checks use the same range. The [86Box BX4 implementation notes](https://www.repo.or.cz/86Box.git/commit/7249f14f5e6430a910b653377c18b8064cef4246) describe a 16 KiB window. That is secondary evidence for a different model.

The 16 KiB width is a conservative compatibility choice. Its applicability to each PC-9821 model needs confirmation on hardware. The old inactive handler copies 32 KiB and would also replace DC000h–DFFFFh.

## Implementation and limits

[0150](../../Patches/NP2kai/0150-pci-rom-window.patch) is opt-in for the IA-32 C memory backend with PCI. NP2A defines `SUPPORT_PCI_ROM_WINDOW` only for PC-9821. A cold reset builds the I/O table after resetting devices. A warm reset retains that table and rebinds the port if a complete image is still available. A live PCI disable detaches the port. The initial latch value is FEh.

With the latch at 01 in the low two bits, the memory dispatcher reads the first 16 KiB directly from the saved PCI image. Writes to that selected ROM are ignored. Underlying IDE bytes and the current D000 page write mask survive bank changes. Other selections preserve the usual mapping. Reads and writes crossing DC000h split in the D8 handler, while the existing dispatcher already splits at D8000h. No additional state fields or pointers are needed. A saved selected bank can be rebound without consulting the host file.

There is no change to the emulated PCI BIOS services, BIOS32 directory, or 053Dh. The 11 selection and chipset-specific shadow RAM precedence remain open questions. Ports with their own instruction fetch backend need a separate review.

## How to check

1. Run [Scripts/test-core-devices](../../Scripts/test-core-devices). The [device test](../../Tests/CoreBench/Devices/rom.inc) uses a distinct pattern in each half, both edge addresses, ordinary and fast 8-, 16- and 32-bit data accesses and instruction fetches. It toggles write permissions, uses 1E8Eh, warms the board, and switches PCI off and on through the system port.
2. Run `swift test -c release --filter ExternalROMTests`. The [facade test](../../Tests/NP2KitTests/ExternalROMTests.swift) covers the file names and their priority, disabled and missing images, short input, latch aliases, the entire adjacent range and a selected bank saved across a reset with a different file.
3. For a hardware comparison, record the model, chipset, original bank selection and shadow state. Compare the transitions at D7FFFh, D8000h, DBFFFh and DC000h without distributing firmware. Test the normal IDE boot and a driver-free Windows boot independently.

See the [application table](../../Patches/NP2kai/review.md) for the sequence against the pinned NP2kai tree. The proposal is local and has not been submitted upstream.
