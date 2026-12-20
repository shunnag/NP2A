# Building NP2A

[NP2A](../English.md) · [All documentation](../README.md) · [日本語](../ja/build.md)

[Getting started](../English.md) covers the shortest path to the Mac app. This guide covers verified builds, Swift packages and optional components.

## Prepare the source tree

- Use Apple silicon (arm64), macOS 27.3 or later and Xcode with the macOS 27.3 SDK and Swift 6.4. [Package.swift](../../Package.swift) declares Swift tools version 6.2.
- Use Git to obtain the source tree, which includes submodules and symlinks. Run commands from the repository root.

```sh
git clone https://github.com/shunnag/NP2A.git
cd NP2A
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
```

The VST3 SDK and CMake modules nested inside NP2kai are unnecessary. They are excluded even when present in a recursive checkout. Normal builds use the checked-out revisions.

## Mac app

Local builds omit the updater. To add fmgen, follow the [dedicated build and setup guide](fmgen.md).

```sh
Scripts/build-mac --test
open out/NP2A.app
```

[build-mac](../../Scripts/build-mac) checks the local patches and C API, builds Release and verifies the signature. The app is locally signed and uses App Sandbox and Hardened Runtime.

| Goal | Command |
| --- | --- |
| Build the app | `Scripts/build-mac` |
| Build and check both modes | `Scripts/build-mac --test` |
| Build and test the optional version in `out/fmgen/NP2A.app` | `Scripts/build-mac --fmgen --test` |
| Recheck an existing app | `Scripts/test-mac` or `Scripts/test-mac /path/to/NP2A.app` |
| Regenerate sources after changing patches, then build and test | `Scripts/build-mac --refresh-patches --test` |

The script puts the result in `out/NP2A.app` and moves the previous local build to `.build/NP2A-mac/Previous-*/`. With `--test`, replacement happens only after the tests pass. See [app tests](testing.md) for coverage and reports.

