# NP2A

NP2A is a native Apple-platform port of the NP2kai PC-9801/PC-9821 emulator
(https://github.com/AZO234/NP2kai). It builds the NP2kai IA-32 core (the
"np21kai" configuration) as a library with a native port layer written against
Apple system frameworks only (no SDL, no wxWidgets), and a Mac app on top.

**Status:** early and private. The Mac app runs the emulator with Metal video,
audio, keyboard, mouse and game controller input, floppy, hard disk and CD-ROM
images, state slots and a Settings window. The shared runtime (`NP2Kit`) also
builds for iOS, but there is no iOS app yet.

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

- **Disks:** File > Open Disk Image… (⌘O) puts floppy images into the first
  empty drive and offers to attach a hard disk image as IDE #0 and reset. Drop
  images on the window or on a floppy drive in the toolbar, or open them from
  the Finder. The Drives menu follows NP2kai for Windows: FDD1–FDD4 (Open…,
  Open Recent, Eject, Write Protect), then under Hard Disk one submenu per
  IDE unit set to hard disk (IDE #0–#3), the CD-ROM drive in its unit's place
  (Open…, Open Recent, Eject) and SCSI #0–#3 (Open…, Open Recent, Remove;
  hard disk changes take effect at the next reset, which NP2A offers), then
  New Hard Disk Image… and Hard Disks… (Settings > Drives). Each title shows
  the image's file name. The toolbar's FDD1 and FDD2, Hard Disk and CD-ROM
  (on machines that have one) buttons open the same menus. File > New Disk
  Image… (⌘N) creates blank D88 or raw floppies and NHD, HDI, THD or VHD hard
  disks. Mounted images are kept as security-scoped bookmarks and come back at
  the next launch.
- **Keyboard:** keys are mapped by position for JIS, ANSI and ISO keyboards
  (detected, or chosen in Settings > Input). Option is GRPH, F11–F15 are
  vf1–vf5, 英数/かな are NFER/XFER (on ANSI/ISO keyboards optionally the
  left and right Command keys). Machine > Send Key sends STOP, COPY, HELP and
  other keys a Mac keyboard lacks. Edit > Paste as Keystrokes types the
  clipboard's ASCII text.
- **Mouse:** Machine > Capture Mouse (⇧⌘M) or a click on the screen captures
  the mouse; ⇧⌘M or switching to another app releases it. The status bar says
  so while it is captured.
- **Game controllers** drive the PC-98 joystick port or keyboard keys
  (Settings > Input).
- **State slots:** Machine > Save State / Load State, ten slots.
- **Status bar:** the bar at the bottom of the window shows, on the left, a
  notice for a few seconds (state saved, sound unavailable, information from
  the core; VoiceOver reads it out), else the mouse capture hint, Paused or a
  pending reset; on the right, floppy drives 1 and 2 (3 and 4 while they hold
  a disk) with their access lamps, the hard disk lamp (all SASI/IDE and SCSI
  hard disks; the tooltip lists the attached images), the CD-ROM drive and
  its lamp (on machines that have one), speed and frame rate, sound output
  (sample rate, muted), the CAPS and カナ locks and mouse capture; where the
  window is narrow it drops the less important items. The lamps are access
  lamps: the core lights one when the emulated machine reads or writes that
  drive and keeps it lit for five frames (about 90 ms). Nothing is drawn over
  the picture. View > Hide Status Bar (⌘/) hides it; full screen shows only
  the picture. While the bar is hidden, and in full screen, notices and the
  capture hint go to the window subtitle. Actual Size (⌘1), Double Size (⌘2)
  and Triple Size (⌘3) make the picture exactly 1x, 2x or 3x with or without
  the bar; showing or hiding the bar resizes the window so that the picture
  keeps its size, and resizing keeps its aspect ratio.
- **Settings** (⌘,): machine (model, CPU clock, memory, FPU), display (filter,
  aspect ratio, scanlines, LCD), sound (board, volumes, sample rate, buffer,
  fmgen), drives, input and files. Machine settings are stored in `np2a.ini`;
  values out of range there are corrected when it is read. Volumes and the
  display settings take effect at once; the others at the next reset, which
  the pane offers (Reset Now). Restore Defaults at the bottom of each pane
  returns that pane's settings to their defaults (the core's, as on a machine
  without `np2a.ini`); it asks first when one of them takes effect only at a
  reset, and it never removes disk images, recent items or ROM files.

### ROM files

Put the ROM files of your own PC-98 into the app's ROM folder (Help > Show ROM
Folder in Finder, or Settings > Files). Because the app is sandboxed, it is
inside its container:

    ~/Library/Containers/io.github.shunnag.NP2A/Data/Library/Application Support/NP2A/ROMs/

