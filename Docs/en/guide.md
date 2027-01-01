# Using NP2A

[NP2A](../English.md) · [All documentation](../README.md) · [日本語](../ja/guide.md)

On this branch, [build NP2A-RS](../English.md#try-it-on-a-mac). For the mainline app, see [installation](https://github.com/shunnag/NP2A/blob/v0.86.104.260905.22/Docs/English.md#install) or [building with fmgen](fmgen.md). **Help → NP2A Help** (⇧⌘/) covers the basics offline.

## Boot from a disk

1. Choose **Machine → Machine Mode** to match the software you want to run. The default is PC-9821. See [how switching modes works](settings.md).
2. Drop a bootable floppy image on FDD1 in the toolbar, or press ⌘O to open a bootable hard disk image.
3. Choose **Machine → Reset…** (⌥⌘R). If NP2A offers a reset after you attach a hard disk, you can accept it there.

A new blank disk contains no operating system. Some software writes to disk, so work with copies of valuable images.

## Common actions

| Action | Shortcut |
| --- | --- |
| Open a disk image / create a blank image | ⌘O / ⌘N |
| Pause or resume | ⌥⌘P |
| Reset the machine | ⌥⌘R |
| Capture or release the mouse | ⇧⌘M |
| Open Settings | ⌘, |
| Copy the screen / save a screenshot | ⌥⌘C / ⇧⌘S |
| Paste ASCII text as keystrokes | ⌥⌘V |
| Actual, double or triple size | ⌘1, ⌘2, ⌘3 |
| Fit to screen / toggle the status bar | ⌘0 / ⌘/ |

Choose **Machine → Speed** for Normal, Fast forward until a key or click, or No Wait. Fast forward mutes playback temporarily. A guest key or a click in the display returns to normal speed. The guest receives that first key. No Wait continues across input. **Settings → General** controls whether NP2A asks before resetting.

## Mouse

The pointer button at the top right of the toolbar toggles **Capture on Click**.

- A **pointer with rays** means clicking the display gives control of the mouse to the PC-98. This is the default.
- A **plain pointer** means clicking only focuses the display. Press ⇧⌘M when you want to capture the mouse.
- A **pointer with motion lines** means the seamless mouse is enabled. Move into the picture to point at the same location in the guest.

Use **⇧⌘M** to release the mouse in either case. Switching apps also releases it. Customize Toolbar lets you add a separate Capture Mouse button for manual control.

Both machines share this setting. **Settings → Input** has the same switch, plus pointer speed and scroll wheel actions. Choose between no action, volume, mouse speed, arrow keys and ROLL UP/DOWN. You can set a separate action for scrolling with Control or Shift held.

### Seamless mouse in Windows 2000

Use a Windows 2000 installation set up for the standard single CPU. A disk set up for two CPUs in NP2A-RS still requires an APIC with one CPU. [Boot that disk in RS](../RS/windows2000.md#2-cpuでインストールした後に1-cpuで起動する) with APIC enabled.

1. Shut down Windows and duplicate the virtual hard disk. Try the driver on the copy first.
2. Get the seamless mouse driver for WinNT (npmouse) from the [NP21/W downloads](https://simk98.github.io/np21w/download.html). In Windows 2000, open the supplied disk and run `W2K\INSTALL.BAT`. Follow the included instructions and restart Windows.
3. In **Settings → Input**, enable **Seamless mouse when capture is off**. The toolbar button can temporarily switch back to Capture on Click without losing this choice.

Leaving the image or switching apps releases the buttons and stops position updates. For games that use relative movement, capture the mouse with ⇧⌘M. To remove the driver, turn off seamless mode, run `W2K\UNINST.BAT` in Windows 2000 and restart it.

## Keyboard and controllers

NP2A maps keys by position. It detects JIS, ANSI and ISO layouts automatically, or you can choose one in **Settings → Input**.

| Mac | PC-98 |
| --- | --- |
| Option / Control | GRPH / CTRL |
| F11–F15 | vf1–vf5 |
| 英数 / かな | NFER / XFER. On ANSI and ISO, you can use left and right Command. |
| Page Up / Page Down | ROLL UP / ROLL DOWN, optionally reversed |
| Caps Lock | CAPS. Choose **Machine → Kana Lock** for カナ. |

- **Machine → Send Key** sends STOP, COPY, HELP, `_` (SHIFT and ろ) and other special keys. In Windows 2000, CTRL+SHIFT+ESC opens Task Manager and CTRL+GRPH+DEL opens Windows Security. Use Reset to restart a machine with the built-in BIOS.
- **Settings → Input → F12 key** offers vf2, COPY, STOP, keypad `=` or `,`, user keys 1 and 2 (76h and 77h), mouse capture and No Wait (hold or toggle). The hold action ends when the display loses focus.
- **Machine → Keyboard Mode** lets keys act as joystick 1 or 2. You can also latch SHIFT, CTRL and GRPH. Only right Shift (7Dh) latches.
- A game controller drives the joystick port by default. Use **Settings → Input → Button Mapping…** to choose triggers, rapid fire and D-pad support. A and B default to triggers 1 and 2, X and Y to their rapid-fire equivalents. The left stick is always available.
- In keyboard mode the directions act as arrow keys, and A, B, X and Y send SPACE, RETURN, ESC and SHIFT respectively. A key held on both the keyboard and the controller stays down until you release both.

## Save a session

Choose **Machine → Save State** and pick a slot. Restore it with **Machine → Load State**. Each machine has ten slots.

**Save states do not contain disk data.** Keep your [disk images](disks.md) in place and back them up separately. Loading a state cannot undo writes made to a disk after the save.

Enable **Settings → General → Resume the machine where it stopped** to continue from the previous session. This is off by default. NP2A discards the resume record once used. If it cannot restore the record, it displays a notice and starts normally. Settings waiting for a reset remain pending.

**Updating from build 16 or earlier** — If you use PCI on PC-9821, turn off automatic resume and shut down the guest OS before updating. Boot from disk afterwards. An older state may retain the old PCI configuration.

## Display and status bar

Use the toolbar to swap disks and adjust the volume. Resizing the window preserves the picture’s aspect ratio.

- The left side of the status bar shows notices, pause, fast forward, No Wait and pending resets. Warnings stay for about ten seconds. Hover for the full text. VoiceOver reads notices aloud.
- The right side shows drives, speed, frame rate, audio, [MIDI](midi.md), key locks, mouse capture and the current machine. A drive lamp lights for five frames (about 90 ms) on each access. Hover over the hard disk lamp for the list of images.
- FDD3 and FDD4 appear when occupied, and CD-ROM appears when configured. Details such as frame rate disappear as the window narrows.
- Hiding the bar with ⌘/ preserves the picture size. With the bar hidden or in full screen, notices and mouse hints move to the window subtitle.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| The disk will not boot | Check that the image is bootable, verify FDD1 or the [hard disk connection](disks.md#formats-and-connections) and reset. |
| A setting has a lock | Check the [current machine mode](settings.md) and the name next to the lock. |
| FM works but MIDI is silent | Check the [SoundFont and MIDI board](midi.md#troubleshoot-playback). |

To report a problem, hold Option and choose **Help → Copy Diagnostics**. Review the text and include it with steps to reproduce the problem. Leave out ROMs and disk images.