In Xcode, run the shared `NP2A` scheme in [NP2A.xcodeproj](../../NP2A.xcodeproj). Ordinary Xcode builds use the checked-in patched sources. Read the [patch instructions](../../Patches/NP2kai/README.md#english) before using `--refresh-patches`, which overwrites those copies.

### Reading the version

About NP2A and Copy Diagnostics show the full version. In `0.86.104.260905.12`, `0.86` is the NP2 base, `104` is the [NP21/W revision](https://github.com/SimK98/np21w/blob/main/version.html), `260905` is the date of the [pinned NP2kai commit](https://github.com/AZO234/NP2kai/commit/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7) (5 September 2026), and `12` is the NP2A build number. The edition that includes fmgen displays `0.86.104.260905.12f` regardless of the selected sound engine.

Run `Scripts/app-version` or `Scripts/app-version --fmgen` to check before building. The app stores the full string in `NP2AVersion` in `Info.plist`. The macOS [version](https://developer.apple.com/documentation/bundleresources/information-property-list/cfbundleshortversionstring) and [build number](https://developer.apple.com/documentation/bundleresources/information-property-list/cfbundleversion) are `0.86.104` and `12` respectively.

## Swift package and tests

```sh
swift build
swift test
swift run np2a-headless --frames 600 --output .build/boot.png
```

[NP2Kit](../../Sources/NP2Kit/) is the shared runtime for the app and command-line tool. The tests generate temporary media, including a floppy with a custom boot sector. They need no ROMs or operating system images.

You can also build the arm64 library with the iOS 27.3 SDK. There is no iOS app.

```sh
swift build --triple arm64-apple-ios27.3 --sdk "$(xcrun --sdk iphoneos --show-sdk-path)" --target NP2Kit
```

### Run without a window

Use `swift run np2a-headless --help` for all options. The tool uses a temporary base directory by default, runs as fast as possible and reports audio peak and RMS overall and per 1,000 frames.

| Goal | Options |
| --- | --- |
| Choose a machine and speed | `--core pc9821` (default), `--core pc9801`, `--realtime` |
| Attach media | `--fdd`, `--hdd` (repeatable), `--cd` (PC-9821), `--rom-dir` |
| Replay input | [`--keys` and `--mouse`](testing.md#replay-input) |
| Capture video, text or audio | `--output`, `--shot-every N` with `--shot-dir`, `--print-text`, `--wav` |
| Exercise repeated mode changes | `--switch-stress N` boots generated media in both cores and drains temporary objects after each pair. It reports memory at the start, after the first cycle and at the end, plus the sampled peak. Optionally add `--soundfont`. |

To create a test floppy and check keyboard input on a PC-9801, run these commands.

```sh
swift run np2a-headless --write-test-floppy .build/np2a-test.hdm
swift run np2a-headless --core pc9801 --fdd .build/np2a-test.hdm --frames 660 --keys '300:n,312:p,324:2,336:a' --print-text --output .build/pc9801.png
```

The text output should show `NP2A BOOT TEST OK` on row 12 and `np2a` on row 14.

## Optional components

The default build includes [ymfm-fix](sound.md), SB16 and MIDI. You can add fmgen at build time. Give each SwiftPM configuration a separate `--scratch-path`.

```sh
NP2A_FMGEN=1 swift build --scratch-path .build/fmgen
NP2A_SB16=0 swift build --scratch-path .build/no-sb16
NP2A_MIDI=0 swift build --scratch-path .build/no-midi
```

- **fmgen** — `NP2A_FMGEN=1` adds the optimised fmgen engine. The initial selection is still ymfm-fix. With an OPN board selected, choose the engine in Sound settings and reset the machine. OPL3 always uses ymfm-fix.
- **Sound Blaster 16** — Disabling SB16 excludes `SUPPORT_SOUND_SB16` and `NP2A-SB16-SOURCES`. The compatibility header `np2a_nosb16.h` supplies only types and IDs. A configuration selecting SB16 starts without a sound board. Loading a state saved with SB16 reports an error and resets the machine.
- **MIDI** — The default links NeiroCore from [NeiroKit](https://github.com/shunnag/NeiroKit). The C API requires 0.9.0 or later. The [third-party notices](../../THIRD-PARTY-NOTICES.md) give the pinned version. Tests and `np2a-headless` also link NeiroTestSupport. A build with `NP2A_MIDI=0` needs no `Vendor/NeiroKit` and leaves MIDI ports disconnected.

`optionalFeaturesMatchTheBuild` compares enabled features with the build options. To test a state across builds with and without SB16, run these commands in order.

```sh
NP2A_TEST_SB16_STATE="$PWD/.build/sb16.s0" swift test --filter optionalFeaturesMatchTheBuild
NP2A_SB16=0 NP2A_TEST_SB16_STATE="$PWD/.build/sb16.s0" swift test --scratch-path .build/no-sb16 --filter optionalFeaturesMatchTheBuild
```

## Before distribution

Read the [licence](../../LICENSE) and [third-party notices](../../THIRD-PARTY-NOTICES.md). The app displays the bundled notices under **Help → Acknowledgements**.

- Include the [BSD-3-Clause notice for ymfm-fix](../../Notices/ymfm-fix.txt). If you add fmgen, review its conditions on commercial use and include the [original files and change notice](../../Notices/fmgen/).
- The Sound Blaster 16 code comes from NP21/W and has a history of licence changes. To exclude it from a distribution, build with `NP2A_SB16=0`. [Scripts/check-licenses](../../Scripts/check-licenses) checks for any remaining CT1741, CT1745 or SB16 board symbols.
- The NeiroKit notice remains in builds without MIDI. `Scripts/check-licenses` compares it with the original when the submodule is available and reports when that check is skipped.

Keep ROMs, fonts, sound samples, disk images and SoundFont banks out of the repository. The [maintenance guide](maintenance.md#local-checks-and-ci) covers dependency and licence checks.
