# Let a front end select external ROMs by device

## Why a directory setting is insufficient

Two machines can share the same ROM directory and need different behaviour. For example, an N88-BASIC session may need the original system BIOS. A Windows installation may need the standard emulated IDE BIOS even when the directory contains a dump. Selecting another font in the UI is also insufficient when a default filename will be tried next.

The [NP21/W FAQ](https://simk98.github.io/np21w/faq.html) explains the N88-BASIC case, the lack of an external ITF requirement, automatic font generation and the risks of a model-specific IDE BIOS. It does not prescribe a default for every expansion board. The [NP2A settings](../en/disks.md) are a front-end choice.

## Small interface for review

[0147](../../Patches/NP2kai/0147-optional-external-roms.patch) calls an optional `ROM_ENABLED(kind)` macro at each loader. A port may define it in its own [dosio.h](../../Sources/NP2Core/port/include/dosio.h). The port stores the choices separately from the core configuration. No file name is blocked in the file API and the patch adds no fields to saved devices. A build without the macro keeps the old lookup policy.

| Group | Where to check | What to observe when disabled |
| --- | --- | --- |
| FONT | `font_load` | Both an explicit path and the automatic probes are skipped. Leave the generated fallback available. |
| SOUND | `loadsoundrom` | Skip the model-specific lookup and the generic sound ROM. Keep the sound board selected. |
| SCSI | `scsiio_reset` | Take the existing no-file branch with a SCSI target present. |
| GPIB | `gpibio_reset` | Do not open the file even with bit 5 set in memory switch 4. |
| PCI | `pcidev_basereset` | Skip both `pci.rom` and `bank0.bin`. Inspect the loaded image name and buffer separately from the guest's bank selection. |

System and IDE BIOS already have controls. The system switch must allow external firmware before the IDE switch can take effect. Keep existing model, geometry and address checks. Snapshot restore and hardware reset have different semantics. Check the new settings after reset.

## Reproduction without original firmware

1. Start from the NP2kai revision in the [application table](../../Patches/NP2kai/review.md). Apply [0146](10-gpib-reset.md) before 0147. It also works as a separate handle-lifetime fix.
2. In a private directory create [synthetic images](../../Scripts/test-core-devices). Reset with the corresponding device present. Stop before executing any of the images.
3. Inspect the selected bytes and file names, switch off one group at a time, and compare with a clean directory. Repeat with the other aliases present and with the controller disabled. Check the port's setting persistence independently.
4. On NP2A run `Scripts/test-core-devices` for the [reset checks](../../Tests/CoreBench/Devices/rom.inc). The [Swift tests](../../Tests/NP2KitTests/AudioRateTests.swift) also exercise sound ROM lookup. Run [the font boot test](../../Scripts/test-font) with each core to check display output.

These checks separate loading an image from running original firmware. They cannot demonstrate compatibility with a particular physical board.

## Optional loader notifications

[0152](../../Patches/NP2kai/0152-optional-rom-load-events.patch) reports accepted reads where the loader already knows their length and destination. Test it after 0146, 0147, 0148 and 0149 with `Scripts/test-patch-order 0152`. A port can define `ROM_LOAD_EVENT(kind)` in its own `dosio.h`. Leaving it undefined introduces no calls. No fields are added to PCCORE, NP2CFG or the state file.

- Clear BIOS, IDE, SOUND, SCSI, GPIB and PCI on RESET. Set a group only on its success event. A short primary sound image can still be followed by a successful generic one. SCSI accepts variable lengths.
- Track FONT and FONT_NONE independently. Font loading precedes the device reset at startup. A guest reset can keep the font. Sample the mask before generating missing banks so that a built-in fallback alone does not count as an external font.
- Suppress the report after a state restore until reset. Pending settings, files present on disk and the active bank at a particular address answer different questions.

Compare the events with the [reset and bank tests](../../Tests/NP2KitTests/ExternalROMTests.swift) and the [font framebuffer test](../../Tests/NP2KitTests/AudioRateTests.swift). The public report carries only group flags. No dumped bytes or file paths cross this interface.
