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
  empty drive and offers to attach a hard disk image as IDE 0 and reset. Drop
  images on the window or on a drive in the toolbar, or open them from the
  Finder. The Drives menu has every floppy drive, the CD-ROM drive and
  Hard Disks… (Settings > Drives). File > New Disk Image… (⌘N) creates blank
  D88 or raw floppies and NHD, HDI, THD or VHD hard disks. Mounted images are
  kept as security-scoped bookmarks and come back at the next launch.
- **Keyboard:** keys are mapped by position for JIS, ANSI and ISO keyboards
  (detected, or chosen in Settings > Input). Option is GRPH, F11–F15 are
  vf1–vf5, 英数/かな are NFER/XFER (on ANSI/ISO keyboards optionally the
  left and right Command keys). Machine > Send Key sends STOP, COPY, HELP and
  other keys a Mac keyboard lacks. Edit > Paste as Keystrokes types the
  clipboard's ASCII text.
- **Mouse:** Machine > Capture Mouse (⇧⌘M) or a click on the screen captures
  the mouse; ⇧⌘M or switching to another app releases it.
- **Game controllers** drive the PC-98 joystick port or keyboard keys
  (Settings > Input).
- **State slots:** Machine > Save State / Load State, ten slots.
- **Settings** (⌘,): machine (model, CPU clock, memory, FPU), display (filter,
  aspect ratio, scanlines, LCD), sound (board, volumes, sample rate, buffer,
  fmgen), drives, input and files. Machine settings are stored in `np2a.ini`;
  settings that need a reset say so and offer Reset Now.

### ROM files

Put the ROM files of your own PC-98 into the app's ROM folder (Help > Show ROM
Folder in Finder, or Settings > Files). Because the app is sandboxed, it is
inside its container:

    ~/Library/Containers/io.github.shunnag.NP2A/Data/Library/Application Support/NP2A/ROMs/

`bios.rom` and `font.rom` are recommended; `sound.rom`, `itf.rom`,
`ide.rom` and the `2608_*.wav` rhythm samples are optional. Settings > Files
shows which ones were found. The same base folder holds `np2a.ini` and the
state slots (`States/`).

### Self-test

    NP2A.app/Contents/MacOS/NP2A --selftest <output-dir> [--frames N] [--floppy <image>]

runs the real session, Metal renderer and audio engine (muted) without a
window, using a throw-away base folder, and writes `screen.png` (rendered
offscreen by the Metal renderer at window resolution) and `report.json`
(frame rate, speed, audio statistics, renderer, core messages, key-mapping
checks). It exits 0 when every check passes, 1 when a check fails, 2 on a
setup error and 3 when it does not finish within 25 seconds. The sandbox
limits where it can write: the Debug build may also write below
`/private/tmp/`; a Release build only inside its container.
`swift run np2a-headless --write-test-floppy <path>` writes the small
original boot floppy that the tests use.

## Build and test the package

    git submodule update --init Vendor/NP2kai   # do not init its nested submodules
    swift build
    swift test
    swift run np2a-headless --frames 600 --output /tmp/boot.png
    swift build --triple arm64-apple-ios27.3 --sdk "$(xcrun --sdk iphoneos --show-sdk-path)" --target NP2Kit

`np2a-headless --help` lists the options. By default it uses a throw-away base
directory under the temporary directory, so it never writes into the
repository. The tests generate their disk images at run time in temporary
directories, including a floppy-boot regression test with an original boot
sector.

The fmgen FM sound generator (cisc's licence: free redistribution, consent
needed for commercial use) is compiled by default. Build without it with

    NP2A_FMGEN=0 swift build

which uses NP2's own OPN generator instead. Such builds still define
SUPPORT_FMGEN, because upstream's `pccore.c` only builds correctly with it,
but compile none of `sound/fmgen`: `Sources/NP2Core/port/nofmgen` and
`np2a_nofmgen.c` stand in for the fmgen wrapper API, and the port keeps fmgen
switched off. The app's Xcode project uses the package as a local package.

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
- `Scripts`: upstream-tracking and licence checks; `make-app-icon.swift` draws
  the placeholder app icon.
- `Notices/fmgen`: fmgen's licence readme and NP2kai's notes, shipped
  unmodified as fmgen requires.
- `Docs/port-contract.txt`: generated list of what the port layer must provide.

## Tracking upstream

`Scripts/bump-upstream` does the whole round:

    Scripts/bump-upstream                     # dry run against the tip of upstream's wx_alpha
    Scripts/bump-upstream --ref pinned        # the checks against the current pin
    Scripts/bump-upstream --ref <tag|commit>  # dry run against a given revision
    Scripts/bump-upstream --apply [--commit]  # move the submodule on a new branch

A dry run fetches upstream (unless `--no-fetch`), checks out the target in a
temporary worktree of the committed HEAD, updates `np2a_upstream.h` there and
runs `check-upstream-sources`, `swift build`, `check-licenses`,
`port-contract` (showing the diff of `Docs/port-contract.txt`) and
`swift test`. It also lists the upstream commits that touch `wx/`, `sdl/`,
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

## Continuous integration

`.github/workflows/ci.yml` runs the three checks, `swift build` and
`swift test` on the self-hosted Apple silicon runners (label
`shunnag-arm64`). `.github/workflows/upstream-watch.yml` runs a weekly
`bump-upstream` dry run against upstream's tip and writes a summary to the job
page. The app is not built in CI yet.

## Known issues

- Upstream's `diskdrv_hddbind()` loops over 8 SCSI units (`SCSIHDD_MAX`)
  while `np2cfg.scsihdd` holds 4 paths, so it reads the configuration fields
  after the array as image paths for units 4–7. NP2A does not patch upstream;
  the port drops the resulting "SCSI#4–7 file open error" messages. Apart
  from them no effect has been observed.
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
