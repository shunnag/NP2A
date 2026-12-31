# Disks and ROMs

[NP2A](../English.md) · [All documentation](../README.md) · [日本語](../ja/disks.md)

## Open an image

For a first boot, see the [user guide](guide.md). Use **Drives** to change disks. Each entry shows the current filename.

| Action | Where |
| --- | --- |
| Let NP2A choose a drive | **File → Open Disk Image…** (⌘O), Finder or a drop on the window |
| Swap or write-protect floppies | **Drives → FDD1** through **FDD4**. You can also drop files on FDD1 and FDD2 in the toolbar. |
| Attach or remove a hard disk | **Drives → Hard Disk** and the desired unit. Changes take effect at the next reset. |
| Change a CD-ROM | In PC-9821 mode, **Drives → CD-ROM** and the desired IDE unit |
| Change the drive configuration | **Drives → Drive Settings…** or **Settings → Drives** |

Automatic selection uses the first empty floppy drive or a compatible hard disk slot. If you open several hard disks together, NP2A lists any files that could not be assigned a slot.

**Open Recent** asks before opening an image used only in the other mode. If you open it in the current mode too, either mode can open it without asking again. Opening a CD-ROM from PC-9801 mode requires switching to PC-9821.

## Formats and connections

| Type | Connection | Formats you can open |
| --- | --- | --- |
| Floppy | FDD1–4 in either mode | D88 family, FDI, DCP, DCU, NFD, VFDD and raw formats such as HDM, XDF and IMG |
| Hard disk | IDE #0–3 on PC-9821, SASI #0–1 on PC-9801 | NHD, HDI, VHD, THD, SLH |
| Hard disk | SCSI #0–3 in either mode | NHD, HDI, VHD, HDD, HDN, HDS |
| CD-ROM | An IDE unit on PC-9821 | ISO, CUE, CCD, CDM, MDS, NRG |

See the [full list of file extensions](../../Sources/NP2Kit/Library/DiskImageKind.swift). For 1.44 MB floppies on PC-9801, enable support in **Settings → Drives** and reset.

### Create a blank disk

Press ⌘N for **New Disk Image…**. New images contain no operating system.

- Create D88 (2HD or 2DD) or raw (2HD or 1.44 MB) floppies.
- Create NHD, HDI, THD or Virtual98 `.hdd` hard disks. You can open existing Virtual PC `.vhd` files, a separate format.
- HDI supports up to 4,112 MB. Enabling large hard disk images in **Settings → Advanced** allows NHD images up to 130,558 MB.
- New HDI and NHD images normally include a boot loader. Choose **Leave the boot sector empty** to let the guest installer write its own. The choice applies only to the new image.

### Prepare for Windows 2000 for PC-9800

**Keep the PCI bus setting used during Windows setup.** Turning it on in **Machine** after installing with PCI off can leave Windows unable to reach the boot disk and cause `STOP 0x0000007B`. If the disk booted before this change, restore the previous bus setting and boot from disk. The PCI BIOS switch in **General** only controls use of the external image. It leaves the bus and Windows drivers unchanged.

1. In PC-9821 mode, enable **Settings → Machine → Start-up → Always use 16-bit I/O port addressing** and reset. This prevents unintended resets during device detection. Restore the previous setting if older software needs it.
2. Create a new HDI or NHD with **Leave the boot sector empty** selected. Disconnect other hard disks to avoid selecting one by mistake.
3. Attach the new disk and CD-ROM to IDE. Use copies of `CDBOOT1.IMG` through `CDBOOT4.IMG` from `BOOTDISK/NEC98` on the PC-9800 CD in FDD1 in order.
4. When Setup asks to initialise the disk, **confirm it contains no data you need** before pressing I. Insert setup disk 1 again when prompted to restart.

### Configure CD-ROM and IDE

Under **Settings → Drives → Internal drives**, set each of the four PC-9821 IDE units to None, Hard Disk or CD-ROM. If IDE is disabled, clear SW2-6 under **Advanced → DIP switches** and reset.

- After changing the unit type you can still use the original CD-ROM drive until reset. A pause symbol marks a retained image. Switch back to Hard Disk to use it again.
- Open ISO directly. If CUE, CCD, CDM or MDS needs another file, click **Choose Track File…** and select the matching BIN, IMG, MDF or other track file. NP2A remembers read access.
- The guest sees an empty drive briefly during an exchange. A save state records the incoming disc even during that interval. Eject cancels the change.
- If you remove the CD-ROM toolbar control, the drive appears under its IDE unit in the Hard Disk toolbar menu.

## If a disk is missing

Each mode remembers its disks and floppy write protection. Floppies go back in before execution starts when **Settings → Drives → Insert floppy disks again at launch** is on or you resume a session.

- Open a drive marked with a warning to see why. Select the file again if it moved or came from imported settings and NP2A has no access yet.
- If a hard disk fails to open at reset, check the slot and filename in the alert. Choose the file again or remove the disk.
- A save state refers to disk images by path. Put the file back in its original location. Back up disk contents separately.

## ROMs and saved files

NP2A starts with its built-in BIOS and **NP2A Dot 16**. To use images from your own PC-98, follow these steps.

1. Choose **Help → Show ROM Folder in Finder** and add the files to this shared directory.
2. In **Settings → General**, click **Check Again** and choose the images for this machine. When a file in the shared folder is too small, the warning gives its byte count and the minimum. Loading also depends on the hardware and the format of the image.
3. Save your work in the guest and reset the machine. Switching an image off leaves the file in place. Restoring a saved state brings back the memory from that state.

