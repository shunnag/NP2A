# Real-mode word operands and restart frames

The [NP2kai C core](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i286c/i286c_mn.c)
combines two CPU models. Apply the fixes to the shared decoder only where
the hardware agrees. Use separate checks for the CPU-specific paths.

## Small reproductions

| Bytes or setup | What to check | Patch |
| --- | --- | --- |
| `C6 C5 B5`, `C7 C6 C7 5D` | Only CH receives B5h and only SI receives 5DC7h. The reg field is the /0 extension. | [0167](../../Patches/NP2kai/0167-i286-mov-immediate.patch) |
| SS = 3001h, `89 46 FF` | BP = FFF0h stores AX across physical 3FFFFh. BP = 0000h gives a 286 fault at offset FFFFh before either byte changes. | [0168](../../Patches/NP2kai/0168-i286-word-operands.patch) |
| `26 8D C2`, `36 8E CD`, `26 8F 0F` | Interrupt 6 saves the address of the first prefix. SP falls by six. A valid POP with a destination at FFFFh raises interrupt 13 after the pop, so SP falls by four. | [0169](../../Patches/NP2kai/0169-i286-reserved-modrm.patch) |
| `C7 06 08 00 34 12` with four or five ES overrides | The ten-byte form writes 1234h. The eleven-byte form raises interrupt 13 and leaves the destination intact. | [0170](../../Patches/NP2kai/0170-i286-long-immediates.patch) |
| `8F C7` | A 286 pops DI. The native V30 advances SP by two and preserves DI. Check `5F` separately. | [0171](../../Patches/NP2kai/0171-v30-pop-memory.patch) |

The [Intel manual](https://bitsavers.trailing-edge.com/components/intel/80286/210498-005_80286_and_80287_Programmers_Reference_Manual_1987.pdf#page=217)
lists the offset and ten-byte limits under interrupt 13. The length check
here covers the immediate ModR/M families in the patch. It does not
implement a general instruction-fetch limit. The fast [address decoder](../../Patches/NP2kai/0045-perf-i286-address.patch)
keeps the offset separate until the check. The regular table already
provides both values.

## 80286 string faults

[0166](../../Patches/NP2kai/0166-i286-string-limits.patch) uses the following
changes for the **faulting element** in the
[Harris 80286 recordings](https://github.com/SingleStepTests/80286/tree/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642/v1_real_mode).
Each listed index advances by two in the direction selected by DF.
CX changes only with REP. Count completed elements separately.

| Instruction | Offset FFFFh | Indices advanced | CX subtracted |
| --- | --- | --- | ---: |
| MOVSW | SI, including both | SI | 1 |
| MOVSW | DI only | SI, DI | 2 |
| CMPSW | DI, including both | DI | 0 |
| CMPSW | SI only | DI, SI | 1 |
| STOSW | DI | DI | 2 |
| LODSW | SI | SI | 1 |
| SCASW | DI | DI | 1 |

For example, start REP STOSW at FFFDh with DF clear and CX = 2.
The word at FFFDh changes, the next two bytes stay intact, DI becomes
0001h and CX wraps to FFFFh. A repeated comparison must retain the flags
of the last successful comparison even when the next element faults.
Keep the range guards in [0014](../../Patches/NP2kai/0014-perf-rep-transfers.patch)
and [0015](../../Patches/NP2kai/0015-perf-rep-compare.patch) when using those
optimizations. For a plain SCASW/LOOPE loop the same rule applies to
[0044](../../Patches/NP2kai/0044-perf-i286-string-loops.patch). Start DI at
FFE7h with twelve equal words and ZF clear. Interrupt 13 on the next
comparison must save ZF set. The stress fixture uses a private stack
and a short jump to itself at vector 13 so spare clocks cannot execute
random bytes after a fault.

Check [early 286 REP errata](https://www.pcjs.org/documents/manuals/intel/80286/rep_restart/)
before generalizing to other steppings.

## Validation

| Option for `Scripts/test-core-vectors` | Test RAM | Conventional RAM | Upstream withdrawals |
| --- | ---: | ---: | ---: |
| `--i286-strings` | 25,000 | 6,605 | 0 |
| `--i286-words` | 190,000 | 72,118 | 0 |
| `--i286-modrm` | 29,998 | 10,813 | 2 |
| `--v30-words` | 6,500 | 2,570 | 0 |

Run each option with `--data out/cpu-vectors --download --strict`.
Add `--ram-bus` for the recorded RAM map. Both builds compare all
registers, guest-visible FLAGS and the complete test memory. The
[upstream revocation list](https://github.com/SingleStepTests/80286/blob/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642/revocation_list.txt)
withdraws C6 record 1983 and C7 record 1686 (one-based). Verify the MOO
hashes and keep both in the withdrawn count regardless of the output.

The [V30 set](https://github.com/wickerwaka/nuV30/tree/5375b6a089eadd2562180d7b062d719948d747f2/tests/v30/v0.1)
contains 130 register and 370 memory cases for 8F /0. For MOV SS the
test uses the single-step entry to observe IP before the instruction in
the interrupt shadow. The V30 strings in this set do not establish its
behaviour for words at FFFFh. No V20 result is used as a V30 boundary
specification.

Run `Scripts/test-core-devices` for the independent guards, including a
long REP budget, CX = 0, both directions, SS overrides and neighbouring
bytes. These are CPU-level tests. They do not measure cycle accuracy on
a physical PC-98 or cover protected-mode descriptors or string I/O.
