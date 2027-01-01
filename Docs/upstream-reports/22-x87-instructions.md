# Extended constants, conversions and remainders in the IA-32 core

[NP2kai's SoftFloat3 dispatcher](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i386c/ia32/instructions/fpu/fpemul_softfloat3.cpp)
can lose bits and status even when the underlying arithmetic is correct.
All checks below start with FNINIT in 16-bit real mode. The test reads
memory written by the guest, including FNSTSW, PUSHF and saved environments.

## Short independent checks

| Instructions or inputs | Expected result |
| --- | --- |
| FLDPI then FSTP m80real, RC down / up | Significand C90FDAA22168C234h / C90FDAA22168C235h, exponent 4000h. No PE, even at PC=24. |
| Load −1.5 and FISTTP to a word | FFFFh, PE set, regardless of RC. At nearest-even FISTP gives FFFEh and C1 set. |
| FBLD then FBSTP with the sign bit set and all digits zero | Preserve negative zero. |
| FBSTP of 999999999999999999.5, nearest even | Invalid. Masked result FFFFC000000000000000h. Unmasked invalid keeps the old ten bytes and TOP. |
| FXAM of an unsupported nonzero exponent with bit 63 of the significand clear | C3/C2/C0 = 000. A quiet NaN gives 001. |
| ST(0) = quiet NaN, ST(1) = 1, compare with FCOMI and FUCOMI | Both set ZF/PF/CF and clear OF/SF/AF with exceptions masked. Only the ordered comparison sets IE. |
| ST(0) = 1, ST(1) = 2, FPREM1 | +1, quotient zero, C2 clear, no precision exception. The nearest-even quotient of 2.5 is 2 as well. |
| ST(0) = 2⁶⁴, ST(1) = 1, FPREM | C2 set on the first step. Repeat while C2 is set. Final result +0. |

The [Intel instruction reference](https://users.ece.utexas.edu/~patt/20s.382N/handouts/x86%20Instruction%20Set%20Reference.pdf#page=287)
specifies separate precision and rounding controls for constant loads.
See also [FBSTP](https://www.felixcloutier.com/x86/fbstp),
[FCOMI](https://www.felixcloutier.com/x86/fcomi:fcomip:fucomi:fucomip)
and [FPREM1](https://www.felixcloutier.com/x86/fprem1).
The partial step size is implementation-dependent. This core removes
32–63 bits per incomplete step and leaves a multiple of 32 exponent
positions for later reductions.

## Applying the fixes

- [0179](../../Patches/NP2kai/0179-ia32-x87-constant-loads.patch) selects between adjacent extended values without a binary64 intermediate.
- [0180](../../Patches/NP2kai/0180-ia32-x87-integer-stores.patch) keeps the conversion result and status local until the integer write succeeds. [0181](../../Patches/NP2kai/0181-ia32-x87-packed-bcd.patch) uses those helpers for signed BCD and checks the range after rounding.
- [0182](../../Patches/NP2kai/0182-ia32-x87-value-classes.patch) classifies register contents at FXAM and when writing the full tag word. [0183](../../Patches/NP2kai/0183-ia32-x87-compare-flags.patch) uses it for ordered and quiet comparisons, including unmasked exceptions before a pop.
- [0184](../../Patches/NP2kai/0184-ia32-x87-partial-remainder.patch) uses 0182 and 0183 for operand handling. It tracks low quotient bits and the exact remainder with integer shifts and subtraction. The guest rounding mode has no effect on these two instructions.

[NP21/W rev108β8](https://simk98.github.io/np21w/download.html) already has
direction-dependent constants, truncation for FISTTP, RC-aware FBSTP and
partial reduction. Compare behavior before importing. In particular, test
the signed BCD zeros and 18-digit overflow, both copies of OF, and the
remainder of (2⁶⁴−1) divided by 3. An intermediate signed 64-bit quotient
also cannot cover the full range of completed divisions.

## Scaling and stores

[0185](../../Patches/NP2kai/0185-ia32-x87-scale-exponent.patch) handles
[FSCALE](https://www.felixcloutier.com/x86/fscale) by truncating the scale
toward zero and changing the extended exponent directly. Set ST(0) = 1,
ST(1) = 1.5. The result must be 2. With a scale of 1024 it remains finite.
Check the significand as well, including PC=24. The exponent adjustment
for an unmasked range exception on the register stack is 24,576.
See the [Intel SDM, volume 1, chapter 8](https://cdrdv2-public.intel.com/874240/325462-090-sdm-vol-1-2abcd-3abcd-4.pdf#page=236).

[0186](../../Patches/NP2kai/0186-ia32-x87-extract-exponent.patch) normalizes
the operand of [FXTRACT](https://www.felixcloutier.com/x86/fxtract).
For the least positive extended subnormal, expect +1 above −16445
and DE set with exceptions masked. For −0, expect −0 above −infinity
and ZE set. A separate sequence uses FSCALE and FSTP ST(1) after FXTRACT
to recover the source, checking all ten bytes.

[0187](../../Patches/NP2kai/0187-ia32-x87-real-stores.patch) preserves
the rounded result and status for [FST and FSTP](https://www.felixcloutier.com/x86/fst:fstp).
Storing 1 + 2⁻²⁴ in single precision at nearest-even gives 1 and PE.
Rounding upward gives 1 + 2⁻²³, PE and C1. Unmasking precision still
stores the rounded value. Unmasking invalid, overflow or underflow
suppresses a faulting store and keeps TOP unchanged. Test the least
subnormal in the destination format with and without UM set, too.
Raw 80-bit payloads round-trip unchanged, including signaling NaNs.

NP21/W rev108β8 also handles fractional scaling and signed zero on
extraction. Check the extremes, stack exceptions, and the destination
bytes after a suppressed store separately. These are source comparisons,
without running the NP21/W binary.

## Optional fast stores in NP2A

[0188](../../Patches/NP2kai/0188-ia32-x87-store-rounding.patch) uses the retained and discarded bits once to compute the value, PE and C1. Only normalized values with headroom for the carry qualify. The general converter handles the rest. Apply this after 0180 and 0187 for use with 0106. The preceding fixes work independently of this optimisation.

## Reproducing

```sh
Scripts/test-core-x87-ops
Scripts/test-core-x87-ops --asan
```

The [runner](../../Scripts/test-core-x87-ops) builds temporary cores with
and without the performance patches. The independent oracles use 96 decimal
digits for constants and exact integer ratios for the finite arithmetic.
The tests include all eight TOP rotations in a 94-byte save/restore and
8,192 long-significand remainder checks. Another 6,522 cases cover the
store conversion boundaries, for 24,464 programs per build. Each checks its stores
and the surrounding bytes. Hardware timing, delivery of a
pending exception to an OS, and undocumented differences between
coprocessor models are outside this test.
