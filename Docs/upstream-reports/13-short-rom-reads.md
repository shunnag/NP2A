# Short ROM reads leave part of the external image in guest memory

## Reproducer

[NP2kai 5939e0c](https://github.com/AZO234/NP2kai/tree/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7) reads several fixed-size images directly into the memory they may later occupy. The length check comes after this write. The fallback often installs only a small stub or leaves a board disabled. Bytes outside the stub can therefore depend on a file that failed the check.

Start with an empty temporary folder. For each row enable only the required hardware and settings. Reset without executing any guest instruction and record the whole window. Create a file filled with `67h`, one byte shorter than the indicated size. Reset again and compare the entire region. Repeat with an empty file, one byte, half the required size, a complete image and one extra byte.

| Loader | File | Bytes read | Example address | Prerequisite |
| --- | --- | ---: | --- | --- |
| `bios/bios.c` | `bios.rom` | 98,304 | E8000h | Enable external system BIOS |
| `sound/soundrom.c` | `sound86.rom` | 16,384 | CC000h | PC-9801-86 with its ROM enabled, no generic file |
| `cbus/gpibio.c` | `gpib.rom` | 8,192 | D4000h | Memory switch 4, bit 5 set |
| `cbus/ideio.c` | `ide.rom` | 8,192 | D8000h | PC-9821, both BIOS switches on, compatible geometry |

On the NP2A build 19 baseline the one-byte-short comparison differed on both CPU cores for the first three rows and on PC-9821 for the last. The [test](../../Tests/NP2KitTests/ExternalROMTests.swift) also supplies a complete `sound.rom` after a short board-specific image. Confirm that the generic image wins.

## Proposed fix

[0149](../../Patches/NP2kai/0149-rom-complete-read.patch) allocates temporary storage after a successful open and copies the requested region only after a complete read. Allocation failure follows the existing no-image branch. Each handle and allocation has a matching release. The temporary allocation is at most 96 KiB and is needed only during loading. Larger dumps continue to work.

Keep the [GP-IB close fix](10-gpib-reset.md) first. The [front-end hook](11-select-roms.md) supplies diff context in the sound loader. A port can omit the hook and adjust that context. The [table](../../Patches/NP2kai/review.md) lists the sequence tested here.

The SCSI loader in both NP2kai and NP21/W rev108β8 reads up to 16 KiB into its own zeroed buffer, accepting shorter non-empty files. Preserve that policy. Test 4, 8 and 16 KiB inputs, both banks via ports 0CC0h and 0CC2h, and the empty-file and disabled cases separately.

Run `swift test -c release --filter ExternalROMTests` in NP2A. All files are synthetic. The test does not execute code from the images or assess firmware compatibility.
