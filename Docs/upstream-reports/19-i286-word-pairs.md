# BOUND, LES and LDS at a 16-bit segment boundary

[Patch 0156](../../Patches/NP2kai/0156-i286-word-pairs.patch) targets the
[portable 16-bit core](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i286c/i286c_mn.c).
The same three handlers in NP21/W rev108 beta 7 and beta 8 use unsigned
bounds, a linear second read in BOUND and an early register write in LES and LDS.

## Reproduction

- Put −3 and 3 in two adjacent words and execute `BOUND AX,[BX]`.
  With AX = 1 the old comparison raised interrupt 5. Both limits are
  [signed and inclusive](https://bitsavers.trailing-edge.com/components/intel/80286/210498-005_80286_and_80287_Programmers_Reference_Manual_1987.pdf#page=230).
- Repeat with AX = 4 and a segment override. Inspect the saved CS:IP.
  The 80286 restarts at the first prefix. V30 CHKIND resumes after the instruction.
- Set BX = FFFDh and execute `LES AX,[BX]`. On a real-mode 286, the high word
  starts at FFFFh. Interrupt 13 must leave **both** AX and ES intact.
  Separate the bytes at offsets 0000h and 10000h to expose an incorrect linear read.

## What the hardware recorded

| First offset | 80286 real mode | V30 native mode |
| --- | --- | --- |
| FFFCh | Both words fit | Both words fit |
| FFFDh | First word fits, second causes #GP | Second word uses FFFFh and 0000h |
| FFFEh | Second word starts at 0000h | Second word starts at 0000h |
| FFFFh | First word causes #GP | First word uses FFFFh and 0000h, second starts at 0001h |

The [Harris 80286 recordings](https://github.com/SingleStepTests/80286/tree/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642/v1_real_mode)
contain 5,000 cases per opcode. Of the 15,000, 3,087 raise #BR, 3,735
raise #UD and 109 raise #GP. All 6,931 faults save the initial IP, including
1,391 prefixed cases. Eleven records start at FFFEh and read a second
word at 0000h. Three of these still raise #BR on the data.

The [NEC V30 socket recordings](https://github.com/wickerwaka/nuV30/tree/5375b6a089eadd2562180d7b062d719948d747f2/tests/v30/f4a_boundary)
cover 40 CHKIND and 40 LES cases. The bus trace shows a new access at
offset 0000h after FFFFh. All 29 range traps save the next IP in the
stack frame. The other 11 comparisons pass. The [measurement notes](https://github.com/wickerwaka/nuV30/blob/5375b6a089eadd2562180d7b062d719948d747f2/docs/facts/measurements.md#L362-L364)
also document a negative upper bound.

## Integration and checks

The helper computes the effective address once, then performs two
word reads in order. Split only a V30 word whose first byte is at FFFFh.
Retain the existing timing charges. Keep the change local to these three
instructions. This does not establish the behaviour of MOVSW, a V30
register-form encoding or protected-mode descriptors.

Review [prefixes](15-i286-lock-prefix.md), [286 FLAGS](17-i286-visible-flags.md)
and [V30 PSW](18-v30-visible-flags.md) separately if Kai imports any of
the same handlers. Recheck both the main and repeated opcode tables.

```sh
Scripts/test-patch-order 0156
Scripts/review-np21w --simulate 0156
Scripts/test-core-devices
Scripts/test-core-vectors --i286-pairs --data out/cpu-vectors --download --ram-bus --strict
Scripts/test-core-vectors --v30-pairs --data out/cpu-vectors --download --ram-bus --strict
```

The [device tests](../../Tests/CoreBench/Devices/pairs.inc) also check V30
LDS using synthetic inputs. The socket set contains no LDS file. The
focused runs keep the exception records, compare all registers, flags
and memory, and remove the 80286 harness's trailing HLT from the final
IP. Without the test-only RAM map, the PC-98 memory window admits 3,781
80286 and 27 NEC cases. The default corpus keeps its original exclusions.

On the RAM bus, 5,445 80286 and 33 NEC recordings differed before 0156.
All 15,080 matched with the patch, along with the 3,808 applicable
cases checked using the normal memory map.
