# A second POPF or IRET can trigger INT 1 before the next instruction

Observed with NP2kai `5939e0c` on macOS arm64. The 80286 and V30 C
interpreters both exhibit the problem. Run the V30 test with the
[reset fix](7-i286-v30-reset.md) to ensure it actually selects the V30.
The IA-32 interpreter passes the same test.
See [the 80286 follow-up](16-i286-trap-boundaries.md) for SS loads,
HLT and instructions that clear TF.

## Reproduction

The [boot sector](../../Tests/CoreBench/boot.S) installs an INT 1 handler,
masks external interrupts, sets AX to 7FFFh and BX to 1 and sets TF and IF
with POPF or IRET at 0180h. The next instruction at 0181h is ADD AX,BX.
The handler copies the stacked IP and FLAGS, clears TF and IF in the
return frame, then returns. The guest repeats the sequence.

| INT 1 entry | Saved IP | AX | Arithmetic flags masked by 08D5h |
| --- | ---: | ---: | ---: |
| First step | 0183h | 8000h | 0894h |
| A later step in the same time slice, upstream | 0181h | 7FFFh | 0000h |
| Both steps with patch 0025 | 0183h | 8000h | 0894h |

The [Intel 80286 manual, section 9.7.1](https://bitsavers.trailing-edge.com/components/intel/80286/210498-005_80286_and_80287_Programmers_Reference_Manual_1987.pdf)
describes the single-step trap after the instruction following an IRET
that enables TF. The [NEC V20/V30 manual, section 6](https://bitsavers.org/components/nec/V-Series/V20_V30_Users_Manual_Oct86.pdf#page=28)
describes the break flag. The repeated-step sequence still needs direct
confirmation on V30 hardware.

## Cause and fix

Both loops enter the trap path when `I286_TRAP` is set and stay in it
until the clock budget runs out. The first INT 1 clears the latch. A later
POPF or IRET in that loop sets it again. Testing the latch only after
dispatch delivers the next interrupt before the ADD.

The [0025 patch](../../Patches/NP2kai/0025-i286-single-step.patch)
samples the latch before each dispatch and requires it to remain set
afterwards. It leaves the existing suppression rules, cycle charges and
DMA calls in place. It is separate from both the performance patches and
the V30 selection fix. NP2A includes this fix in both the reference and optimised builds.

## Verification

Run these from NP2A with the [SDL3 prerequisites](../../Patches/NP2kai/README.md).
The first command reproduces a guest progress failure on the 80286. The
second applies the fix to both temporary trees and compares the complete
traces with and without the performance changes.

```sh
Scripts/test-core-patch --sdl3 --case step-popf
Scripts/test-core-patch --sdl3 --step-fix Patches/NP2kai/0025-i286-single-step.patch \
  --case step --case step-popf --case step-iret --case irq --case mixed --case cpu-check
```

All 18 comparisons in the second command passed. The regular NP2A suite
also checks both sequences. Run just the three trap cases with
`Scripts/benchmark-core --repeat 0 --stress 0 --case step --case step-popf --case step-iret`.

Separate runs of the
three single-step cases in the NP2A test harness at multipliers 1, 8 and
100 reproduced the early interrupt on each 16-bit CPU. The corrected
versions passed at all three multipliers with and without the performance
patch.
