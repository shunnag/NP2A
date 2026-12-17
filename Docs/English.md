# NP2A

[日本語](../README.md) · [Licence](../LICENSE) · [Third-party notices](../THIRD-PARTY-NOTICES.md) · [Settings map](settings-map.tsv) · [Menu map](menu-map.tsv)

NP2A is a native Apple-platform port of the NP2kai PC-9801/PC-9821 emulator
(https://github.com/AZO234/NP2kai). It builds two NP2kai cores as libraries,
the IA-32 core (the "np21kai" configuration) for PC-9821 mode and the i286
core (the "np2kai" configuration) for PC-9801 mode, with a native port layer
written against Apple system frameworks only (no SDL, no wxWidgets), and a Mac
app on top that runs one of them at a time.

**Status:** early and private. The Mac app runs the emulator as a PC-9821 or
a PC-9801, with Metal video, audio, keyboard, mouse and game controller input,
floppy, hard disk and CD-ROM images, state slots, resume, a shared folder for
the guest's Hostdrv driver, settings import and export, and a Settings window.
The shared runtime
(`NP2Kit`) also builds for iOS, but there is no iOS app yet.

**No ROMs are included.** NP2A does not ship any BIOS, font, sound ROM or disk
image, never downloads one, and none may be committed to this repository.
Without ROM files the core runs on its built-in BIOS emulation and synthesises
its character font from a system font through CoreText.

## Requirements

- macOS 27.3 or later on Apple silicon (arm64 only). The library targets also
  build for iOS 27.3 (arm64); nothing runs on iOS yet.
- Xcode with the macOS/iOS 27.3 SDKs (Swift 6.4; the manifest needs tools
  version 6.2 or later)

## The app

Open `NP2A.xcodeproj` in Xcode and run the shared `NP2A` scheme. The app is
sandboxed, uses the hardened runtime and is signed to run locally (no team).

- **Machine modes:** NP2A runs a PC-9821 or a PC-9801, one at a time.
  PC-9821 mode, the default and what every earlier version ran, is NP2kai's
  IA-32 core: a 32-bit CPU, IDE hard disks, a CD-ROM drive and a PCI bus.
  PC-9801 mode is NP2kai's i286 core: an Intel 80286 or an NEC V30
  (Settings > Machine > CPU type; NP2A has not been tested with the V30), up to
  13 MB of extended memory, the two SASI hard disks (SASI #0 and #1) and the
  SCSI ones, and 1.44 MB floppy support to choose (Settings > Drives, off by
  default as upstream); it has no FPU, CD-ROM drive, PCI bus or PEGC.
  Choose the mode in Settings > Machine > Machine mode or in Machine >
  Machine Mode. While a machine runs, NP2A asks first: switching stops it
  (anything it has not written to its disks is lost; with Resume on, its
  session is not kept for the next time) and starts the other one, without
  relaunching NP2A, which remembers the mode for the next launch. Each mode
  has its own settings, disks, state slots and resume state (see "ROM
  files"). If the other machine cannot start, the alert offers to switch
  back. A state slot, resume state or settings file of the other mode is
  refused in its own words, naming that mode, and where it makes sense the
  alert offers to switch to it and load or import the file there. Settings
  the current mode's machine does not have stay in Settings, disabled, with
  a note that names the mode that has them. The status bar ends with the
  mode (with the bar hidden, the window subtitle shows it). Open
  Recent remembers every mode each image has been opened in: an image opened
  in the current mode before opens at once, and one only ever opened in the
  other mode, marked with that mode under its name, asks whether to switch
  to that mode and open it there or to open it in the current one. Opened
  in the current one, it is recorded for both and then opens in either
  without asking; switched to and opened, its record stays as it was. A
  CD-ROM image in PC-9801 mode, which has no CD-ROM drive, asks with only
  the switch to PC-9821 mode to offer. Opening an image any other way never
  asks.
- **Disks:** File > Open Disk Image… (⌘O) puts floppy images into the first
  empty drive, attaches a hard disk image as IDE #0 (SASI #0 in PC-9801
  mode; NP2A offers to reset) and puts a CD image into the CD-ROM drive
  (PC-9821 mode only). Drop images on the window or on a
  floppy drive in the toolbar, or open them from the Finder. File > New Disk
  Image… (⌘N) creates blank floppies (2HD or 2DD D88, raw 2HD or raw
  1.44 MB) and NHD, HDI, THD or VHD hard disks. Mounted images are kept as
  security-scoped bookmarks and come back at the next launch (floppies only
  while Settings > Drives > Insert floppy disks again at launch is on, or
  for a resumed machine).
- **Drives menu:** it follows NP2kai for Windows: FDD1–FDD4 (Open…, Open
  Recent, Eject, Write Protect); under Hard Disk one submenu per IDE unit set
  to hard disk or still holding an image (IDE #0–#3; in PC-9801 mode the
  SASI units, SASI #0 and #1) and SCSI #0–#3 (Open…,
  Open Recent, Remove); under CD-ROM, on machines that have a CD-ROM drive,
  the drive named after its IDE unit (Open…, Open Recent, Eject); then New
  Hard Disk Image… and Drive Settings…, which opens Settings > Drives. Each
  title shows the image's file name, with a warning sign when NP2A cannot
  open the image (moved, deleted, or named in imported settings and never
  chosen in NP2A); its submenu then says why and offers to choose the file.
  Hard disk changes take effect at the next reset, which NP2A offers; an
  image the core cannot open at a reset brings an alert that names the slot
  and the file and offers to choose it or remove it.
- **Toolbar:** controls only; what the machine is doing is in the status
  bar. Run/Pause and Reset; the FDD1 and FDD2 menus, which also take dropped
  images; a Hard Disk menu with the hard disk submenus, New Hard Disk
  Image… and Drive Settings…; a CD-ROM menu on machines that have a CD-ROM
  drive (when it is removed with Customize Toolbar, the Hard Disk menu lists
  the drive in its unit's place); Volume; and Capture Mouse, which Customize
  Toolbar can add.
- **Machine menu:** Machine Mode (PC-9821 or PC-9801), Pause (⌥⌘P), Reset…
  (⌥⌘R; it asks first unless Settings > General says otherwise), Speed
  (Normal or No Wait), Save State and Load State (the current mode's
  ten slots), Send Key, Kana Lock, Keyboard Mode (keys as
  joystick 1 or 2; SHIFT, CTRL and GRPH lock when pressed) and Capture
  Mouse (⇧⌘M).
- **Keyboard:** keys are mapped by position for JIS, ANSI and ISO keyboards
  (detected, or chosen in Settings > Input). Option is GRPH, Control is
  CTRL, F11–F15 are vf1–vf5, 英数/かな are NFER/XFER (on ANSI/ISO keyboards
  optionally the left and right Command keys), and Page Up and Page Down are
  ROLL UP and ROLL DOWN (or the other way round). Settings > Input > F12 key
  makes F12, instead of vf2, COPY, STOP, keypad = or keypad ",", user key 1
  or 2 (codes 76h and 77h), a key that captures or releases the mouse, or
  No Wait (while held, or on and off). The right Shift key sends the
  PC-98's right SHIFT code (7Dh), which the core folds into SHIFT; as on
  NP2kai for Windows, it is the only Shift key that latches when Settings >
  Input > SHIFT locks when pressed is on. CTRL and GRPH can latch too, and
  the status bar shows the latched keys. Caps Lock follows the Mac's Caps
  Lock; Machine > Kana Lock sets the カナ lock. Machine > Send Key sends
  STOP, COPY, HELP, “_” (SHIFT and the ろ key), CTRL+GRPH+DEL and other keys
  a Mac keyboard lacks. CTRL+GRPH+DEL presses the three keys, as the Windows
  version's Send Ctrl+Alt+Del does; whether the machine restarts is up to the
  software it runs, and NP2A's built-in BIOS does not. Edit > Paste as
  Keystrokes (⌥⌘V) types the clipboard's ASCII text.
- **Mouse:** Machine > Capture Mouse (⇧⌘M) or a click on the screen captures
  the mouse; ⇧⌘M or switching to another app releases it. The status bar
  says so while it is captured. Settings > Input sets the speed, whether a
  click captures, and what the scroll wheel does (nothing, volume, mouse
  speed, the up and down arrow keys, or ROLL UP and ROLL DOWN), separately
  with Control or Shift held.
- **Game controllers** drive the PC-98 joystick port (the default) or
  keyboard keys (the directions are the arrow keys; A is SPACE, B RETURN, X
  ESC and Y SHIFT), as Settings > Input chooses. Button Mapping… there sets,
  for A, B, X and Y, which of the two joystick triggers each presses and
  whether with rapid fire (by default A and B are triggers 1 and 2, X and Y
  the same with rapid fire), and whether the D-pad moves the stick too (the
  left stick always does). The mapping applies to the joystick port.
- **Shared folder (Hostdrv):** Settings > Devices > Shared folder shares a
  Mac folder with the PC-98 and sets what the PC-98 may do in it (read,
  write, delete); changes take effect at the next reset. NP2A keeps the
  folder as a security-scoped bookmark and opens it read-write only while
  writing or deleting is allowed. A shared folder that has gone turns
  sharing off with a notice; one that has moved is followed; one named in
  `np2a.ini` by hand must be chosen again in Settings. The guest reaches
  the folder only through the Hostdrv driver (HOSTDRV.COM) running in it.
  NP2A does not include the driver; upstream NP2kai has it in `np2tool`.
  The package tests check that the settings round-trip through `np2a.ini`
  and that the core lists the folder as the driver would see it (8.3 names,
  nothing outside the folder). Mounting the drive with HOSTDRV.COM in a
  guest, and the read, write and delete permissions at work, are not covered
  by the tests.
- **Resume:** with Settings > General > Resume the machine where it stopped
  (off by default), NP2A saves the machine's state when it quits and the
  next launch continues from it; the disk images must still be where they
  were. The state is removed once it has been loaded, so a later launch
  never goes back to it; a state that cannot be loaded is dropped and the
  machine starts afresh, with a notice. Changes that waited for a reset at
  the quit still wait.
- **Import and export:** File > Export Settings… writes the machine
  settings to a file in `np2a.ini`'s form (section `[NP2A]`): every setting
  `np2a.ini` holds except the hidden ones, paths included (the font file,
  hard disk images, the shared folder), but none of the app's preferences
  such as the keyboard layout. File > Import Settings… reads such a file, or
  an ini file of NP2kai for Windows (its `[NekoProject21]` section), in
  UTF-8, UTF-16 with a byte order mark or Shift_JIS; the open panel takes
  `.ini` and `.npcfg` files. Both work on the current mode:
  Export writes `[NP2A]` in PC-9821 mode and `[NP2A.PC9801]` in PC-9801
  mode, and Import reads only that mode's sections (`[NP2A]` and
  `[NekoProject21]` for the PC-9821; `[NP2A.PC9801]` and `[NekoProjectII]`,
  from np2.exe, the PC-9801 build of NP2kai for Windows, for the PC-9801). A
  file with settings of the other mode only offers to switch to that mode
  and import them there (earlier versions imported `[NekoProjectII]` into
  the PC-9821 machine). The core checks every value as it does those of the
  Settings window; values it
  does not take are listed and left as they were. Paths name files of the
  computer that wrote the file and are imported only if you agree. The
  shared folder's settings are never imported. Keys NP2A does not have, and
  hidden ones, are skipped and counted. The Windows button mapping, D-pad
  and resume keys (`Joy1_btn`, `Joy1POVC`, `e_resume`) set NP2A's own
  preferences. Both items need the machine to be running.
- **Status bar:** the bar at the bottom of the window shows, on the left, a
  notice for a few seconds (state saved, sound unavailable, information from
  the core; VoiceOver reads it out; failures in the warning colour and for
  about ten seconds, the full text in the tooltip), else the mouse capture hint, Paused, No
  Wait or a pending reset; on the right, floppy drives 1 and 2 (3 and 4
  while they hold a disk) with their access lamps, the hard disk lamp (all
  SASI/IDE and SCSI hard disks; the tooltip lists the attached images), the
  CD-ROM drive and its lamp (on machines that have one), speed and frame
  rate, sound output (sample rate, muted), the CAPS and カナ locks, SHIFT,
  CTRL and GRPH while they are latched, and mouse capture. Where the window
  is narrow, the message shortens first, then the bar drops the frame rate,
  the sample rate, the lock lamps, and sound and mouse, in that order. The
  lamps are access lamps: the core lights one when the emulated machine
  reads or writes that drive and keeps it lit for five frames (about
  90 ms). Nothing is drawn over the picture. View > Hide Status Bar (⌘/)
  hides it; full screen shows only the picture. While the bar is hidden,
  and in full screen, notices and the capture hint go to the window
  subtitle. Actual Size (⌘1), Double Size (⌘2) and Triple Size (⌘3) make the
  picture exactly 1x, 2x or 3x with or without the bar, and Fit to Screen
  (⌘0) as large as the screen allows; showing or hiding the bar resizes the
  window so that the picture keeps its size, and resizing keeps its aspect
  ratio.
- **Settings** (⌘,) has eight panes, which gather NP2kai for Windows'
  dialogs and the switches of its menus:
  - General: pausing when the window is minimized or NP2A is in the
    background, muting in the background, asking before a reset, resume,
    the ROM folder (with the ROM files found there) and the font file.
  - Machine: the machine mode, model, CPU type (Intel 80286 or NEC V30 in
    PC-9801 mode), base clock and multiplier, FPU, memory,
    start-up (ITF, fast memory check, 16-bit I/O port decoding), the
    calendar (the Mac's date and time, or one of its own) and PCI.
  - Display: filter, aspect ratio and whole-number scaling in full screen;
    scanlines, LCD modes, drawing at vertical sync and raster palettes; the
    graphics chips, the memory waits and raster palette timing, and the
    Cirrus Logic window accelerator with its options.
  - Sound: volume and mute; the sound board, with Board Options… (each
    board's jumpers and switches, with the value the core actually uses
    under a choice it overrides) and notes where two boards share an I/O
    port, interrupt or DMA channel; fmgen (when it is compiled); the mixer;
    the beep; the sample rate and the core buffer.
  - Drives: the two SASI hard disks (PC-9801 mode), the four IDE units
    (none, hard disk or CD-ROM) and their images (marked, with a way to
    choose the file, when NP2A cannot open one), IDE Options…, the SCSI
    images, the CD-ROM drive, 1.44 MB floppy support, New Disk Image… and
    inserting floppies again at launch.
  - Input: keyboard, PC-98 keyboard (the SHIFT, CTRL and GRPH locks, keys
    as a joystick), mouse and game controller, with Button Mapping….
  - Devices: the MPU-PC98II and S-MPU MIDI boards, the PC-9861K serial
    board and its switches, and the shared folder.
  - Advanced: the settings NP2kai for Windows keeps in its ini file only
    (the DIP and memory switches, BIOS, CPUID, display, sound, drive, key
    repeat, GP-IB and font options), and the raw values behind the CPU type,
    the clock multiplier, the memory size and the I/O port mask. Each row
    has a description, a help tag with its `np2a.ini` key, its default and
    when it takes effect, and a button that restores its default when it
    differs; a search field filters the rows by name, description or key.
    NP2A's own "Do not save machine settings" (Windows' READONLY) and "Allow
    large hard disk images" (MAKELHDD: NHD images of up to 130,558 MB) are
    here too.

  Machine settings are stored in `np2a.ini`; values out of range there are
  corrected when it is read. Some take effect at once (the volumes, the
  display presentation, scanlines and LCD mode, the keyboard locks among
  them), the others at the next reset, which the pane then offers (Reset
  Now). Restore Defaults at the bottom of each pane returns that pane's
  settings and preferences to their defaults (the core's, as on a machine
  without `np2a.ini`); it asks first when one of them takes effect only at
  a reset (the Advanced pane always asks), and it never removes disk
  images, recent items or ROM files. A setting the Advanced pane shows but
  another pane owns is restored by that pane. The option sheets have
  Restore buttons of their own. `Docs/settings-map.tsv` records where NP2A
  offers each setting of NP2kai for Windows and of `np2a.ini` (see
  "Tracking upstream").
- **Not available yet:** Settings shows, disabled, the controls of features
  this build lacks: in Display > Window Accelerator Options…, the analog
  switch IC (relay sound); in Sound, the floppy drive seek sound and its
  volume, and JastSound; in Input, moving the PC-98 pointer without
  capturing the mouse; in Devices, the host side of MIDI (output, input,
  module, volume), of the serial ports COM1–COM3, of the printer and of the
  network (LGY-98); in Advanced, Paste kanji and listing the floppy images
  in the inserted disk's folder. The MIDI boards and the PC-9861K can be set
  up and the guest sees them, but nothing reaches the Mac. In PC-9821 mode
  the Advanced rows of the graphic charger (`GRCG_EGC`) and the 16-color
  board (`color16b`) are locked: the PC-9821 core ignores them, and NP2kai
  for Windows locks them in its PC-9821 builds too; PC-9801 mode uses them.
  Rows of the other mode are disabled with a note (see "Machine
  modes").
  Settings > Machine > FPU lists the DOSBox types as not included in this
  build (only Berkeley SoftFloat is compiled), and builds with
  `NP2A_SB16=0` list the Sound Blaster 16 boards as not included.
- **App icon:** the icon follows the mode. NP2A's own icon is the
  PC-9821 one, drawn after the PC-9821Ra43 (the Icon Composer file
  `App/macOS/Neko98-Ra43.icon`): Finder, Launchpad and the Dock while NP2A
  is not running always show it, in the icon style chosen in System
  Settings, whichever mode NP2A ran last, and so does the Dock in PC-9821
  mode. In PC-9801 mode the Dock shows the PC-9801RA2 icon
  (`Neko98-RA2.icon`), or the PC-9801DA/U2 one (`Neko98-DAU2.icon`) while
  the machine has 1.44 MB floppy support, a feature of the later 3.5-inch
  models; it changes at the reset that applies the setting, not when the box
  is ticked. These two are static pictures (white cat or black cat; the icon
  packages' Legacy `.icns`), because macOS has no public way to draw an
  alternate icon in the current icon style. NP2A shows the dark one when the
  icon style chosen in System Settings > Appearance is dark, or automatic
  while the interface is dark, and the light one otherwise, also when it
  cannot read the style; Clear and Tinted get the light or dark picture
  their light or dark choice calls for, without the clear or tinted look.
  The style is read from a system setting that is not public
  (`AppleIconAppearanceTheme`), and NP2A looks again when the interface
  or the style changes, as far as macOS tells it, and when NP2A comes to the
  front. Debug builds started with
  `-NP2ADockIcon Neko98-RA2` (or `Neko98-DAU2`) show that icon on the Dock
  tile while they run.

### ROM files

Put the ROM files of your own PC-98 into the app's ROM folder (Help > Show ROM
Folder in Finder, or Settings > General). Because the app is sandboxed, it is
inside its container:

    ~/Library/Containers/io.github.shunnag.NP2A/Data/Library/Application Support/NP2A/ROMs/

`bios.rom` and `font.rom` are recommended; `sound.rom`, `ide.rom` and the
`2608_*.wav` rhythm samples are optional. Settings > General
shows which ones were found. The same base folder holds `np2a.ini` and the
state slots and the resume state (`States/`). Both modes use the
same ROM folder. The PC-9821 machine keeps the names it always had: section
`[NP2A]` of `np2a.ini`, `States/slot1.np2s` to `slot10.np2s`, and
`States/resume.np2s` with its record `resume.json`. The PC-9801 machine
keeps its own: section `[NP2A.PC9801]` of the same `np2a.ini`, added after
the PC-9821 machine's bytes, and files with `.pc9801` in their names
(`slot1.pc9801.np2s` …, `resume.pc9801.np2s` and `resume.pc9801.json`);
it never writes the PC-9821 machine's. A state or resume state of the other
mode is refused before anything is loaded; a resume state of the
other mode is left where it is. The first use of PC-9801 mode copies the
font file (with NP2A's access to it) and the MIDI settings (SoundFont,
modules, volume, MIDI boards) from `[NP2A]`, never the shared folder. The
mode itself is an app preference, not in `np2a.ini`; a missing one
means PC-9821.

### Self-test

    NP2A.app/Contents/MacOS/NP2A --selftest <output-dir> [--frames N] [--floppy <image>]
        [--hdd <image>]... [--blank-hdd] [--base-dir <dir>] [--keys <script>] [--shot-every N]
        [--sample-rate HZ] [--switch-rate HZ@FRAME] [--save-state FRAME]
        [--core pc9821|pc9801] [--switch]

runs the real session, Metal renderer and audio engine (muted) without a
window. While the machine runs, the renderer presents into a `CAMetalLayer`
that is in no window, driven by the main screen's display link with one draw
request per refresh (up to 120 Hz; a 120 Hz timer instead when there is no
screen or the link sends nothing within half a second), the same per-refresh path as the
window's view: upload a newer frame, draw when something changed, present.
At the end it writes `screen.png` (rendered offscreen by the same pipeline
at the default window resolution) and `report.json`: frame rate overall and
per second, speed, presentation counts, audio statistics with the peak and
RMS level measured in the render callback before the mute (overall and per
second), the text screen, core messages, the keys sent and the screenshots
written.

`statusBar` in `report.json` covers the window sizing and the status bar.
After the run, the main window's screen and status bar (the same views and
sizing code as the window) are laid out in a window with a toolbar that is
never shown, sized as Actual Size and Double Size size the real window: at
1x and 2x with the bar, at 1x without it, and at 1x after hiding the bar and
after showing it again.
`checks` lists the window content size and the Metal view's size each time,
and the check fails unless the Metal view is exactly the picture at that
scale. `barHit` names the view that a click on the bar reaches (it must not
be the screen view). `sampler` reports what the bar's sampler saw during the
run (samples, speed, frame rate, the floppy, hard disk and CD-ROM lamps it
saw lit); in runs of 300 frames or more the check fails when it took no
sample or saw no speed, or, with `--floppy`, never saw the drive 1 lamp lit
while the machine booted from it, or, with hard disks and no floppy, never
saw the hard disk lamp lit. `--blank-hdd` creates a blank 5 MB HDI in the
output directory and attaches it first; without a floppy the BIOS reads its
boot sector, which lights the lamp.

`settingsDefaults` and `settingsRestore` cover Restore Defaults in the
Settings window, with the window's own code and preferences kept in memory
(never the user's). Right after the start, `settingsDefaults` checks that
every pane is at its defaults and that the default CPUID settings match a
CPU type preset, the one the core matches (skipped with `--base-dir` or a
`--sample-rate` other than the default). After the run, `settingsRestore`
changes, pane by pane, a setting that takes effect at once and one that takes
effect at a reset (where the pane has them) and the pane's preferences, and
restores the pane's defaults. The check fails unless only the second made a
reset pending and made the window ask first, the pane's settings and
preferences are then the defaults, and the attached hard disk images are the
same; without `--base-dir` it also reads the `np2a.ini` it saved.

After the run the self-test also checks, never with the user's preferences:

- `settingsAdvanced`: the Advanced pane has exactly one row for each setting
  it owns or shows (as far as this build has it), each with an English title
  and description and a Japanese translation of both.
- `settingsPanes`: every pane in a Settings window that is never shown, on
  simulated screens of three heights (the main screen's visible area, 800
  and 700 points; Debug builds add one tall enough for whole panes, and the
  Devices pane with both MIDI boards on), opened 271 points below the top of
  the visible area. The check fails unless the window lies on the visible
  area and the pane's footer (Restore Defaults) inside the window, and
  unless searching the Advanced pane letter by letter leaves the window's
  height alone; where the accessibility tree is built, each pane must be an
  element named after it.
- `boardSheets`: the Board Options sheet of every sound board that has
  options must be 560 points wide and at most 720 tall, keep its size over
  several layout passes, and be shorter for the PC-9801-86 than for the
  86 + 118 (+ Sound Blaster 16) board.
- `hardDiskMessage` (last, as it resets the machine): IDE #0 set to an
  image that is then deleted must bring the core's "IDE#0 file open error"
  at the reset, and NP2A's alert for it must name the file and the slot,
  say that the file has gone, and offer Choose and Remove.
- `menus`: View > Hide Status Bar must leave the preference alone in full
  screen and show or hide the bar in a window, and the main menu must have
  Drives > Drive Settings…, File > Import Settings… and Export Settings…,
  and Machine > Kana Lock (enabled states and checkmarks are reported, not
  checked).
- `keyMapping`: some Mac key codes on JIS and ANSI keyboards must map to
  the expected PC-98 keys, and releasing all keys must release them.
- `appIcon`: the bundle's icon (`CFBundleIconName`) must be Neko98-Ra43,
  the asset catalog must hold the three Icon Composer icons, and each
  icon's light and dark pictures must load, cover the icon's shape and
  differ. The icon rule must give Neko98-Ra43 for PC-9821 mode, and for
  PC-9801 mode Neko98-RA2, or Neko98-DAU2 with 1.44 MB floppy support at
  the last reset. Then the Dock tile code shows each PC-9801 icon with the
  app's appearance set to light and to dark (for the app only; the self-test
  has no Dock tile, so nothing appears) and with icon styles handed to it in
  place of the system's (none, Regular, Clear and Tinted in their dark,
  light and automatic forms), and must show the picture the rule calls for;
  its reset must bring back the bundle's icon. `iconStyle` reports the
  style the system setting holds, only read. `bodyFraction` reports how
  much of the canvas the opaque part takes, in the system's rendering of
  the app's icon and in each icon's artwork (not checked). The pictures (256 px,
  `icon-<name>-light.png` and `-dark.png`) and the system's rendering of
  the app's icon (`bundle-icon-512.png`, `bundle-icon-32.png`) are
  written to the output directory.
- `recentImages`: only an Open Recent entry never opened in the current
  mode must be marked with the mode it was opened in (in its VoiceOver name
  too) and ask before it opens; entries opened in both modes and entries
  from before (PC-9821 mode) must be handled as such, and a CD-ROM image in
  PC-9801 mode must offer only the switch. The questions are reported in
  English and Japanese and must be translated.
- `machineControls`: in PC-9801 mode, the CPU type set to the V30 must
  leave the Machine pane off its defaults (which enables its Restore
  Defaults), and Restore Defaults must set the 80286 again. Where the
  accessibility tree of a window not on screen is built, the button's
  enabled state and the VoiceOver name of the status bar's mode badge are
  checked too; elsewhere they are reported as such.

`statusBar` also reports `firstLaunchCentred`: the window placement of the
first launch must be the middle of the screen.

`intervals` in `report.json` has one entry per second of the run:

- `endFrame`: frames run when the interval ended; `frames`: frames run in
  it; `seconds`: its real length; `framesPerSecond`: `frames / seconds`
  (lower when the run stops at a key or screenshot frame inside it).
- `framesPublished`: frames the session handed to the renderer (it hands
  over a frame only when the picture changed, so a still screen gives 0).
- `refreshes`, `uploads`, `draws`, `droppedPresents`: the renderer's
  counts for the interval, as below (a frame published just before the
  interval ends is uploaded in the next one).
- `audioPeak`, `audioRMS`: level of the samples rendered in the interval,
  linear (1.0 is full scale).

`renderer` holds the totals: `refreshes` (display refreshes the renderer
was asked to draw for), `idleRefreshes` (nothing new to draw),
`framesPublished`, `uploads` (frames copied into a texture),
`framesNotShown` (published frames that the next one replaced before a
refresh uploaded them), `draws` (pictures presented) and `droppedPresents`
(refreshes with something new that drew nothing: `droppedBusy`, three draws
still on the GPU, plus `droppedNoDrawable`), with `refreshSource` and
`drawableSize`. The check fails when frames were published but none was
uploaded, or nothing was presented. The layer is not on screen, so whether
the window server would have shown each presented picture is not measured.

Options:

- `--hdd` attaches hard disk images (repeatable: the IDE units set to hard
  disk from the primary master on, then SCSI IDs 0-3) and resets.
- `--base-dir` uses an existing base folder (`np2a.ini`, `ROMs/`) instead
  of a throw-away one; its settings are read but not saved (the folder may
  still gain `ROMs/README.txt`, `States/` and the generated font cache
  `ROMs/font.tmp`, as in normal use).
- `--keys` types a key script (see below) through the app's keyboard
  controller and host key mapping, stopping the machine at the exact frames.
- `--shot-every N` writes `frame-NNNNNN.png` (the PC-98 framebuffer) every
  N frames.
- `--sample-rate HZ` starts the core at HZ (11025, 22050, 44100, 48000,
  88200 or 96000 Hz; default 44100, whatever `np2a.ini` holds).
- `--switch-rate HZ@FRAME` sets the sample rate to HZ at FRAME as the
  Settings window does (one of the rates it offers, which are those of
  `--sample-rate`; the change is not saved) and resets the machine, as Reset Now
  does. `audio.rateSwitch` in `report.json` holds the core's sample rate,
  the audio output's rate and queue target, and the pacer's target before
  and after the switch; the check fails when the output's rate differs from
  the core's, the pacer's target from the output's, or the core's rate after
  the switch from HZ. The machine reboots there, so leave enough frames after
  FRAME (the test floppy's tone starts about 250 frames after a reset); the
  audio statistics then cover the time since the switch. `audio` always has
  `coreSampleRate` and `pacerTargetFrames` at the end of the run.
- `--save-state FRAME` saves a state to `state.np2s` in the output
  directory at FRAME, as Machine > Save State does, and runs on. `stateSave`
  in `report.json` holds the highest audio peak of the one-second intervals
  that end before the save and of those that start after it (`peakBefore`,
  `peakAfter`), and the number of the latter; the check fails when the save
  fails, when there was sound before the save and none in any interval after
  it, or when no whole interval follows the save (the test floppy's tone
  starts about 250 frames after boot).
- `--core pc9801` runs the self-test's machine in PC-9801 mode (the i286 core;
  the default is `pc9821`). `machineType`, `coreVersion` and `apiVersion` in
  `report.json` name the core that ran.
- `--switch` adds `machineTypeSwitch` after the run: a model of the app of
  its own, with a new folder in the base folder and preferences in memory,
  starts the PC-9821 machine; the General pane's reset notice must show
  only while a font change waits for a reset (`generalResetNotice`). It
  chooses the switch with the segmented control of Settings > Machine >
  Machine mode (the self-test answers NP2A's questions): Cancel first, where
  the question must be a sheet on the Settings window and the control must
  show the running mode again, then the switch to the PC-9801 machine. There it tries Open Recent (an
  image opened in PC-9821 mode, opened here; a CD-ROM image) and saving and
  loading a state (the status bar notices), turns on 1.44 MB floppy
  support and resets it, switches back, switches and opens an image only
  opened in PC-9801 mode, switches back again, and then switches to
  a PC-9801 machine whose start is made to fail, out of which the alert's
  Switch Back to PC-9821 button must lead (the segmented control must show
  the mode NP2A has after the failure and after the switch back). After each switch the machine must run with
  sound through the app's audio output (the active core's render block pulls
  frames), the settings must be loaded for that mode, the hard disk slots
  must be named for it, the Hard Disk menu must list every slot of the
  mode, empty ones too (SASI #0 and #1 in PC-9801 mode), PC-9801 mode must
  have no CD-ROM drive, and the Dock
  icon must follow the rule (RA2, DA/U2 only after the reset). `np2aIni`
  lists the sections the folder's `np2a.ini` holds at the end.

It exits 0 when every check passes, 1 when a check fails (also when the run
does not reach its frames within 1.5 times their real time plus 10 seconds),
2 on a setup error and 3 when it does not finish in time (1.5 times the
frames' real time plus 50 seconds, which leaves room for the Settings window
checks). The app is sandboxed, so every path must be inside its
container (`~/Library/Containers/io.github.shunnag.NP2A/Data/`, for example
its `tmp/` folder); Debug builds may also use `/private/tmp/`, Release
builds may not.

### Key scripts

`--keys` (self-test and `np2a-headless`) takes a comma-separated list of
`FRAME:KEY[+HOLD]`, for example `600:RETURN,900:DOWN,905:z+40`: the key goes
down when FRAME frames have run (about 56.4 per second) and stays down HOLD
frames (default 6). Keys are PC-98 key names, case-insensitive: letters,
digits, `ESC`, `RETURN`, `SPACE`, `TAB`, `BS`, `UP`, `DOWN`, `LEFT`,
`RIGHT`, `SHIFT`, `CTRL`, `GRPH`, `CAPS`, `KANA`, `F1`-`F10`,
`VF1`-`VF5`, `KP0`-`KP9`, `KPPLUS`, `KPMINUS`, `KPASTERISK`, `KPSLASH`,
`KPEQUALS`, `KPCOMMA`, `KPPERIOD`, `STOP`, `COPY`, `HELP`, `HOME`,
`ROLLUP`, `ROLLDOWN`, `INS`, `DEL`, `XFER`, `NFER`, `MINUS`, `CARET`,
`YEN`, `AT`, `LBRACKET`, `RBRACKET`, `SEMICOLON`, `COLON`, `COMMA`,
`PERIOD`, `SLASH`, `UNDERSCORE`, or a raw code `0x00`-`0x7f`. Hold SHIFT
across another key for shifted characters (`100:SHIFT+12,102:1`).
`np2a-headless --mouse` takes `FRAME:DX/DY` moves and `FRAME:L[+HOLD]` /
`FRAME:R[+HOLD]` clicks in the same way.

`swift run np2a-headless --write-test-floppy <path> [--tone HZ]` writes the
small original boot floppy that the tests use: it shows a message on row 12,
echoes typed characters on row 14, and with `--tone` starts the beeper.

## Build and test the package

    git submodule update --init Vendor/NP2kai Vendor/NeiroKit   # NP2kai's own submodules are not needed
    swift build
    swift test
    swift run np2a-headless --frames 600 --output /tmp/boot.png
    swift build --triple arm64-apple-ios27.3 --sdk "$(xcrun --sdk iphoneos --show-sdk-path)" --target NP2Kit

A clone made with `git clone --recurse-submodules` works too: the package
excludes NP2kai's own submodules (the VST3 SDK and CMake modules), so none of
their files is compiled or bundled. In a checkout without `Vendor/NeiroKit`
initialised, `swift build` stops and names the two ways out
(`git submodule update --init Vendor/NeiroKit`, or building with
`NP2A_MIDI=0`).

`np2a-headless --help` lists the options. By default it uses a throw-away base
directory under the temporary directory, so it never writes into the
repository, and runs as fast as it can (`--realtime` paces it). Besides
`--fdd` it takes `--hdd` (repeatable), `--cd`, `--rom-dir`, `--keys`,
`--mouse`, `--wav` (records all audio), `--shot-every N` with `--shot-dir`,
and `--print-text`; its summary reports the audio peak and RMS level overall
and per 1000 frames, so that a run shows whether the machine made a sound.
`--core pc9801` runs the PC-9801 machine (the i286 core) instead of the
PC-9821 one. `--switch-stress N` starts the PC-9821 core and then the
PC-9801 core N times, each booting a generated floppy (with `--soundfont`,
also loading the SoundFont), and reports the process's memory footprint at
the start, after the first cycle and at the end. The tests generate their disk images at run time in temporary
directories, including a floppy-boot regression test with an original boot
sector.

The fmgen FM sound generator (cisc's licence: free redistribution, consent
needed for commercial use) is compiled by default. Build without it with

    NP2A_FMGEN=0 swift build

which uses NP2's own OPN generator instead. Such builds still define
SUPPORT_FMGEN, because upstream's `pccore.c` only builds correctly with it,
but compile none of `sound/fmgen`: `Sources/NP2Core/port/nofmgen` and
`np2a_nofmgen.c` stand in for the fmgen wrapper API, and the port keeps fmgen
switched off.

The Sound Blaster 16 emulation is compiled by default too. Build without it
with

    NP2A_SB16=0 swift build

which leaves out SUPPORT_SOUND_SB16 and the SB16 sources
(`NP2A-SB16-SOURCES` in `Package.swift`: `cbus/boardsb16.c`,
`cbus/ct1741io.c`, `cbus/ct1745io.c`, `sound/ct1741c.c`,
`sound/ct1741g.c`). Upstream does not compile without the define as it is,
so `Sources/NP2Core/port/include/np2a_nosb16.h` declares the SB16 type and
board IDs that a few unguarded lines name; it contains no SB16 code. In such
a build `np2a_has_feature(NP2A_FEATURE_SB16)` is false, Settings lists the
SB16 boards as not included and they cannot be chosen, a machine set to one
runs without a sound board, and a state
saved with an SB16 board does not load (the machine is reset, with an error
message). The switches (`NP2A_MIDI` below included) can be combined; give each
combination its own `--scratch-path` so that the builds do not replace each
other's products. The `optionalFeaturesMatchTheBuild` test checks a build
against its switches (`NP2A_MIDI` against the environment that `swift test`
passes to the test process); to check a state from a build with SB16 in one without it, run

    NP2A_TEST_SB16_STATE=/tmp/sb16.s0 swift test --filter optionalFeaturesMatchTheBuild
    NP2A_SB16=0 NP2A_TEST_SB16_STATE=/tmp/sb16.s0 swift test --scratch-path /tmp/np2a-nosb16 --filter optionalFeaturesMatchTheBuild

MIDI output (the MIDI boards played through NeiroCore, NeiroKit's SoundFont
synthesizer) is compiled by default too. NeiroKit is under the MIT licence and
lives in the git submodule `Vendor/NeiroKit`, pinned at release 0.5.2
(`np2a_midi.c` stops the build with a NeiroKit older than 0.5.1). The tests and
`np2a-headless` also link NeiroKit's NeiroTestSupport (a generated test
SoundFont); the app does not. Build without MIDI output with

    NP2A_MIDI=0 swift build --scratch-path /tmp/np2a-nomidi

which leaves out the NeiroKit dependency and the `NP2A_MIDI` define, so it
builds without `Vendor/NeiroKit`: every entry point of the port's
`np2a_midi.c` is a stub and every MIDI port keeps the "no device" handle. In
such a build `np2a_has_feature(NP2A_FEATURE_MIDI)` is false. The switch has
no licence reason; it exists to build without the submodule. `NP2A_MIDI` is
read only by the port layer, so `Scripts/check-upstream-sources` and the
port contracts (`Docs/port-contract.txt`, `Docs/port-contract-i286.txt`) do
not see it.

The app's Xcode project uses the package as a local package, with all
switches at their defaults (the app always has MIDI output).

## Layout

- `Vendor/NP2kai`: upstream NP2kai as a pristine git submodule. Never edit it.
- `Vendor/NeiroKit`: NeiroKit, the SoundFont synthesizer of the MIDI output,
  as a pristine git submodule; NP2Core uses its NeiroCore library. Never edit
  it.
- `Patches/NP2kai`: the patches NP2A applies to upstream files (see
  "Patches to upstream").
- `Sources/NP2CoreAPI`: the interface of the two cores, headers only.
  `include/NP2A.h` is the C facade and `include/NP2ACoreAPI.h` the function
  table that each core's entry function returns, generated from NP2A.h by
  `Scripts/gen-core-api` (`--check` verifies that the two match). It is the
  only way Swift reaches a core: outside the cores, a direct call of a facade
  function is a compile error. It is a system library target
  (`module.modulemap`) so that no object file is built for it.
- `Sources/NP2Core`: the core library target for PC-9821 mode. `upstream` is
  a symlink to the submodule; `port` holds the NP2A port layer (the MIDI
  boards' output is `port/np2a_midi.c`); `patched` holds the patched copies
  of upstream files.
- `Sources/NP2Core98`: the second core library target, for PC-9801 mode. It
  compiles the same upstream sources and port layer (`upstream`, `port` and
  `patched` are symlinks to the same places as NP2Core's) in upstream's np2kai
  configuration (i286 CPU). In both cores all symbols but the entry function
  (`np2a_core_ia32`, `np2a_core_i286`) are hidden, so they link into the
  same binary (see `Scripts/check-core-isolation`). The app runs it in
  PC-9801 mode; the tests and `np2a-headless --core pc9801` use it too.
- `Sources/NP2AudioRender`: the real-time audio render block (C; Swift cannot
  run on the real-time audio thread). It also holds the active core: the
  function table of the core that is running.
- `Sources/NP2Kit`: the cross-platform runtime: `Core` (facade wrapper),
  `Session` (emulation thread, pacing, frame store), `Presentation` (Metal
  renderer and the SwiftUI screen view), `Audio`, `Input` (keyboard, mouse,
  game controllers) and `Library` (ROM folder, bookmarks, settings).
- `Sources/np2a-headless`: the headless command-line tool (macOS).
- `App/macOS`, `NP2A.xcodeproj`: the Mac app. `App/macOS/*.icon` are the
  app icons (Icon Composer files); `App/macOS/Assets.xcassets/LegacyIcons`
  holds each icon's static light and dark pictures (`.icns`) for the Dock
  tile of the running app.
- `Tests/NP2KitTests`: the package tests (Swift Testing).
- `Scripts`: upstream-tracking, licence, core-isolation, settings-map and
  menu-map checks.
- `Notices/fmgen`: fmgen's licence readme and NP2kai's notes, shipped
  unmodified as fmgen requires.
- `Docs/port-contract.txt`, `Docs/port-contract-i286.txt`: generated lists
  of what the port layer must provide, for the PC-9821 mode core (ia32) and
  the PC-9801 mode core (i286).
- `Docs/settings-map.tsv`: where each Windows and NP2A setting is offered
  (see `Scripts/check-settings-map`).
- `Docs/menu-map.tsv`: what NP2A offers for each menu command of the
  Windows version (see `Scripts/check-menu-map`).
- `Docs/upstream-reports`: drafts of bug reports for upstream (English; not
  filed yet).

## Tracking upstream

`Scripts/bump-upstream` does the whole round:

    Scripts/bump-upstream                     # dry run against the tip of upstream's wx_alpha
    Scripts/bump-upstream --ref pinned        # the checks against the current pin
    Scripts/bump-upstream --ref <tag|commit>  # dry run against a given revision
    Scripts/bump-upstream --apply [--commit]  # move the submodule on a new branch

A dry run fetches upstream (unless `--no-fetch`), checks out the target in a
temporary worktree of the committed HEAD, updates `np2a_upstream.h` there and
runs `patch-upstream` (which rewrites the patched copies from the new upstream
files), `check-upstream-sources`, `gen-core-api --check`, `swift build`,
`check-licenses`, `check-core-isolation`, `port-contract` (showing the
diffs of `Docs/port-contract.txt` and `Docs/port-contract-i286.txt`),
`check-settings-map`, `check-menu-map` and `swift test`. Every check
covers both cores; `check-licenses` and `check-core-isolation` are given the
two core objects of that build explicitly. It also lists the upstream commits
that touch `wx/`, `sdl/`, `CMakeLists.txt` or `LICENSES/`, the upstream
sources that change and that either core compiles, and the patched ones among
them.
`--apply` does the same in this checkout on a new branch (`upstream/<hash>`);
`--commit` commits the result if every check passes. It never pushes. See
`Scripts/bump-upstream --help`.

What the checks cover:

1. `Scripts/check-upstream-sources` compares the source list and the defines
   (the marked arrays at the top of `Package.swift`) with upstream's
   CMakeLists.txt and reports any difference that
   `Scripts/upstream-exclusions.txt` does not explain with a reason, and checks
   that `NP2KAI_GIT_HASH` in `Sources/NP2Core/port/include/np2a_upstream.h`
   names the submodule's revision. The core files that upstream's ports (SDL,
   wx, X, libretro) list themselves, such as `sound/opna.c`, must also be
   compiled or excluded with a reason.
2. `Scripts/check-licenses` fails if a copyleft file or a forbidden define
   would be compiled, if a built object contains code from such a file, or if
   `THIRD-PARTY-NOTICES.md` no longer quotes the licences of what is compiled.
3. `Scripts/port-contract` regenerates `Docs/port-contract.txt` (the ia32
   core) and `Docs/port-contract-i286.txt` (the i286 core), or only the one
   named by `ia32` or `i286`; `git diff` then shows API drift between the
   cores and the port layer. Its objects and other intermediate files are
   kept per core, in `.build/port-contract/<configuration>`.
4. `Scripts/check-settings-map` checks `Docs/settings-map.tsv`, which maps
   every key of the Windows frontend's ini tables (`windows/ini.cpp` and the
   tables of its other sections, read from the submodule's HEAD) and every
   key of `np2a.ini` to where NP2A offers it: a Settings pane, the Advanced
   pane, planned for a pane, gated on a feature NP2A lacks (the panes show
   the controls they have for such keys disabled), not applicable on the Mac
   (naming the Mac equivalent), dead or hidden. Each key of `np2a.ini` also
   has a mark for the PC-9821 mode core (ia32) and the PC-9801 mode core
   (i286): live, unused (only the other core reads it; the key stays in the
   table and its value is kept) or absent (not in that core's table). The
   table in `np2a_ini.c` is read once per core, its `#if` conditions
   evaluated with that core's defines (`Package.swift`). It fails on an
   unmapped or stale key, on a read-only (PFRO) key, which is what "hidden"
   means on Windows, not marked so, on a dead or hidden status that does not
   match the HIDDEN flags in `np2a_ini.c`, on a mark that does not match a
   core's table, and on a key the i286 core's table has and the ia32 core's
   lacks; it prints how many keys have each status and lists the keys still
   planned (none at present).
5. `Scripts/check-menu-map` checks `Docs/menu-map.tsv`, which maps every
   command of the Windows frontend's menus (the MENU blocks of every resource
   script under `windows/resources`, and the commands `windows/menu.cpp`
   and `windows/np2.cpp` add at run time) to what NP2A offers for it:
   present (where), missing, or not applicable (why). It fails on an
   unmapped or stale command and lists the missing ones.
6. `Scripts/gen-core-api --check` checks that the function table generated
   from `NP2A.h` (`Sources/NP2CoreAPI/include/NP2ACoreAPI.h` and
   `Sources/NP2Core/port/np2a_entry.c`) is up to date.
7. `Scripts/check-core-isolation` checks that the two built core objects
   (`NP2Core.o` and `NP2Core98.o`, both in each Products directory) define
   no global symbol but their entry function, and no common or weak symbol.
8. `Scripts/patch-upstream --check` checks that the patched copies are
   upstream's files plus the patches (see the next section).

## Patches to upstream

`Vendor/NP2kai` stays as upstream has it and is never edited. The fixes of
upstream defects that NP2A needs are kept in `Patches/NP2kai` as patches, each
with a header that says what it changes, why, and where it stands upstream.
The patched files are tracked copies in `Sources/NP2Core/patched`, which both
cores compile instead of upstream's files (`NP2A-PATCHED-SOURCES` in
`Package.swift`). A build needs no extra step: the copies are tracked.

- `Scripts/patch-upstream` regenerates the copies from the patches.
  `Scripts/patch-upstream --check` (run by CI) fails when a copy is not byte
  for byte upstream's file plus the patches, when a patch no longer applies,
  when upstream has made the same change, or when `NP2A-PATCHED-SOURCES`
  disagrees. `Scripts/bump-upstream` first runs `Scripts/patch-upstream`,
  which rewrites the copies from the new upstream files and fails in the
  same cases.
- To add a patch, edit a copy of the upstream file, turn the difference into
  a patch, add the file to `NP2A-PATCHED-SOURCES` and run
  `Scripts/patch-upstream`. To retire one, delete the patch, remove the file
  from `NP2A-PATCHED-SOURCES` and run `Scripts/patch-upstream`. The steps
  and the rules (only sources a core compiles can be patched; not headers,
  not fmgen) are in `Patches/NP2kai/README.md`.
- The patches and the copies stay under the upstream licence of the file they
  change (see `THIRD-PARTY-NOTICES.md`).

The current patches:

1. `0001-opna-reset-fmgen-leak.patch` (`sound/opna.c`): `opna_reset()` had
   its NULL test the wrong way round, so every reset of a machine with fmgen
   on leaked one fmgen OPNA (360,448 bytes) per chip it reset.
2. `0002-opl3-bind-one-generator-with-mame.patch` (`sound/opl3.c`): the OPL3
   of the PC-9801-118, the Sound Blaster 16 and the Multimedia Orchestra
   played through the MAME YMF262 emulation and, at the same time, through
   NP2's own OPL generator, which is bound for the key display. With the
   patch only the YMF262 sounds, and a state load no longer changes the
   level of a held note. In exchange the OPL3 of these boards is quieter
   than before. The generator removed was equally loud on every board and
   the YMF262's level depends on the board, so the drop does too: about
   2.3 dB on the PC-9801-118, 3.9 dB on the Sound Blaster 16 and 10.4 dB on
   the Multimedia Orchestra (peaks of the same test tone). Upstream's
   Windows build plays the YMF262 alone; its SDL, libretro, wx and X builds
   play both (as of the pinned revision). The Sound Orchestra's OPL (YM3812,
   Y8950), for which NP2's generator is the only one, is unchanged.
3. `0003-sound-room-for-32-streams.patch` (`sound/sound.c`): the mixer
   takes 32 sound streams (`STREAM_CBMAX`) instead of 16; a stream beyond
   the limit is ignored without notice. Without fmgen, PX2 registers 15
   streams by itself, so in PC-9821 mode, where the IDE CD-DA stream is
   registered first, the table was full and the beeper did not sound. MIDI
   (MPU-PC98II, S-MPU ports A and B) was silent in both modes, and on the
   PC-9801-86 + 118 + Sound Blaster 16 without fmgen the S-MPU's port B was
   left out. NP2A registers 20 streams at most (PC-9821 mode, PX2 without
   fmgen, all three MIDI ports). The order of registration is unchanged, so
   configurations of 16 streams or fewer sound as before. MIDI is still
   registered last: should the table ever fill up, MIDI is what is left
   out, and the MIDI status reports it (`dropped`).

Drafts of the reports for upstream (English, not filed yet) are in
`Docs/upstream-reports`.

## Continuous integration

CI is defined but **not enabled yet**: it needs self-hosted Apple silicon
runners with the label `shunnag-arm64`, and none is registered for this
repository. Until runners are registered, both workflows run only when
started by hand (Actions > Run workflow), and such a run waits for a runner;
nothing runs on push, pull request or schedule. Each workflow file keeps its
intended triggers as a commented block to restore once runners exist.

- `.github/workflows/ci.yml`: the eight checks, `swift build` and
  `swift test`, and an `NP2A_MIDI=0` build and test in a checkout without
  `Vendor/NeiroKit` (intended: on push to main and on pull requests).
- `.github/workflows/upstream-watch.yml`: a `bump-upstream` dry run against
  upstream's tip with a summary on the job page (intended: weekly).

The app is not built in CI. Until CI is enabled, run the checks and tests
locally as described above.

## Known issues

- Upstream's `diskdrv_hddbind()` loops over 8 SCSI units (`SCSIHDD_MAX`)
  while `np2cfg.scsihdd` holds 4 paths, so at every reset it reads the
  configuration fields after the array (`fontfile`, `biospath`,
  `hdrvroot`, ...) as image paths for SCSI IDs 4–7, and opens any that names
  a disk image. NP2A does not patch this defect: the port drops the resulting
  "SCSI#4–7 file open error" messages, and the facade disconnects IDs 4–7
  after every reset, frame and state load, so no image stays attached there
  (`CoreFacadeTests.scsiUnitsFourToSevenStayDisconnected`). The rest of the
  reset that opened such an image still saw it: if it was the only SCSI
  disk, the SCSI interface stays installed, without disks, until the next
  reset.
- Linking prints "reducing alignment of section __DATA,__common". The core's
  large global arrays are common symbols; the warning is harmless.
- Serial, parallel and MIDI ports have no host side yet: the port's
  `commng_create` returns a "no device" connection, so the guest can drive
  the MIDI boards and the PC-9861K, but nothing reaches the Mac. Networking
  (LGY-98) and host CD drives are not compiled.
- New THD and VHD hard disk images contain only a header, as upstream's
  disk creation code writes them; NHD and HDI images are allocated in full.
  Booting a guest from a new THD or VHD image has not been tried.
- PC-9801 mode has not been tested with the NEC V30 CPU (Settings >
  Machine > CPU type says so).
- The OPL (YM3812, Y8950) of the Sound Orchestra and the Sound Orchestra-V
  is silent after a state load until the next key-on: upstream's
  `opl3_bind()` writes the registers back with every key off, and on these
  boards NP2's OPL generator is the only one (recorded as a known issue in
  `StateSaveSoundTests.soundOrchestraAfterALoad`).
