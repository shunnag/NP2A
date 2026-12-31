# MIDI and SoundFonts

[NP2A](../English.md) · [All documentation](../README.md) · [日本語](../ja/midi.md)

The built-in MIDI synthesizer needs a SoundFont to supply instrument sounds. **FM sound works without one.**

## Choose a SoundFont

Open **Settings → Devices → MIDI synthesizer**.

| Choice | First use | To remove |
| --- | --- | --- |
| Standard SoundFont | Click **Download** to get `FluidR3_GM_GS.sf2`. NP2A starts using it when the download finishes. | The trash button deletes only the downloaded bank. |
| Custom SoundFont | Click **Choose…** and select an uncompressed SoundFont 2 (`.sf2`) file. | Click × to clear the choice. The file stays on your Mac. |

Click a row to select a bank. A checkmark, bank name and size identify the active one. **Switching SoundFonts needs no reset.** NP2A remembers your custom file when you switch to the standard bank. If downloading or loading fails, playback continues with the previous bank.

Both machine modes share the selection. Restore Defaults keeps it. If you agree to import the `sf2_file` path when [importing settings](settings.md#move-settings-between-machines), it applies to both machines. Use **Choose…** to grant access to an external file again.

## Troubleshoot playback

1. **Check the keyboard symbol** in the status bar. A dim icon means no bank is selected, a lamp indicates MIDI activity and a warning indicates a problem. Hover or use VoiceOver for details. Click to open Devices.
2. **If the icon is missing**, enable a board under **Settings → Devices → MIDI boards**. When a change requires a reset, Devices gives the reason and offers **Reset Now**.
3. **If a game cannot find the board**, restart the game with a SoundFont selected. The board responds only once a bank is selected. If restarting the game does not help, save your work and choose **Machine → Reset…**. The tip in Devices disappears when MIDI arrives. You can also dismiss it with ×.
4. **Check Settings → Sound → Mixer → MIDI**. The scale runs from silence at 0 through **the standard level at 64** to twice the standard gain at 128 (about +6 dB). Both mixer presets return MIDI to 64.

For stuck notes choose **Machine → MIDI Panic** to silence all ports. This also resets ports whose module is set to anything other than Automatic.

## Boards and modules

Each machine mode keeps its own boards, per-port modules and mixer levels. MIDI input, external MIDI devices and MIDI via COM ports are unavailable.

- **MPU-PC98II** has one port and is enabled by default. **S-MPU** has ports A and B. Select the I/O port and interrupt in MIDI boards. In MPU-401 mode each S-MPU port has its own synthesizer. Mute port B is checked and disabled while a SoundFont is selected.
- **Automatic** follows GM, GM2, GS and XG messages in the music. Other choices include GM, SC-55, SC-55 map (GS), SC-88, SC-88Pro, XG, MT-32 / CM-64, XGlite and XGlite Extended. They determine how program and bank numbers are interpreted until the music selects a mode. Changes reset that port and take effect immediately.
- Choose **GM2 (tone selection)** for software that selects GM2 instruments without sending GM2 System On. Bank MSB 121 selects instruments and 120 selects drum kits. If the SoundFont lacks a requested instrument variation, the synthesizer looks for the same GM program.
- **XG** sound effects can use compatible SoundFont presets in bank 125 or GS effects when both the program and name match. Leave the port on Automatic if your software sends XG System On.
- For **MT-32 / CM-64** music, select that module. NP2A uses bank 127 if available, otherwise similar GM instruments. Parts use channels 2–9 and rhythm uses channel 10. Custom instrument data sent by the software is ignored.

## Restoring playback and memory use

Save states and resume restore each port’s programs, controllers, mode and held keys. Held notes sound again with the current SoundFont. With no bank selected, port settings remain available for later. A state without MIDI information stays silent until playback resumes. A build without MIDI can still load the state.

All ports share instrument data in memory. If you change the file externally, select it again. Switching large banks briefly holds both sets of data in memory.

## Standard bank download

The standard bank comes from [Musical Artifacts item 1229](https://musical-artifacts.com/artifacts/1229). The app downloads it only on request. Launching or switching modes will never start a download. You can cancel while it is in progress.

NP2A tries [soba.dev](https://soba.dev/), [GitHub Releases](https://github.com/shunnag/NP2A/releases/tag/fluidr3-1) and [Internet Archive](https://archive.org/details/fluidr3-gm-gs) in that order. A transfer is about 134 MB, or 151 MB from the last source. NP2A checks the size and SHA-256 digest and stores the file with its [copyright and licence notice](../../Notices/FluidR3_GM_GS.txt) in `SoundFonts/` under the [app’s base directory](disks.md#roms-and-saved-files). The ⓘ button also shows the notice.
