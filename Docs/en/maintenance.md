# Development and maintenance

[NP2A](../English.md) · [All documentation](../README.md) · [日本語](../ja/maintenance.md)

[Build guide](build.md) · [App tests](testing.md) · [NP2kai patches](../../Patches/NP2kai/README.md#english)

## Source tree

NP2A builds two libraries from NP2kai and runs one at a time. The Mac app uses SwiftUI and AppKit with Metal for video.

| Location | Responsibility |
| --- | --- |
| [App/macOS](../../App/macOS/) | Windows, menus, settings and app self-tests |
| [Sources/NP2Kit](../../Sources/NP2Kit/) | Core access, sessions and pacing, presentation, audio, input, settings and files |
| [Sources/NP2CoreAPI](../../Sources/NP2CoreAPI/) | Header-only C interface shared by both cores |
| [Sources/NP2Core](../../Sources/NP2Core/) | PC-9821 IA-32 core (`np21kai`). The port lives in `port/` and patched copies in `patched/`. |
| [Sources/NP2Core98](../../Sources/NP2Core98/) | PC-9801 i286 core (`np2kai`). Symlinks share upstream sources, the port and patched copies. |
| [Sources/NP2AudioRender](../../Sources/NP2AudioRender/) | Real-time audio rendering in C and the active core’s function table |
| [Sources/np2a-headless](../../Sources/np2a-headless/) · [Tests/NP2KitTests](../../Tests/NP2KitTests/) | macOS command-line tool and Swift Testing suites |
| [Tests/CoreBench](../../Tests/CoreBench/) · [Scripts/benchmark-core](../../Scripts/benchmark-core) | Boot sectors and test drivers for comparing the optimisations on all three CPUs |
| [Scripts/benchmark-app](../../Scripts/benchmark-app) | [Process CPU time](testing.md#compare-whole-app-cpu-time), rendering and audio statistics in real-time Mac app runs |
| [App/Version.xcconfig](../../App/Version.xcconfig) · [Scripts/app-version](../../Scripts/app-version) | [Version numbering](build.md#reading-the-version) and verification against upstream history |
| [Scripts/export-core-patch](../../Scripts/export-core-patch) | [Export a standalone patch](../../Patches/NP2kai/README.md#上流に適用する--standalone-patch) for the pinned upstream NP2kai revision |
| [Scripts/export-sound-patch](../../Scripts/export-sound-patch) · [Scripts/test-ymfm](../../Scripts/test-ymfm) · [Scripts/test-fmgen](../../Scripts/test-fmgen) | [Sound patch and tests](sound.md) for PCM, pitch, gain and state |
| [Scripts/test-core-patch](../../Scripts/test-core-patch) | Build and compare upstream Libretro or SDL3 cores with and without the exported patch on Apple silicon |

[NP2A.h](../../Sources/NP2CoreAPI/include/NP2A.h) defines the C API. After editing it, run `Scripts/gen-core-api` to regenerate `NP2ACoreAPI.h` and `np2a_entry.c`. Swift calls the function table returned by each core’s entry point. To keep their state independent the two libraries export only `np2a_core_ia32` and `np2a_core_i286` respectively.

## Update dependencies

Keep the submodules in [.gitmodules](../../.gitmodules) unmodified. Normal builds use verified revisions. When updating, track the tip of NP2kai’s `wx_alpha` branch, the tip of ymfm-fix’s `main` branch, the latest stable NeiroKit and Sparkle releases and the latest stable major tag of `actions/checkout`.

```sh
Scripts/check-dependencies
```

This command contacts the upstream repositories and compares their references with the Git index, checkouts and workflow files. It leaves files untouched and returns 1 on differences.

### NP2kai

Choose a check with [Scripts/bump-upstream](../../Scripts/bump-upstream).

| Target | Command |
| --- | --- |
| Tip of the tracked branch | `Scripts/bump-upstream` |
| Pinned commit | `Scripts/bump-upstream --ref pinned --no-fetch` |
| Specific branch, tag or commit | `Scripts/bump-upstream --ref <ref>` |

The default is a dry run in a temporary worktree of committed HEAD. Uncommitted edits are excluded. The script fetches upstream references unless using `--no-fetch` or `--ref pinned`. It updates `np2a_upstream.h` and patched copies, checks, builds and tests both cores, then reports changes relevant to the port and compiled sources.

When NP2kai touches a file associated with a [local NP21/W change](../../Patches/NP2kai/np21w.md), the update report lists the patch number, affected files and regression test. Check these even when the patch still applies. `Scripts/review-np21w <kai-commit> --without 0117 0142` compares patched files and related paths with a trial that omits those patches only on the candidate revision.
Before a Kai update exists, use `Scripts/review-np21w --simulate 0117 0142` to apply those changes first at the pin, replay the remaining patches and compare the final bytes.

`Scripts/app-version --update` refreshes the three upstream fields in [Version.xcconfig](../../App/Version.xcconfig) from `np2ver.h`, the latest NP21/W revision merged into NP2kai ([rev.103/104 example](https://github.com/AZO234/NP2kai/commit/a14bb65f3f4d8a77850fe50344099811b01f0226)), and the pinned commit date in its recorded time zone. The update stops on missing history or an unfamiliar merge title. Advance `CURRENT_PROJECT_VERSION` once per distributed NP2A build. Both editions share this number.

To apply an update in a clean checkout, run `Scripts/bump-upstream --apply`. This leaves the submodule and generated file changes on a new branch. Add `--commit` to commit only after all checks pass. The script never pushes. Run `Scripts/bump-upstream --help` for details.

After updating the core, run `Scripts/benchmark-core --repeat 0` for a [differential check](performance.md). Add `--baseline-through 37` to keep optimisations through 0037 in the reference and isolate later changes. Inspect both paths if upstream changed instruction timings, address translation, VRAM dispatch or GDC status reads, even when the patches applied cleanly.

Use `Scripts/test-core-vectors --data out/cpu-vectors --download` to check recorded hardware results. Compare the [per-opcode counts](../core-vectors.tsv) when updating upstream so that inherited discrepancies stay visible. Enable `hardware_vectors` in the manual CI workflow to run this comparison and fail with a diff if any counts change.

### ymfm-fix

Preview a candidate with `git -C Vendor/ymfm-fix fetch origin main` and `Scripts/test-ymfm --candidate FETCH_HEAD`. The [update and design guide](ymfm-fix.md) maps upstream functions to the corresponding code and tests. Read the [experimental record and rejected approaches](ymfm-experiments.md) before changing block sizes, silence checks or NEON thresholds.

After advancing `Vendor/ymfm-fix`, check the dependency revision in `0027`, the [notice](../../Notices/ymfm-fix.txt) and the [sound guide](sound.md). `Scripts/patch-upstream` applies the [SSG and FM patches](../../Patches/ymfm-fix/) to regenerate `np2_ssg.h` and `np2_operators.h` in `Sources/NP2Core/ymfm/`. Review the clocks, attenuation tables, operator assignment and save format, then rerun `Scripts/test-ymfm --sanitize` and the [standalone builds](sound.md).

### NeiroKit

1. Check out the stable release tag in `Vendor/NeiroKit`. Update the submodule reference and release numbers in the [third-party notices](../../THIRD-PARTY-NOTICES.md) together.
2. Run `swift test` and `Scripts/build-mac --test` to verify mixer levels and state restoration in both modes and check the bundled notice.
3. To see the version in the running app, hold Option and choose **Help → Copy Diagnostics**.

Compare playback using the same music, SoundFont and mixer settings. Starting with 0.7, each 50 units of SF2 initial attenuation reduce the level by 2 dB, down from 5 dB. Version 0.15.0 changed velocity-dependent brightness in SF2 2.01 banks, stereo positioning, GS reverb and XG equalisation. Version 0.17.0 processes compatible pairs of voice filters together on Apple silicon and changes note-off lookup. Version [0.18.0](https://github.com/shunnag/NeiroKit/tree/8138d4bacbc009358296d290e88f81eb4bcc64a2) changes GS and XG master volume and tuning, as well as repeated notes in GS. Include chords and repeated note-offs and check that a fade to zero ends in silence.

Version [0.19.0](https://github.com/shunnag/NeiroKit/tree/c6a7dc4fa771f841ef0d323190de6fd1a6aded7a) adds XG VL controls, MU settings and per-port Active Sensing. The new option to substitute GM programs for missing VL voices stays off. Like NP2kai, NP2A filters guest MIDI real-time bytes before the synthesizer. On both machines, [`realTimeBytes`](../../Tests/NP2KitTests/MIDITests.swift) checks that a held note survives more than 420 ms without further input after FEh arrives inside Note On.

[0.21.0](https://github.com/shunnag/NeiroKit/releases/tag/0.21.0) changes playback of edited GS tones, SoundFont controller modulation and note releases. Check existing MIDI states and the level of the standard bank when updating.

[0.25.0](https://github.com/shunnag/NeiroKit/releases/tag/0.25.0) indexes active voices by part for controller and key events. Versions 0.22 through 0.24 also changed XG VL part assignment and tuning, mono/poly switching and percussion rendering. NP2A leaves the optional VL breath assignment off. Keep the SoundFont and volume fixed when comparing continuous playback and states from the version that shipped with 0.21.0 on both machines.

[0.26.0](https://github.com/shunnag/NeiroKit/tree/0.26.0) changes live Core MIDI 2.0 input. NP2A feeds guest MIDI bytes directly into NeiroCore. When upgrading, resume states saved during GM, GS and XG playback in the previous release and check program selection, held notes and volume on both machines.

The update to [NeiroKit 0.29.0](https://github.com/shunnag/NeiroKit/tree/0.29.0) includes changes to voice rendering on Apple silicon, XG and XGlite electronic drums, and GS Gate Reverb.

[0.34.0](https://github.com/shunnag/NeiroKit/releases/tag/0.34.0) includes faster voice replacement for dense chords and key scaling for level and brightness on XG VL voices. NP2A sends the guest’s MIDI byte stream directly and leaves the live performance option `refreshesInputDuringRender` unused. Changing VL key scaling from its defaults adds four bytes of settings to the snapshot. `vlKeyScalingAcrossBankAndState` edits these parameters, switches SoundFonts and reloads a state on each machine.

With [0.48.0](https://github.com/shunnag/NeiroKit/releases/tag/0.48.0), GS and XG use whole semitones for pitch bend range. `guestBendRange` measures the output frequency, including cents in GM. `sgPartAssignmentAcrossBankAndState` changes the SG part assignment in XG and checks bank switches and state restoration on each machine, including explicitly disabling all slots.

[0.50.0](https://github.com/shunnag/NeiroKit/releases/tag/0.50.0) updates SoundFont sample interpolation, reuse of filtered pairs and the processing of early reflections in XG. For build 19, check the preset and restored pitch in ten states produced by 0.48.0 across the two machine types.

[0.51.0](https://github.com/shunnag/NeiroKit/releases/tag/0.51.0) adds GM2 tone selection. Value 10 is available on the MPU-PC98II and each S-MPU port. Values 0–9 keep their meanings. Run `gm2ToneSelection` on both machines to check automatic and explicit selection, fallback to the GM program, independent drum selection and the pitch after loading a state. For build 20, also load states saved with 0.48.0 and 0.50.0.

[0.52.0](https://github.com/shunnag/NeiroKit/releases/tag/0.52.0) changes XG effects selection. For SoundFont bank 125, the program number and preset name must both match. On both machines, `xgEffectSelection` sends XG System On to the MPU-PC98II and checks that bank MSB 64, LSB 0, program 34 selects `Wind Gust`. LSB 1 must leave that patch unselected. The fixture uses a synthetic sine so the test can check its frequency after restoring a state. Build 21 also loads states from 0.48.0, 0.50.0 and 0.51.0.

Use these commands with the same directory to save a held note with a generated test SoundFont before an update and load it afterwards.

```sh
states=$(mktemp -d)
NP2A_TEST_MIDI_STATE_WRITE="$states" swift test -c release --filter MIDIStateCompatibilityTests
# Update the dependencies before loading the states.
NP2A_TEST_MIDI_STATE_READ="$states" swift test -c release --filter MIDIStateCompatibilityTests
```

The test covers the default setting, GM, GS (SC-88), XG and XGlite on both machines. It checks the restored program and pitch and prints peak levels for comparison.

### Sparkle

Verify the version and SHA-256 of the [stable Sparkle distribution](https://github.com/sparkle-project/Sparkle/releases/latest). Update `SPARKLE` and `SHA256` in [Scripts/release-mac](../../Scripts/release-mac) and the link in the [notices](../../THIRD-PARTY-NOTICES.md). Review changes to [sandbox integration](https://sparkle-project.org/documentation/sandboxing/) and [signed feeds](https://sparkle-project.org/documentation/).

[App/Updates.plist](../../App/Updates.plist) belongs to the distribution build. Only that build enables `NP2A_SPARKLE` and adds the framework, licence, installer entitlements and update settings. The app downloads updates using its own network permission and invokes the Sparkle installer through XPC. Neither [fmgen builds](fmgen.md) nor local standard builds fetch Sparkle.

## Local checks and CI

Run these in order from the repository root.

```sh
Scripts/patch-upstream --check
Scripts/test-patch-order
Scripts/test-ymfm
Scripts/test-fmgen
Scripts/check-upstream-sources
Scripts/gen-core-api --check
Scripts/port-contract --check
Scripts/check-settings-map
Scripts/check-menu-map
Scripts/check-appcast
Scripts/test-core-devices
Scripts/test-core-sse
Scripts/test-core-pcmp
Scripts/test-core-x87
Scripts/test-core-clocks
swift build
Scripts/check-core-isolation
Scripts/check-licenses
swift test
```

| Check | Where to look for differences |
| --- | --- |
| `patch-upstream` | [Local patches](../../Patches/NP2kai/README.md#english), `NP2A-PATCHED-SOURCES` in `Package.swift` and the patched copies |
| `test-patch-order` | [Note format](../../Patches/NP2kai/README.md#解説の書式) and [review order](../../Patches/NP2kai/review.md). Use `--notes-only` to check notes, links and review rows without a submodule checkout. |
| `check-upstream-sources` | Upstream CMake, [Package.swift](../../Package.swift) sources and defines, [exclusions](../../Scripts/upstream-exclusions.txt), `NP2KAI_GIT_HASH` and the app's upstream version fields |
| `gen-core-api` | C API declarations and generated function table |
| `port-contract` | Interfaces required of the port. Regenerate [IA-32](../port-contract.txt) and [i286](../port-contract-i286.txt) without `--check` and inspect the diff. |
| `check-settings-map` | The [settings map](../settings-map.tsv), Windows INI tables and each core’s `np2a_ini.c` |
| `check-menu-map` | The [menu map](../menu-map.tsv), Windows resources and commands added at runtime |
| `check-appcast` | Japanese and English summaries, release links and Version History. No signing key required. |
| `check-core-isolation` | Public, common and weak symbols of `NP2Core.o` and `NP2Core98.o` in each products directory |
| `check-licenses` | Compiled sources, object symbols, [third-party notices](../../THIRD-PARTY-NOTICES.md) and excluded files |

The `pc9821` and `pc9801` columns of the settings map distinguish `live` (in use), `unused` (saved only) and `absent` (missing from that core’s table). Its `status` describes the pane, unavailable features and hidden settings. Menu rows use `present`, `missing` or `not-applicable`. Each map script can list its inputs with `--list`.

Run `Scripts/test-core-devices` for PCI and Cirrus, `Scripts/test-core-sse` for register aliasing and packed shifts and `Scripts/test-core-clocks` for RDTSC after a timer change. With build 16 in the local Git history, `Scripts/benchmark-cirrus-scanout --asan` compares cursor redraws pixel by pixel against that build.

Both GitHub Actions workflows run manually via `workflow_dispatch` and need a matching self-hosted Apple silicon runner. There are no push, pull request or scheduled triggers.

- [CI](../../.github/workflows/ci.yml) builds and tests the default package, the optional fmgen build and an `NP2A_MIDI=0` configuration without a NeiroKit checkout. It also checks the exported performance patch against upstream Libretro in two pixel formats across twelve workloads, including playback progress and partial screen updates. Test the Mac app separately on a local machine.
- [Upstream watch](../../.github/workflows/upstream-watch.yml) performs a dry run. For the default `head` target it also reports dependency differences.

## Publish the official app

1. Increase `CURRENT_PROJECT_VERSION` beyond every previous release. Sparkle compares this integer. Keep it increasing even when the upstream version or date changes. Run `Scripts/app-version --check` to get the version. Summarise the changes and any upgrade precautions in `Docs/ja/releases/<version>.md` and `Docs/en/releases/<version>.md`. Run `Scripts/check-dependencies` again before release. Review any new changes for compatibility, run the checks above and commit the release changes.
2. Use a Developer ID Application certificate, a [notarytool Keychain profile](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution) and the NP2A Sparkle key in the `io.github.shunnag.NP2A` Keychain account. If multiple Developer ID certificates exist, specify a SHA-1 fingerprint in `NP2A_SIGN_IDENTITY`. Keep a secure backup of the private key outside the repository. If it goes missing, restore the original key.
3. Run `git config --local --get np2a.notaryProfile` to look up the profile name recorded for this repository. Replace `your-notary-profile` below with that name or the name you used in Keychain. To remember the name locally, run `git config --local np2a.notaryProfile "your-notary-profile"`. Keep passwords and keys in Keychain. Omit `--notarize` to stop after signing and testing.

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
export NP2A_NOTARY_PROFILE="your-notary-profile"
Scripts/check-dependencies && Scripts/release-mac --notarize
version=$(Scripts/app-version --check)
Scripts/check-appcast "out/releases/$version/appcast.xml"
(cd "out/releases/$version" && shasum -a 256 -c SHA256SUMS)
```

The script checks both cores for the absence of fmgen, inspects the signed release and runs a signed copy in a dedicated test container. After notarization it staples the ticket, packages the ZIP and signs and verifies both ZIP and feed. Files go to `out/releases/<version>/`. The script neither overwrites an existing release nor uploads anything to GitHub.

[Sparkle](https://sparkle-project.org/documentation/publishing/) displays Markdown embedded in the appcast’s `description` elements. The script appends a link to the release in each language and sets `fullReleaseNotesLink` for Version History. Editing the GitHub release body alone leaves the embedded text unchanged. If you change the feed, sign it again and regenerate `SHA256SUMS`.

4. Create an annotated `v<version>` tag on the tested commit and push the branch and tag. Use the tag for a GitHub release. Attach exactly `NP2A-<version>.zip`, `appcast.xml` and `SHA256SUMS` and mark it latest. Keep the signed files byte-for-byte intact.
5. Download the [latest feed](https://github.com/shunnag/NP2A/releases/latest/download/appcast.xml) and its ZIP without authentication. Compare both with the signed files. Extract the ZIP and run `xcrun stapler validate NP2A.app`, `spctl --assess --type execute -vv NP2A.app` and `Scripts/test-mac --bundle-only /path/to/NP2A.app`.

**Use `--latest=false` for SoundFonts and other non-app releases.** The updater fetches `appcast.xml` from the latest GitHub release.

## Host the optional SoundFont

Review the [bank source](midi.md#standard-bank-download) and [licence notice](../../Notices/FluidR3_GM_GS.txt). Supply the unmodified SF2 and a new output directory.

```sh
Scripts/package-fluidr3 /path/to/FluidR3_GM_GS.sf2 /path/to/new-directory
```

The [script](../../Scripts/package-fluidr3) verifies the original size and SHA-256 digest, stores the notice in the gzip header and a separate file, then verifies the decompressed result.

- Put `FluidR3_GM_GS.sf2.gz` and `FluidR3_GM_GS.txt` at `soba.dev/assets/soundfonts/` and in the dedicated GitHub release `fluidr3-1`. Anonymous downloads require a public release.
- Keep the bank out of the app and Git history. Use a versioned release asset for fallback. If the archive changes, update the URL and tag and check the size and digest in [StandardSoundFont](../../Sources/NP2Kit/Library/StandardSoundFont.swift).
- Preferences use `NP2A.soundFont.source` for the choice and `NP2A.soundFont.path` and `NP2A.soundFont.bookmark` for the custom file. Each mode’s `sf2_file` mirrors the active path.

## Icons and documentation images

Finder and the running PC-9821 use `Neko98-Ra43`. The PC-9801 Dock icon is `Neko98-RA2` or, after enabling 1.44 MB support and resetting, `Neko98-DAU2`. These [static light and dark images](../../App/macOS/Assets.xcassets/LegacyIcons/) cannot reproduce Clear or Tinted. The appearance check reads the undocumented `AppleIconAppearanceTheme` preference. Use `-NP2ADockIcon Neko98-RA2` or `-NP2ADockIcon Neko98-DAU2` in a Debug launch to inspect them.

Refresh the [documentation images](../images/) from the [app self-test](testing.md#run-a-custom-test). Use `bundle-icon-512.png` for `np2a.png` and the Japanese and English `devices.png` captures for `devices-ja.png` and `devices-en.png`. Check that no personal filenames or paths are visible.
