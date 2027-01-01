# Native V30 PSW on register reads and interrupt entry

[Patch 0155](../../Patches/NP2kai/0155-v30-visible-flags.patch) extends
[0154](17-i286-visible-flags.md) in the portable 16-bit core of
[NP2kai](https://github.com/AZO234/NP2kai/tree/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/i286c).
It is independent of single stepping and interrupt timing.

## Reproduction

In native mode, clear TF, IF, DF and OF, set up a writable stack and
install a handler that leaves the interrupt frame intact. Execute
`MOV AH,28h`, `SAHF`, `LAHF`, `PUSHF`, then `INT 3`. Inspect the saved
words before the handler executes.

| Read at handler entry | Through 0154 | With 0155 |
| --- | ---: | ---: |
| AH | 2Ah | 02h |
| Previous PUSHF at SS:SP+6 | F02Ah | F002h |
| Interrupt PSW at SS:SP+4 | 002Ah | F002h |

`SAHF` copies two spare bits into the internal flags byte. `LAHF`
keeps them. The V30-specific `PUSHF` inserts the high nibble, while
the common interrupt path discards it. Arithmetic can also clear bit 1.

## Evidence and scope

The [NEC instruction description](https://www.ardent-tool.com/CPU/docs/NEC/V20-V30/v_series.pdf#page=109)
defines the five status bits and leaves AH bits 1, 3 and 5 undefined
on readback. The values here target the recorded µPD70116C-8 in
[native mode](https://github.com/wickerwaka/nuV30/blob/5375b6a089eadd2562180d7b062d719948d747f2/tests/v30/v0.1/README.md).
This change does not implement 8080 mode.

The [capture tool](https://github.com/wickerwaka/nuV30/blob/5375b6a089eadd2562180d7b062d719948d747f2/sw/emit_suite.py#L2207-L2242)
filters implausible PSW samples. For vectored interrupts it derives the
final PSW from the stacked word by clearing IF and TF. Count that as
one observation. Check the stack bytes directly, including the 263
taken INTO cases. Check the other 237 INTO cases for fall-through.
The two external-event files identify only the first NOP. The CPU
consumed one to three NOPs before taking the interrupt. We count
first-byte queue reads before INTA or the first stack write, replay
that many instructions, then check the saved IP along with the other
stack bytes. Of 400 cases, 89 executed one NOP, 228 executed two
and 83 executed three. This checks entry state without measuring
when a pin is sampled.

## Integration

Apply `(value & 0x0fd5) | 0xf002` at native V30 readback. Preserve
the existing OF latch when loading a word. Keep the 80286 high bits
clear. When updating from [NP21/W rev108β8](https://simk98.github.io/np21w/download.html),
review the common SAHF, LAHF and IRET handlers as well as the dedicated
V30 PUSHF and POPF. Kai also has dedicated SAHF and LAHF handlers and
a conditional V30 IRET. If the common macros replace 0154, reapply only
the remaining V30 work and verify both interrupt entry paths.

## Verification

```sh
Scripts/test-patch-order 0155
Scripts/review-np21w --simulate 0154 0155
Scripts/test-core-devices
Scripts/test-core-vectors --v30-flags --data out/cpu-vectors --download --strict
Scripts/test-core-vectors --v30-flags --ram-bus --data out/cpu-vectors --strict
Scripts/test-core-vectors --i286-flags --ram-bus --data out/cpu-vectors --download --strict
```

The [device check](../../Tests/CoreBench/Devices/flags.inc) covers
all 256 AH values, 2,048 native inputs with TF clear for each of POPF
and IRET, and an arithmetic overflow followed by an external interrupt.
The separate recording check compares all 16 visible flag bits, general
and segment registers, IP and memory. Only the temporary test core maps
the entire 20-bit address space to RAM.

With the same runner on both revisions, 2,035 of the 4,400 V30
recordings differed before 0155 and none differed after it. The
conventional mapping also matched its 1,896 applicable cases. The
recorded POPF and IRET inputs never set the two spare bits. The device
check varies those bits independently. All 25,000 80286 flag records
still matched on the RAM bus, including the 9,711 cases also checked
with the normal memory map.
