# Machine modes and settings

[NP2A](../English.md) · [All documentation](../README.md) · [日本語](../ja/settings.md)

## Switch between PC-9821 and PC-9801

Choose **Machine → Machine Mode** or **Settings → Machine → Machine Mode**. The default is PC-9821. Look at the right end of the status bar for the current mode, or the window subtitle when the bar is hidden.

**Save your work on the PC-98 before switching.** After confirmation NP2A stops the running machine and starts the other one. Unsaved work is lost. Even with Resume enabled, switching does not automatically save the current session. [Save a state](guide.md#save-a-session) first if you want to return to it.

| Feature | PC-9821 | PC-9801 |
| --- | --- | --- |
| CPU | 32-bit, IA-32 core | Intel 80286 or NEC V30, i286 core |
| Internal drives | IDE #0–3 shared by hard disks and CD-ROM drives | SASI #0–1 for hard disks |
| SCSI | #0–3 | #0–3 |
| 1.44 MB floppies | Always enabled | Optional in Drives, off by default |
| FPU, PCI and PEGC | Available | Unavailable |

PC-9801 supports up to 13 MB of extended memory. Choosing PC-9801VX as the compatibility model leaves the machine mode unchanged.

NP2A switches without relaunching and remembers your choice. If the new machine fails to start, the alert offers to return to the previous one. NP2A identifies states and settings for the other machine before loading. It leaves the other machine’s resume record in place.

## Which settings change?

Press **⌘,** to open Settings. Look at the symbol in each section heading. Hover over a symbol or setting for details.

| Indicator | Applies to | Examples |
| --- | --- | --- |
| Two displays, Shared | Both machines | Output volume, mute, Capture on Click, [seamless mouse](guide.md#seamless-mouse-in-windows-2000), SoundFont, ROM folder |
| One display and the current machine name | This machine only | CPU, disks, FM and MIDI mixer levels, MIDI boards, shared Mac folder and permissions |
| Lock and a machine name | Available on the named machine | IDE on PC-9821, graphics charger on PC-9801 |

For example, to lower MIDI volume on just the PC-9801 while using the same SoundFont for both machines, switch to PC-9801 and adjust **Sound → Mixer → MIDI**.

<details>
<summary>Compare Shared and PC-9821 settings in the Devices pane</summary>

<img src="../images/devices-en.png" width="580" alt="Two displays and Shared mark the MIDI synthesizer. One display and PC-9821 mark the MIDI boards below.">

</details>

On first use, PC-9801 inherits the PC-9821 font file, its enable switch and its access permission, MIDI module choices, MIDI volume and board enable switches. They are independent from then on. Folder sharing starts unconfigured.

## Find a setting

| Pane | Main controls |
| --- | --- |
| General | Pause or mute in the background, pause when minimised, reset confirmation, resume, [ROM detection, image switches and font file](disks.md#roms-and-saved-files) |
| Machine | Mode, compatibility model, CPU, clock and multiplier, FPU, memory, ITF, memory check, I/O ports, calendar and PCI |
| Display | Filter, aspect ratio, integer scaling in full screen, scanlines, LCD mode, vertical sync, raster palettes, graphics chips, memory waits and window accelerator |
| Sound | Output, board and jumpers, [FM synthesis](sound.md), mixer, beep, sample rate and buffer |
| Drives | [IDE, SASI, SCSI, CD-ROM, floppies, creating and restoring images](disks.md) |
| Input | [Keyboard layout, key locks, mouse and game controllers](guide.md#mouse) |
| Devices | [MIDI boards, modules and SoundFont](midi.md), PC-9861K and [Mac folder sharing](disks.md#share-a-mac-folder) |
| Advanced | DIP and memory switches, BIOS, CPUID, key repeat, GP-IB and raw values behind other settings |

**Sound → Board Options…** shows the effective value when the core overrides a choice. Look for notes about boards sharing an I/O port, interrupt or DMA channel.

PX1 and PX2 use all the displayed sound ports simultaneously. Restoring board defaults keeps the port and channel reversal choices for other boards. Selecting fmgen disables the VR controls and preserves their values.

In **Advanced**, search by name, description, INI key, Shared, PC-9801 or PC-9821. Each row’s tooltip explains the default and when the change takes effect. This pane also includes Do not save machine settings (`READONLY`) and Allow large hard disk images (`MAKELHDD`).

Both machines default to ymfm-fix. Builds with fmgen show an engine selector in Sound for boards with OPN chips. Choose the engine separately for each machine and reset to apply.

## Base clock and multiplier

**For PC-9821, choose 2.4576 MHz and adjust speed with the multiplier.** The base clock also sets the timer frequency seen by software. [The 5 and 10 MHz families use 2.4576 MHz, and the 8 MHz family uses 1.9968 MHz](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=132). [PC-9801 models vary](https://www.nisoc.or.jp/~karl/freebsd-pc98/serial.html).

Change these values under Settings → Machine, then reset the machine. To try a speed close to 200 MHz, use 2.4576 MHz × 82 for 201.52 MHz. If sound breaks up or animation flickers, try a lower multiplier first. Some programs depend on the timing of screen updates.

The effective multiplier is limited to 1747 at 2.4576 MHz and 2048 at 1.9968 MHz. If a setting in Advanced exceeds that limit, NP2A keeps the requested value and shows the effective multiplier and frequency next to CPU Clock.

## Software Update

In the [official release](https://github.com/shunnag/NP2A/releases/latest), choose **NP2A → Check for Updates…** for a manual check. Both machines share **Settings → General → Software Update**.

The update window shows the main changes. Choose **Full release notes on GitHub** for details. If you’re up to date, **Version History** opens the [release list](https://github.com/shunnag/NP2A/releases).

- **Automatically check for updates** lets Sparkle check GitHub Releases periodically. Manual checks still work when this is off.
- **Download updates and install on quit** normally applies a downloaded update the next time you quit NP2A. Follow any prompts for authorisation. Turn this off to choose when to download.

Both options start enabled. Save your work in the guest before choosing to update immediately. If you have previously used a locally signed copy on the same Mac, [macOS may ask for permission to access the container](https://developer.apple.com/documentation/security/accessing-files-from-the-macos-app-sandbox).

Local builds, including the [fmgen edition](fmgen.md), omit both the update command and the settings. Rebuild from source to update.

## Apply changes and restore defaults

Volume, display presentation, scanlines, LCD mode and keyboard locks change immediately. When a change needs a reset, the relevant pane offers **Reset Now**. Save your work first.

- **Restore Defaults** offers Shared, the current machine or Entire Pane where both scopes are present. The other machine’s settings, locked rows, disk images, recent items, ROMs and SoundFont stay intact.
- NP2A asks before restoring a whole pane or a setting that requires a reset. Advanced always asks. If another pane owns a setting shown in Advanced, restore it there. Option sheets have their own restore buttons.
- On PC-9801, SW3-8 selects the CPU. Restoring the DIP switches also returns the CPU to 80286.

Earlier builds could run the 80286 after a reset even with V30 selected. With [the fix](../../Patches/NP2kai/0011-i286-preserve-v30-on-reset.patch), the machine boots with the selected CPU. A state resumes with the CPU saved in it. To use V30 after loading an older state, save your work, check the CPU setting and reset.

## Move settings between machines

While a machine is running, choose **File → Export Settings…** or **Import Settings…**. NP2A reads `.ini` and `.npcfg` files from NP2A and NP2kai for Windows in UTF-8, UTF-16 with a BOM or Shift_JIS.

| Mode | NP2A | NP2kai for Windows |
| --- | --- | --- |
| PC-9821 | `[NP2A]` | `[NekoProject21]` |
| PC-9801 | `[NP2A.PC9801]` | `[NekoProjectII]` |

- Export saves the current machine’s settings, **including paths to files and shared folders**. Review them before sharing. Hidden settings, the mode selection and app preferences such as keyboard layout are omitted.
- If the file contains settings only for the other machine, NP2A offers to switch. Paths are imported only with your consent. Choose the shared folder again in Devices. The SoundFont path applies to both modes.
- NP2A lists rejected values and leaves the original settings intact. It skips hidden and unknown keys. Windows keys `Joy1_btn`, `Joy1POVC` and `e_resume` set button mapping, D-pad behaviour and resume.

[File locations](disks.md#roms-and-saved-files) · [Settings map](../settings-map.tsv) · [Menu map](../menu-map.tsv)

## Unavailable features

Settings dims controls for features unavailable in this build.

- **Devices** — MIDI input, external MIDI devices, Mac connections for COM1–3 and the printer, networking (LGY-98) and physical CD drives are unavailable. The guest can see a PC-9861K but cannot communicate with the Mac through it.
- **Sound and input** — Relay and floppy seek sounds, JastSound, pasting kanji and listing nearby floppy images are unavailable.
- **Mode and build options** — PC-9821 fixes `GRCG_EGC` and `color16b`. The FPU uses Berkeley SoftFloat. DOSBox FPU options are unavailable. Builds without Sound Blaster 16 disable those board choices.