`bios.rom` and `font.rom` are recommended; `sound.rom`, `ide.rom` and the
`2608_*.wav` rhythm samples are optional. Settings > Files
shows which ones were found. The same base folder holds `np2a.ini` and the
state slots (`States/`).

### Self-test

    NP2A.app/Contents/MacOS/NP2A --selftest <output-dir> [--frames N] [--floppy <image>]
        [--hdd <image>]... [--blank-hdd] [--base-dir <dir>] [--keys <script>] [--shot-every N]
        [--sample-rate HZ] [--switch-rate HZ@FRAME]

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
every pane is at its defaults (skipped with `--base-dir` or a
`--sample-rate` other than the default). After the run, `settingsRestore`
changes, pane by pane, a setting that takes effect at once and one that takes
effect at a reset (where the pane has them) and the pane's preferences, and
restores the pane's defaults. The check fails unless only the second made a
reset pending and made the window ask first, the pane's settings and
preferences are then the defaults, and the attached hard disk images are the
same; without `--base-dir` it also reads the `np2a.ini` it saved.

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

It exits 0 when every check passes, 1 when a check fails, 2 on a setup error
and 3 when it does not finish in time (about 1.5 times the frames' real time
plus 25 seconds). The app is sandboxed, so every path must be inside its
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

    git submodule update --init Vendor/NP2kai   # do not init its nested submodules
    swift build
    swift test
    swift run np2a-headless --frames 600 --output /tmp/boot.png
    swift build --triple arm64-apple-ios27.3 --sdk "$(xcrun --sdk iphoneos --show-sdk-path)" --target NP2Kit

`np2a-headless --help` lists the options. By default it uses a throw-away base
directory under the temporary directory, so it never writes into the
repository, and runs as fast as it can (`--realtime` paces it). Besides
`--fdd` it takes `--hdd` (repeatable), `--cd`, `--rom-dir`, `--keys`,
`--mouse`, `--wav` (records all audio), `--shot-every N` with `--shot-dir`,
and `--print-text`; its summary reports the audio peak and RMS level overall
and per 1000 frames, so that a run shows whether the machine made a sound. The tests generate their disk images at run time in temporary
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
a build `np2a_has_feature(NP2A_FEATURE_SB16)` is false, Settings offers no
SB16 boards, a machine set to one runs without a sound board, and a state
saved with an SB16 board does not load (the machine is reset, with an error
message). Both switches can be combined; give each combination its own
`--scratch-path` so that the builds do not replace each other's products.
The `optionalFeaturesMatchTheBuild` test checks a build against its
switches; to check a state from a build with SB16 in one without it, run

    NP2A_TEST_SB16_STATE=/tmp/sb16.s0 swift test --filter optionalFeaturesMatchTheBuild
    NP2A_SB16=0 NP2A_TEST_SB16_STATE=/tmp/sb16.s0 swift test --scratch-path /tmp/np2a-nosb16 --filter optionalFeaturesMatchTheBuild

The app's Xcode project uses the package as a local package, with both
switches at their defaults.

## Layout

- `Vendor/NP2kai`: upstream NP2kai as a pristine git submodule. Never edit it.
- `Sources/NP2Core`: the core library target. `upstream` is a symlink to the
  submodule; `port` holds the NP2A port layer; `include/NP2A.h` is the C
  facade, the only interface Swift uses.
- `Sources/NP2AudioRender`: the real-time audio render block (C; Swift cannot
  run on the real-time audio thread).
- `Sources/NP2Kit`: the cross-platform runtime: `Core` (facade wrapper),
  `Session` (emulation thread, pacing, frame store), `Presentation` (Metal
  renderer and the SwiftUI screen view), `Audio`, `Input` (keyboard, mouse,
  game controllers) and `Library` (ROM folder, bookmarks, settings).
- `Sources/np2a-headless`: the headless command-line tool (macOS).
- `App/macOS`, `NP2A.xcodeproj`: the Mac app.
- `Tests/NP2KitTests`: the package tests (Swift Testing).
- `Scripts`: upstream-tracking, licence and settings-map checks;
  `make-app-icon.swift` draws the placeholder app icon.
- `Notices/fmgen`: fmgen's licence readme and NP2kai's notes, shipped
  unmodified as fmgen requires.
- `Docs/port-contract.txt`: generated list of what the port layer must provide.
- `Docs/settings-map.tsv`: where each Windows and NP2A setting is offered
  (see `Scripts/check-settings-map`).

## Tracking upstream

