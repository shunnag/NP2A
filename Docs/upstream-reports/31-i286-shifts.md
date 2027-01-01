# Variable shifts and rotations on the 80286 and V30

The portable core in [NP2kai](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i286c/v30patch.c)
copies the 286 opcode table to the V30. In this configuration the V30
C0/C1/D2/D3 replacements are disabled. Check all three dispatch tables
before porting this change to a different build. The 32-bit core is separate.

## Small reproductions

Start each row from the given input. A memory operand should give the
same result as a register. Use a valid word address, away from FFFFh.

| Instruction | Start | 80286 | Native V30 |
| --- | --- | --- | --- |
| `C0 D0 20` RCL AL,32 | AL=81h, CF=0 | No change | AL=28h, CF=0 |
| `D3 E0` SHL AX,CL | AX=0001h, CL=21h | AX=0002h | AX=0000h |
| `C0 C0 08` ROL AL,8 | AL=81h, CF=0 | AL=81h, CF=1 | Same |
| `D1 E0` SHL AX,1 | AX=8108h | AX=0210h, CF=OF=AF=1 | Same except AF=0 |
| `C1 F8 FF` SAR AX,255 | AX=8000h | AX=FFFFh, CF=1, OF=0 | Same result, CF and OF |

[0224](../../Patches/NP2kai/0224-i286-shift-results.patch) handles
zero before reducing the rotation count. Carry participates in a 9- or
17-bit ring for RCL and RCR. On SAR, sign extension must survive even
when the count is larger than the operand width. The observed OF comes
from the last step. For a nonzero shift the recorded 286 takes AF from
result bit 4 on left shifts and sets AF on right shifts. The V30 clears
it. Treat AF for shifts and OF beyond one step as chip observations.

[0225](../../Patches/NP2kai/0225-i286-shift-cycles.patch) changes only
the count added to the 286 clock charge. See [Intel's count rule](https://bitsavers.trailing-edge.com/components/intel/80286/210498-005_80286_and_80287_Programmers_Reference_Manual_1987.pdf#page=328)
and [NEC's rotation instructions](https://www.dosdays.co.uk/media/nec/NEC-V20-V30-Users-Manual.pdf#page=166).
In 988 unprefixed register D3 /1 records, the complete 286 trace spans
15 + (CL & 31) clocks. The constant includes test overhead. A V30 trace
with CL=FDh takes 264 clocks. Preserve the V30's full count. This checks
the variable part of execution time. Bus timing remains unverified.

## Checks

[The one-bit model](../../Tests/CoreBench/Devices/shifts.inc) runs all
eight ModR/M operations with a count of one, every immediate and every CL
value. It tests CL/CX as the destination, even and odd RAM, neighbouring
bytes, instruction length and cycle debit. Run `Scripts/test-core-devices`.

Compare the results, all flags and memory against both pinned datasets
with the [focused suites](../en/performance.md#what-the-tests-compare).
These counts include undefined status bits. The ordinary PC-98 RAM
subset excludes addresses mapped to devices or ROM.

| Recordings | Conventional RAM | Test RAM | Mismatches on test RAM before → after |
| --- | ---: | ---: | ---: |
| [Harris N80C286](https://github.com/SingleStepTests/80286/tree/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642/v1_real_mode) | 91,526 | 240,000 | 67,852 → 0 |
| [NEC µPD70116C-8](https://github.com/wickerwaka/nuV30/tree/5375b6a089eadd2562180d7b062d719948d747f2/tests/v30/v0.1) | 10,649 | 24,000 | 12,247 → 0 |

All previous 286 differences were AF and/or OF. The V30 also had wrong
destinations and carry. Neither suite measures a complete PC-98 system.
