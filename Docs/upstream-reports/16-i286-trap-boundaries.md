# 80286 single-step boundaries at SS loads and HLT

Tested with NP2kai `5939e0c`, the C interpreter, real mode, `VAEG_FIX`
and the [earlier TF rearm fix](9-i286-single-step.md).
[Patch 0153](../../Patches/NP2kai/0153-i286-trap-boundaries.patch) applies
after [0025](../../Patches/NP2kai/0025-i286-single-step.patch).
The V30 and IA-32 dispatchers have separate trap handling.

## Reproducing the problem

Set CS to 1000h, IP to zero, SP to 0038h, TF to one and IF to zero.
Install distinguishable handlers for vectors 1 and 6 and inspect the
first frame before either handler executes. Use a one-clock budget to
test the boundary even when loading SS consumes the last clock.
All numbers in the table are hexadecimal.

| Code | First stop before 0153 | Expected and observed with 0153 |
| --- | --- | --- |
| `90 F4` (NOP then HLT) | INT 1, IP 0002 | INT 1, IP 0001 |
| `F4 F4` (two HLT instructions) | INT 1, IP 0001 | INT 1, IP 0001 |
| `8E D0 BC 30 00` (MOV SS,AX then MOV SP,0030) | INT 1, IP 0002, SP 0032 | INT 1, IP 0005, SP 002A |
| `17 BC 30 00` (POP SS then MOV SP,0030) | INT 1, IP 0001, SP 0034 | INT 1, IP 0004, SP 002A |
| `8E D0 0F FF` | INT 1 at IP 0002 | Invalid opcode, saved IP 0002 |
| POPF or IRET clearing TF | No trap after the instruction | One INT 1 with TF clear in the saved flags |

The first comparison reloaded the same SS. The automated test starts at
SS 3000h and loads 4000h to check the location of the frame as well.
It also checks a memory source, segment overrides on both sides of the
boundary, MOV DS, software INT, CLI, STI and arming TF with IF clear.

## Why these cases differ

* The external interrupt helper detects a halted processor by reading the
  opcode at CS:IP. After NOP this reads the **next** opcode. Entering the
  internal trap directly preserves that IP. A traced HLT has already
  advanced IP. An ordinary HLT still waits on its opcode and advances
  once on the external interrupt.
* A stack switch can use separate instructions to load SS and SP. Delivering
  INT 1 between them writes the return frame to the new segment at the
  old offset. Suppress that boundary. The existing `NEXT_OPCODE` clock
  adjustment lets the dispatch loop run the next instruction after the
  prefix handlers unwind. A fault in that instruction takes priority.
* The sampled TF belongs to the instruction just dispatched. A synchronous
  interrupt consumes this sample, while independently setting or clearing
  TF changes how the following instruction will be stepped. The sample
  lasts for one dispatch only. No change to saved CPU state is needed.

See the [Intel 80286 Programmer's Reference Manual, §9.7.1 and MOV / POP](https://bitsavers.trailing-edge.com/components/intel/80286/210498-005_80286_and_80287_Programmers_Reference_Manual_1987.pdf#page=176)
and the [80386 description of a trap after an instruction](https://flint.cs.yale.edu/cs422/readings/i386/s12_03.htm).
The 80386 description is a cross-check. These are emulator regression
results. Independent confirmation on 80286 hardware would be valuable.

## Comparison and integration

[Neko Project 21/W rev108 beta 8](https://simk98.github.io/np21w/version.html)
also changes this path. It can dispatch the following instruction directly
inside the explicit step function. In this Kai adaptation `i286c_step()`
continues to execute one opcode per call, so the test calls it twice for
an SS load and its successor. The normal interpreter reaches the same
interrupt frame in one time slice. Reserved flag bits and V30 behaviour
need separate review.

Keep the entry to `i286c()` adjacent to the end of the external interrupt
helper in a clean Kai tree. The local memory and dispatch optimisations
insert their helpers at that boundary. Inserting a new helper there
first prevents 0012 from applying after a future upstream import.
Test adoption of 0025 alone as well as both patches before retiring
either. Check V30 rearming separately if the imported code covers only
the 80286.

## Running the checks

```sh
Scripts/test-patch-order 0025 0153
Scripts/test-core-devices
Scripts/benchmark-core --repeat 0 --stress 0 --case step --case step-popf --case step-iret
```

The device harness runs [the frame checks](../../Tests/CoreBench/Devices/step.inc)
on a disposable copy of the interpreter. With just 0025 the NOP followed by
HLT check fails. With 0153 both dispatch paths pass. The separate benchmark
covers repeated TF rearming on the PC-9821, PC-9801 and V30 configurations
with and without the performance changes.