`Scripts/bump-upstream` does the whole round:

    Scripts/bump-upstream                     # dry run against the tip of upstream's wx_alpha
    Scripts/bump-upstream --ref pinned        # the checks against the current pin
    Scripts/bump-upstream --ref <tag|commit>  # dry run against a given revision
    Scripts/bump-upstream --apply [--commit]  # move the submodule on a new branch

A dry run fetches upstream (unless `--no-fetch`), checks out the target in a
temporary worktree of the committed HEAD, updates `np2a_upstream.h` there and
runs `check-upstream-sources`, `swift build`, `check-licenses`,
`port-contract` (showing the diff of `Docs/port-contract.txt`),
`check-settings-map` and `swift test`. It also lists the upstream commits that touch `wx/`, `sdl/`,
`CMakeLists.txt` or `LICENSES/` and the compiled upstream sources that change.
`--apply` does the same in this checkout on a new branch (`upstream/<hash>`);
`--commit` commits the result if every check passes. It never pushes. See
`Scripts/bump-upstream --help`.

What the checks cover:

1. `Scripts/check-upstream-sources` compares the source list and the defines
   (the marked arrays at the top of `Package.swift`) with upstream's
   CMakeLists.txt and reports any difference that
   `Scripts/upstream-exclusions.txt` does not explain with a reason, and checks
   that `NP2KAI_GIT_HASH` in `Sources/NP2Core/port/include/np2a_upstream.h`
   names the submodule's revision.
2. `Scripts/check-licenses` fails if a copyleft file or a forbidden define
   would be compiled, if a built object contains code from such a file, or if
   `THIRD-PARTY-NOTICES.md` no longer quotes the licences of what is compiled.
3. `Scripts/port-contract` regenerates `Docs/port-contract.txt`; `git diff`
   then shows API drift between the core and the port layer.
4. `Scripts/check-settings-map` checks `Docs/settings-map.tsv`, which maps
   every key of the Windows frontend's ini tables (`windows/ini.cpp` and the
   tables of its other sections, read from the submodule's HEAD) and every
   key of `np2a.ini` to where NP2A offers it: a Settings pane, the Advanced
   pane, planned for a pane, gated on a feature NP2A lacks, not applicable on
   the Mac (naming the Mac equivalent), dead or hidden. It fails on an
   unmapped or stale key, on a read-only (PFRO) key, which is what "hidden"
   means on Windows, not marked so, and on a dead or hidden status that does
   not match the HIDDEN flags in `np2a_ini.c`; it prints the keys per status
   and how many are still planned.

## Continuous integration

CI is defined but **not enabled yet**: it needs self-hosted Apple silicon
runners with the label `shunnag-arm64`, and none is registered for this
repository. Until runners are registered, both workflows run only when
started by hand (Actions > Run workflow), and such a run waits for a runner;
nothing runs on push, pull request or schedule. Each workflow file keeps its
intended triggers as a commented block to restore once runners exist.

- `.github/workflows/ci.yml`: the four checks, `swift build` and
  `swift test` (intended: on push to main and on pull requests).
- `.github/workflows/upstream-watch.yml`: a `bump-upstream` dry run against
  upstream's tip with a summary on the job page (intended: weekly).

The app is not built in CI. Until CI is enabled, run the checks and tests
locally as described above.

## Known issues

- Upstream's `diskdrv_hddbind()` loops over 8 SCSI units (`SCSIHDD_MAX`)
  while `np2cfg.scsihdd` holds 4 paths, so at every reset it reads the
  configuration fields after the array (`fontfile`, `biospath`,
  `hdrvroot`, ...) as image paths for SCSI IDs 4–7, and opens any that names
  a disk image. NP2A does not patch upstream: the port drops the resulting
  "SCSI#4–7 file open error" messages, and the facade disconnects IDs 4–7
  after every reset, frame and state load, so no image stays attached there
  (`CoreFacadeTests.scsiUnitsFourToSevenStayDisconnected`). The rest of the
  reset that opened such an image still saw it: if it was the only SCSI
  disk, the SCSI interface stays installed, without disks, until the next
  reset.
- Linking prints "reducing alignment of section __DATA,__common". The core's
  large global arrays are common symbols; the warning is harmless.
- Serial, parallel, MIDI, network and host CD drives are not supported yet
  (the port reports "no device").
- New THD and VHD hard disk images contain only a header, as upstream's
  disk creation code writes them; NHD and HDI images are allocated in full.
  Booting a guest from a new THD or VHD image has not been tried.

## Licence

NP2A's own code is under the MIT licence (see `LICENSE`). The compiled
upstream code is under BSD-style and MIT licences, plus cisc's fmgen licence
when fmgen is enabled; see `THIRD-PARTY-NOTICES.md`, which the app also shows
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