On case-sensitive volumes the ROM folder also accepts a single case variant such as `BIOS.ROM` or `FONT.rom` when no standard spelling is present. If several variants match, General shows a warning and the core skips that name. Rename your preferred file to the spelling in the table. The font loaders also accept `FONT.BMP` and `FONT.ROM` as standard names. NP2A never renames files for you.

**Loaded at reset** marks a group whose files the core actually used. A font can supply just some character banks. **Not loaded at reset** can mean that the hardware was inactive, or that a file was too short and there was no usable fallback. These indicators do not validate the contents of the dump or track the bank currently visible to the guest.

**Check Again** scans the folder. After changing a file or a switch, reset to see the new result. Saved states have no record of the original files, so restoring one hides these indicators until the next reset.

The [NP21/W FAQ](https://simk98.github.io/np21w/faq.html) informed the defaults for new settings. Existing saved values are respected.

| General setting | Default | File and use |
| --- | --- | --- |
| System BIOS | Off | Use `bios.rom` for N88-BASIC and software that checks for an original BIOS. This is also `USE_BIOS` in Advanced. |
| IDE BIOS | Off | PC-9821 only. These images are model-specific, so the built-in BIOS is recommended. Also requires the system BIOS switch. The search order is `ide.rom`, `d8000.rom`, `bank3.bin`, `bios9821.rom`. |
| Sound BIOS | On | Checks for the board-specific image such as `sound86.rom` before `sound.rom`. Check the board's own ROM switch too. |
| SCSI BIOS | On | Uses `scsi.rom` when SCSI is active. |
| GP-IB BIOS | On | Requires `gpib.rom` and bit 5 of memory switch 4. There is no connection to GP-IB devices. |
| PCI BIOS | On | Enable the PCI bus in **Machine** on PC-9821. NP2A looks for `pci.rom`, then `bank0.bin`. BIOS32 has a separate switch. |
| Font | On | Use `font.rom` for software that relies on the original glyphs. Turning this off skips external font files, including the selected file. |

The SCSI, GP-IB and PCI switches leave hardware selection unchanged. The optional IDE geometry check is in **Drives → IDE Options**. It selects the built-in IDE BIOS if a hard disk has a geometry other than 8 heads and 17 sectors.

NP2A reads 96 KiB for the system BIOS, 16 KiB for sound, 8 KiB each for IDE and GP-IB, and 32 KiB for PCI. A short read leaves no partial image in guest memory. IDE and PCI stop at the first file they can open, even when it is short. SCSI accepts variable lengths as before. Padding a damaged file with zeros cannot restore its contents.

When the guest sets bits 1 and 0 of port 063Ch to 01, D8000h–DBFFFh shows the first 16 KiB of the PCI image. The normal mapping is the IDE area. Model-specific RAM shadowing and C-bus PnP selection remain unimplemented. See [the hardware evidence and scope](../upstream-reports/14-pci-rom-window.md).

ITF is built in. Change the start-up test in **Machine**. Neither `itf.rom` nor a separate PC-9801 `sasi.rom` is loaded. The YM2608 rhythm samples (`2608_*.wav`) are independent of the sound BIOS.

### Font priority

The file chosen under **General → Font** takes priority. Missing groups of characters are filled from `font.bmp`, `font.rom` and PC-88 font files in that order. For the original PC-98 glyphs, choose **Use the ROM Folder** and check that a `font.bmp` in the same folder does not take precedence.

Without external files, the [built-in font based on DotGothic16](../../THIRD-PARTY-NOTICES.md#np2a-dot-16-dotgothic16-sil-open-font-license-11) uses 8×16 and 16×16 cells. The glyphs differ from the original hardware. Enter an installed macOS font name in **Advanced** (`fontface`) to override the full-width fallback. Clear it to return to the built-in font. Older `font.tmp` files are ignored and can stay in place.

The base directory is inside the app container.

```text
~/Library/Containers/io.github.shunnag.NP2A/Data/Library/Application Support/NP2A/
```

For the [fmgen edition](fmgen.md), replace `io.github.shunnag.NP2A` with `io.github.shunnag.NP2A.fmgen`. The two editions keep settings, slots and resume data separate.

| Data | PC-9821 | PC-9801 |
| --- | --- | --- |
| ROMs | `ROMs/` | Same folder |
| Section in `np2a.ini` | `[NP2A]` | `[NP2A.PC9801]` |
| Save slots 1–10 | `States/slot1.np2s` and so on | `States/slot1.pc9801.np2s` and so on |
| Resume state and record | `States/resume.np2s`, `States/resume.json` | `States/resume.pc9801.np2s`, `States/resume.pc9801.json` |

## Share a Mac folder

1. Choose a folder in **Settings → Devices → Mac folder sharing**.
2. Grant the required read, write and delete permissions, then reset.
3. Run the Hostdrv driver (`HOSTDRV.COM`) on the PC-98. The driver is in NP2kai’s `np2tool` and is distributed separately from NP2A.

Each mode keeps its own folder and permissions. The guest can change real Mac files, so start with a dedicated read-only folder. NP2A tracks moves. If it loses the folder it displays a notice and disables sharing. A path typed into `np2a.ini` still needs to be selected in Settings.

Automated tests cover saving and restoring settings and listing 8.3 filenames through the core. They do not cover mounting through the guest driver or enforcing each permission.
