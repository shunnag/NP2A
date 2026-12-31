# 80286 real-mode FLAGS at instruction and interrupt boundaries

[Patch 0154](../../Patches/NP2kai/0154-i286-visible-flags.patch) affects
the portable 80286 interpreter. It can be applied directly to the
[pinned NP2kai sources](https://github.com/AZO234/NP2kai/tree/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i286c).
[0153](16-i286-trap-boundaries.md) changes **when** single stepping stops.
This report covers **what gets saved** on the guest stack.

## Reproduction

Use real mode with a writable stack. Start with IF, TF, DF, OF and CF clear.

| Input | Inspect | Before 0154 | Expected |
| --- | --- | --- | --- |
| `MOV AH,28h`, `SAHF`, `LAHF` | AH | 28h | 02h |
| `MOV AX,7FFFh`, `INC AX`, `LAHF` | AH | 94h | 96h |
| Same increment, then `PUSHF` | word at SS:SP | 0894h | 0896h |
| Same increment, then an external interrupt | word at SS:SP+4 on entry | 0894h | 0896h |

The low byte can carry bits 3 and 5 from AH. An arithmetic lookup can
also clear bit 1. Formatting a word only on `POPF` leaves both paths
exposed. Masking the internal word directly also risks losing OF,
which the interpreter keeps in a separate latch.

## Change and integration

Use `(value & 0x0fd5) | 2` for a complete guest-visible word. On import
from the stack keep OF separate. On export combine the latch with the
internal flags first. Preserve the existing V30 paths and cycle charges.

[NP21/W rev108β8](https://simk98.github.io/np21w/download.html) implements
this in `i286c/i286c.mcr` with `I286_FLAGS8` and `I286_FLAGS16`. Its
16-bit helper masks with 07D5h **before** the overflow bit is inserted.
NP2A uses the three existing `REAL_FLAGREG` call sites and the four
instruction handlers in the two C files. This keeps the shared macro
header in the vendor tree. Both approaches preserve OF on readback.

If Kai adopts the macro implementation first, check the interrupt
paths even if the local patch still applies. Compare the visible values
and remove the redundant code as one change. Keep the independent TF
and V30 tests. The IA-32 core and protected-mode privilege semantics are
outside this comparison.

## Verification

```sh
Scripts/test-patch-order 0154
Scripts/review-np21w --simulate 0154
Scripts/review-np21w --simulate 0025 0153 0154
Scripts/test-core-devices
Scripts/test-core-vectors --i286-flags --data out/cpu-vectors --download --strict
Scripts/test-core-vectors --i286-flags --ram-bus --data out/cpu-vectors --strict
```

[The device test](../../Tests/CoreBench/Devices/flags.inc) covers all
256 AH values and all 65,536 input words for each of `POPF` and `IRET`.
Set OF in the incoming FLAGS word for single steps. Entry copies it to
the overflow latch. When TF is set, check the next `PUSHF` and the frame on
entry to vector 1. It also tests the external interrupt path and a V30
control case.

[SingleStepTests](https://github.com/SingleStepTests/80286/tree/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642)
provides the Harris N80C286-12 recordings. The five compressed files
are verified as a set. No test hash occurs on the
[revocation list](https://github.com/SingleStepTests/80286/blob/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642/revocation_list.txt)
at this revision. The runner counts the actual records and avoids the
[incorrect metadata count](https://github.com/SingleStepTests/80286/blob/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642/TEST_ERRATA.md).

The default memory map can replay 9,711 of these tests in conventional
RAM. With `--ram-bus`, only the temporary cores map RAM through 10FFFFh
as on the fixture, including the areas normally used for the PC-98
display and firmware. No segment or address is relocated. Read back all
16 flag bits via a private `PUSHF`, restore the CPU and scratch word,
then compare the general registers, all four segment registers, IP and
the RAM image. The comparison of emulated cycles is between the two
builds. These tests do not measure the physical processor's bus timing.

| Opcode | Conventional RAM | Full RAM | Different before, full RAM | Different after, full RAM |
| --- | ---: | ---: | ---: | ---: |
| 9C PUSHF | 1,600 | 5,000 | 0 | 0 |
| 9D POPF | 1,593 | 5,000 | 4,377 | 0 |
| 9E SAHF | 2,810 | 5,000 | 4,441 | 0 |
| 9F LAHF | 2,810 | 5,000 | 0 | 0 |
| CF IRET | 898 | 5,000 | 4,370 | 0 |
| Total | 9,711 | 25,000 | 13,188 | 0 |

Both the normal PC-98 map and the full-RAM run have zero differences
after the change. The reference and optimised builds also agree with one
another. The conventional subset is included in the full-RAM column.

The individual PUSHF and LAHF recordings start with valid incoming
flags. They already passed before the change. The arithmetic sequences
above deliberately expose the internal representation after INC.
They exercise a different path from restoring a recorded CPU state.

## Rechecking the combination on standalone Kai

One temporary patch suffices for the two SDL3 builds. Start at the
pinned commit and keep the original line endings. From the NP2A root
with the [SDL3 prerequisites](../../Scripts/test-core-patch) installed,
use a fresh temporary directory for the following commands.

```sh
(
set -e
work=$(mktemp -d)
git init -q "$work/kai"
printf '%s\n' '* -text' > "$work/kai/.git/info/attributes"
git -C Vendor/NP2kai archive HEAD -- i286c | tar -xf - -C "$work/kai"
git -C "$work/kai" add -- i286c
for id in 0025 0153 0154
do
    git -C "$work/kai" apply --whitespace=nowarn "$PWD"/Patches/NP2kai/"$id"-*.patch
done
git -C "$work/kai" diff --binary --full-index --no-ext-diff --no-textconv > "$work/step.patch"
Scripts/test-core-patch --sdl3 --step-fix "$work/step.patch" \
    --case step --case step-popf --case step-iret --case irq \
    --case mixed --case cpu-check --case stack --case ip-wrap
)
```

The 24 comparisons cover the PC-9821, PC-9801 and V30 configurations
with and without the performance patches. Both builds use the same
three correctness patches. The V30 cases also use 0011 on both sides.
These comparisons check integration and execution parity. The
separate hardware recordings check the instruction results against a
physical CPU.
