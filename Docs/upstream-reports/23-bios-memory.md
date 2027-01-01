# IA-32 startup and BIOS transfers into mapped buffers

The [NP2kai IA-32 memory dispatcher](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i386c/cpumem.c)
has separate paths for instruction operands and BIOS copies. This matters
for disk reads into a paged DOS buffer and for transfers to text memory.
Both differences below were reproduced on the unmodified transfer paths.

## Access history

Map linear 6F000h and 70000h to frames 28000h and 24000h. Set each PTE
low word to include only the frame address, the three low permission
bits and a known pattern in the software bits. Write 32 bytes at 6FFF0h
through `meml_writes`. With both A and D clear initially, the first
write produced 47h in each low byte. It should produce 67h. Re-reading
the same data before inspecting the PTE masks the problem.

[0190](../../Patches/NP2kai/0190-ia32-bios-page-status.patch)
combines the two changes before writing the low byte. On reads the
accessed flag becomes set and an existing dirty flag remains set.
The directory entry gains A. See the
[80386 Programmer's Reference Manual, §5.2.4.3](https://casys-kaist.github.io/jos/ref/i386/s05_02.htm).
This patch leaves the CPU's TLB checks and missing-page handling alone.

## Characters, attributes and memory switches

Write 64 bytes starting at 9FFE0h and inspect the first 16 character
cells. On IA-32 the character bytes changed while the display and cell
flags stayed clear. An attribute transfer also changed odd bytes and
could alter switches at A3FE2h even with switch writes disabled.
The i286 byte path already handled these cases.

[0191](../../Patches/NP2kai/0191-ia32-bios-text-writes.patch)
uses the direct write limit A0000h. The read limit A4000h is still valid
for reads. Writes touching the text region use the existing handlers,
including their wait states. The test compares the entire 4,096-byte
update map and the transferred bytes at seven offsets with both
memory-switch settings.

## Startup masks

[0189](../../Patches/NP2kai/0189-ia32-unsigned-cpu-masks.patch) fixes
a signed shift reported by Clang at CPU selection and during feature
masking. Form bit 31 of PBE, 3DNow! and CR0.PG with `1u << 31`.
For a unified checkout, take just the three definitions in `cpu.h`.
The remaining include changes let NP2A build that header separately.
`Scripts/patch-upstream` checks neighbouring includes and both IA-32
search paths. `Scripts/port-contract --check` checks the compiler's
dependency lists for unintentional use of the original header.

## Reproduce

Run [Scripts/test-core-devices](../../Scripts/test-core-devices). The
[private bus checks](../../Tests/CoreBench/Devices/memory.inc) cover
linear and segmented reads and writes, including a word straddling
two pages, and all four combinations of initial A/D bits. They also
check A20 both ways, 63 offsets around a 64 KiB segment wrap, and 189
transfers across the three boundaries of four non-contiguous EMS banks
on both cores. No guest disks or external ROMs are needed.

[NP21/W rev108β8](https://simk98.github.io/np21w/download.html)
also uses signed bit-31 masks, separate A and D writes and the read
limit for the direct block write. This is a source comparison. Recheck
the cases on that port before proposing a change.
