# Arithmetic results and divide frames on the portable 16-bit CPUs

[NP2kai group 3](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i286c/i286c_f6.c)
and the [native V30 handlers](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i286c/v30patch.c)
share operand decoding but differ at the quotient limits. The flag observations
below describe the named test chips. Software cannot assume those values on
every x86 implementation.

## Short checks

| Setup | 80286 real mode | V30 native mode |
| --- | --- | --- |
| `26 F6 FB`, AX = 3C15h, BL = 88h | AL = 80h, AH = 15h | Interrupt 0, original AX, saved IP after the instruction |
| `26 F7 FB`, DX:AX = FFFF:8000h, BX = 1 | AX = 8000h, DX = 0 | Interrupt 0, original DX:AX |
| `26 F7 FB`, DX:AX = 8000:0000h, BX = FFFFh | Interrupt 0 at the first prefix | Interrupt 0 after the instruction |
| `F7 E3`, AX = BX = FFFFh | DX:AX = FFFE:0001h | Same product |
| `D4 06`, AL = 30 decimal | AX = 0500h, ZF set | Same |
| `D5 06`, AX = 0503h | AL = 33 decimal | AL = 53 decimal |

- [0172](../../Patches/NP2kai/0172-i286-group3-word-limits.patch) checks the
  segment offset before a 286 F7 memory access. Interrupt 13 can occur before
  the divider sees a value. A failing NOT or NEG must leave both bytes intact.
- [0173](../../Patches/NP2kai/0173-i286-wide-arithmetic.patch) widens
  multiplication and builds DX:AX with unsigned shifts. Check the range before
  narrowing a quotient. The [NEC manual](https://www.ceibo.com/eng/datasheets/NEC-V20-V30-Users-Manual.pdf#page=103)
  gives symmetric limits. V30 F6.7 case 247 exercises the negative byte limit.
- [0174](../../Patches/NP2kai/0174-i286-product-flags.patch) sets AF and uses
  the high product for SF, ZF and PF on the 286, including 69 and 6B.
- [0175](../../Patches/NP2kai/0175-i286-divide-restart.patch) saves the
  pre-prefix IP, original dividend and status from the final trial on a 286
  divide error. Successful division still uses the host divider. The
  [Harris N80C286 study](https://github.com/SingleStepTests/80286/blob/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642/286_DIVISION.md)
  explains the four unusual signed-byte cases. For example, AX = 63B9h
  divided by −71 leaves AX = 3980h. Only the byte anomaly is implemented.
  Its proposed word counterpart lacks a confirming recording here.
- [0176](../../Patches/NP2kai/0176-i286-ascii-adjust.patch) uses the encoded
  radix for AAM on both CPUs. Only V30 AAD ignores it. The V30 corpus lacks
  a zero-radix AAM. Its guard is a local test for vector 0 and a preserved AX.
- [0177](../../Patches/NP2kai/0177-v30-arithmetic-flags.patch) reproduces the
  [µPD70116C-8 observations](https://github.com/wickerwaka/nuV30/blob/5375b6a089eadd2562180d7b062d719948d747f2/docs/facts/undefined_flags.md).
  Signed multiplication leaves the status of doubling the low product.
  Unsigned division retains the high-half comparison. On signed division,
  distinguish an early magnitude rejection from a quotient too large for its sign.

## Reproduce

Run `Scripts/test-core-devices` for independent cases around the limits, including
every signed byte divisor. For the recorded suites use `Scripts/test-core-vectors`
with `--data out/cpu-vectors --download --strict` and one option below.
Add `--ram-bus` to compare across the whole recorded RAM map.

| Option | Conventional RAM | Test RAM | Instruction files |
| --- | ---: | ---: | --- |
| `--i286-arithmetic` | 37,397 | 100,000 | 69, 6B, D4, D5 and all F6/F7 extensions |
| `--v30-arithmetic` | 4,094 | 9,000 | Same except F6.1 and F7.1, absent from this set |

The 20,000 Intel DIV and IDIV cases include 8,504 completed divisions, 11,430
divide errors and 66 operand faults. Keep the four difficult IDIV cases.
Compare all 16 visible flag bits, the interrupt stack and memory in each build.
This test makes no claim about the time taken by the original microcode.
