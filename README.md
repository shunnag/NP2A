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

- macOS 27.3 or later on Apple Silicon (iOS 27.3 is a planned target)
- Xcode with the macOS/iOS 27.3 SDKs (Swift 6.4)

## Build and test

    git submodule update --init Vendor/NP2kai   # do not init its nested submodules
    swift build
    swift test
    swift run np2a-headless --frames 600 --output /tmp/boot.png

`np2a-headless --help` lists the options. By default it uses a throw-away base
directory under the temporary directory, so it never writes into the
repository.

The fmgen FM sound generator (cisc's licence: free redistribution, consent
needed for commercial use) is compiled by default. Build without it with

    NP2A_FMGEN=0 swift build

which uses NP2's own OPN generator instead.

## Layout

- `Vendor/NP2kai`: upstream NP2kai as a pristine git submodule. Never edit it.
- `Sources/NP2Core`: the core library target. `upstream` is a symlink to the
  submodule; `port` holds the NP2A port layer; `include/NP2A.h` is the C
  facade, the only interface Swift uses.
- `Sources/NP2Kit`: cross-platform Swift wrapper over the facade.
- `Sources/np2a-headless`: the headless command-line tool (macOS).
- `Tests/NP2KitTests`: the headless boot regression test.
- `Scripts`: upstream-tracking and licence checks.
- `Docs/port-contract.txt`: generated list of what the port layer must provide.

## Tracking upstream

The upstream source list and the define set live in one place, the marked
arrays at the top of `Package.swift`. After moving the submodule to a new
upstream commit:

1. `Scripts/check-upstream-sources` compares the list with upstream's
   CMakeLists.txt and reports added or removed files. Intentional omissions are
   listed with a reason in `Scripts/upstream-exclusions.txt`.
2. `Scripts/check-licenses` fails if a copyleft file or a forbidden define
   would be compiled.
3. `Scripts/port-contract` regenerates `Docs/port-contract.txt`; `git diff`
   then shows API drift between the core and the port layer.

## Licence

NP2A's own code is under the MIT licence (see `LICENSE`). The compiled
upstream code is under BSD-style and MIT licences, plus cisc's fmgen licence
when fmgen is enabled; see `THIRD-PARTY-NOTICES.md`. No GPL or LGPL code is
compiled into NP2A.