- In PC-9801 mode the Dock icon is a static light or dark picture: it cannot
  follow the Clear or Tinted icon styles, and NP2A reads the icon style from
  a system setting that is not public API, so a later macOS may need a
  change there.

## Licence

NP2A's own code is under the MIT licence (see `LICENSE`). The compiled
upstream code is under BSD-style and MIT licences, plus cisc's fmgen licence
when fmgen is enabled. NeiroKit's NeiroCore, compiled for MIDI output, is
under the MIT licence; see `THIRD-PARTY-NOTICES.md`, which the app also shows
in its Acknowledgements window together with `Notices/`. No GPL or LGPL code
is compiled into NP2A.

Two build switches leave out code whose terms a distributor may want to
avoid (see "Build and test the package"); `Scripts/check-licenses` checks
built objects of either kind:

- `NP2A_FMGEN=0` leaves out fmgen, whose licence asks for consent before
  commercial use.
- `NP2A_SB16=0` leaves out the Sound Blaster 16 emulation (CT1741 DSP,
  CT1745 mixer, SB16 board). That code comes from NP21/W, and its licence
  changed over NP21/W's history (from GPL to BSD terms), so its provenance is
  less clear-cut than that of the rest of the core; a distributor who wants
  to be conservative can drop it. `Scripts/check-licenses` fails if an
  object built this way contains any CT1741, CT1745 or SB16 board symbol.

A third switch, `NP2A_MIDI=0`, leaves out NeiroKit, for no licence reason
(see "Build and test the package"). `THIRD-PARTY-NOTICES.md` quotes
NeiroKit's licence in every build; `Scripts/check-licenses` checks the quote
when `Vendor/NeiroKit` is checked out and says that it did not otherwise.
