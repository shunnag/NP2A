# NP2A

NP2A is a native Apple-platform port of the NP2kai PC-9801/PC-9821 emulator
(https://github.com/AZO234/NP2kai). It builds the NP2kai IA-32 core (the
"np21kai" configuration) as a library with a native port layer written against
Apple system frameworks only (no SDL, no wxWidgets).

**Status:** early and private. There is no GUI yet; the package currently
provides the emulator core, a small Swift wrapper and a headless command-line
tool used for regression testing.

**No ROMs are included.** NP2A does not ship any BIOS, font, sound ROM or disk
image, and none may be committed to this repository. Without ROM files the core
runs on its built-in BIOS emulation and synthesises its character font from a
system font through CoreText.

## Requirements

- macOS 27.3 or later on Apple Silicon. The library targets also build for
  iOS 27.3 (arm64); nothing runs on iOS yet.
- Xcode with the macOS/iOS 27.3 SDKs (Swift 6.4; the manifest needs tools
  version 6.2 or later)

## Build and test

    git submodule update --init Vendor/NP2kai   # do not init its nested submodules
    swift build
    swift test
    swift run np2a-headless --frames 600 --output /tmp/boot.png
    swift build --triple arm64-apple-ios27.3 --sdk "$(xcrun --sdk iphoneos --show-sdk-path)" --target NP2Kit

`np2a-headless --help` lists the options. By default it uses a throw-away base
directory under the temporary directory, so it never writes into the
repository.

The fmgen FM sound generator (cisc's licence: free redistribution, consent
needed for commercial use) is compiled by default. Build without it with

    NP2A_FMGEN=0 swift build

which uses NP2's own OPN generator instead. Such builds still define
SUPPORT_FMGEN, because upstream's `pccore.c` only builds correctly with it,
but compile none of `sound/fmgen`: `Sources/NP2Core/port/nofmgen` and
`np2a_nofmgen.c` stand in for the fmgen wrapper API, and the port keeps fmgen
switched off.

## Layout

- `Vendor/NP2kai`: upstream NP2kai as a pristine git submodule. Never edit it.
- `Sources/NP2Core`: the core library target. `upstream` is a symlink to the
  submodule; `port` holds the NP2A port layer; `include/NP2A.h` is the C
  facade, the only interface Swift uses.
- `Sources/NP2Kit`: cross-platform Swift wrapper over the facade.
- `Sources/np2a-headless`: the headless command-line tool (macOS).
- `Tests/NP2KitTests`: the headless boot regression test.
- `Scripts`: upstream-tracking and licence checks.
- `Notices/fmgen`: fmgen's licence readme and NP2kai's notes, shipped
  unmodified as fmgen requires.
- `Docs/port-contract.txt`: generated list of what the port layer must provide.

## Tracking upstream

The upstream source list and the define set live in one place, the marked
arrays at the top of `Package.swift`. After moving the submodule to a new
upstream commit:

1. Update `NP2KAI_GIT_HASH` and `NP2KAI_GIT_TAG` in
   `Sources/NP2Core/port/include/np2a_upstream.h`.
2. `Scripts/check-upstream-sources` compares the source list and the defines
   with upstream's CMakeLists.txt and reports any difference that
   `Scripts/upstream-exclusions.txt` does not explain with a reason.
3. `Scripts/check-licenses` fails if a copyleft file or a forbidden define
   would be compiled, if a built object contains code from such a file, or if
   `THIRD-PARTY-NOTICES.md` no longer quotes the licences of what is compiled.
4. `Scripts/port-contract` regenerates `Docs/port-contract.txt`; `git diff`
   then shows API drift between the core and the port layer.

## Known issues

- Every reset reports "SCSI#7 file open error". Upstream's `diskdrv_hddbind()`
  loops over 8 SCSI slots (`SCSIHDD_MAX`) while `np2cfg.scsihdd` holds 4
  paths, so it reads the configuration fields after the array as image paths.
  NP2A does not patch upstream; apart from the message no effect has been
  observed.
- Linking prints "reducing alignment of section __DATA,__common". The core's
  large global arrays are common symbols; the warning is harmless.
- Serial, parallel, MIDI, joystick, network and host CD drives are not
  supported yet (the port reports "no device").

## Licence

NP2A's own code is under the MIT licence (see `LICENSE`). The compiled
upstream code is under BSD-style and MIT licences, plus cisc's fmgen licence
when fmgen is enabled; see `THIRD-PARTY-NOTICES.md`. No GPL or LGPL code is
compiled into NP2A.
