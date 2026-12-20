# Planar VRAM dword reads and display buffer alignment

Observed with Clang's UndefinedBehaviorSanitizer on macOS arm64 using
NP2kai `5939e0c`. Both cases occur in the C implementations.

## Combining two word reads

`memvram0_rd32` and `memvram1_rd32` in `mem/memvram.c` shift the high
word left by 16. In this build the high word is promoted to signed
`int`. UBSan reported the shift for high words 62460 and 36023.

To reproduce, enable plain planar VRAM, put a value with bit 31 set
in the blue plane and read it back as a dword. Repeat with the other
page selected. The [vram32 boot sector](../../Tests/CoreBench/boot.S)
also checks reads at odd offsets and across plane boundaries.

Converting the high word to `UINT32` before shifting avoids the signed
operation. [Patch 0023](../../Patches/NP2kai/0023-perf-vram-dword.patch)
uses `LOADINTELDWORD` on the four consecutive bytes in these two
handlers. It charges two word waits. The bus still splits accesses at
dispatch boundaries.

## Writing display pixels

`np2_vram` in `vram/scrndraw.c` is an array of bytes. Its starting
address can depend on the linker and the surrounding objects. UBSan
reported misaligned `UINT32` stores in both `vram/makegrph.c` and
`vram/makegrex.c` when the buffer started at an odd address. Both full
refresh and dirty-cell updates exercised those stores.

Use byte pointers for row positions. Copy complete pixel groups with
`memcpy` or byte-oriented vector stores. This also handles a byte offset
into the surface. See [0016](../../Patches/NP2kai/0016-perf-planar.patch)
and [0019](../../Patches/NP2kai/0019-perf-extended-video.patch).

## Checking the proposed changes

`Scripts/test-core-patch --ubsan --case vram32 --case full --case packed`
executes the SDL3 builds with instrumentation on the changed sources in
the optimised build. The reference supplies the expected guest results.
See the [test procedure](../en/performance.md#test-the-patch-on-upstream-np2kai).
