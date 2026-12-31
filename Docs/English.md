# NP2A

<img src="images/np2a.png" align="right" width="96" height="96" alt="">

[日本語](../README.md) · [User guide](en/guide.md) · [Build](en/build.md) · [Docs](README.md) · [NP2A-RS experimental branch](https://github.com/shunnag/NP2A/tree/NP2A-RS)

NP2A is a **PC-9801 and PC-9821 emulator for Mac** based on [NP2kai](https://github.com/AZO234/NP2kai).
Switch between the two machines in the app. Each remembers its own disks and save states.

## Install

Use a **Mac with Apple silicon and macOS 27.3 or later**. Download `NP2A-….zip` from the [latest release](https://github.com/shunnag/NP2A/releases/latest), unzip it and move `NP2A.app` to Applications.

The official app uses ymfm-fix and [updates automatically](en/settings.md#software-update). Choose **NP2A → Check for Updates…** to check manually.

To use fmgen, follow the [step-by-step build and setup guide](en/fmgen.md). The fmgen edition is source-only and has no automatic updater.

## Boot your PC-98

NP2A starts with its built-in BIOS and 16-dot font. Choose [external ROM images](en/disks.md#roms-and-saved-files) in Settings → General. **No ROMs, operating systems or disk images are included.**
Have a copy of your own bootable disk image ready.

1. NP2A starts in PC-9821 mode. For a PC-9801, choose **Machine → Machine Mode**.
2. Drop a bootable floppy image on **FDD1** in the toolbar or open a bootable hard disk image with **⌘O**.
3. Choose **Machine → Reset…** (**⌥⌘R**) to boot from the disk.

Press **⇧⌘M** to return the mouse to the Mac. **Help → NP2A Help** (⇧⌘/) also covers the basics offline.

[Disks and ROMs](en/disks.md) · [Modes and settings](en/settings.md) · [FM synthesis](en/sound.md) · [MIDI and SoundFonts](en/midi.md)

## Acknowledgements and licence

The [NP2A version](en/build.md#reading-the-version) credits the Neko Project II base, the [NP21/W](https://github.com/SimK98/np21w) revision and the date of the NP2kai snapshot.

Code written for NP2A is covered by the [MIT licence](../LICENSE).
See the [third-party notices](../THIRD-PARTY-NOTICES.md) for the included components and optional SoundFont.
