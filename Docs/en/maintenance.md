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

[NP2A.h](../../Sources/NP2CoreAPI/include/NP2A.h) defines the C API. After editing it, run `Scripts/gen-core-api` to regenerate `NP2ACoreAPI.h` and `np2a_entry.c`. Swift calls the function table returned by each core’s entry point. To keep their state independent the two libraries export only `np2a_core_ia32` and `np2a_core_i286` respectively.

## Update dependencies

Keep the submodules in [.gitmodules](../../.gitmodules) unmodified. Normal builds use verified revisions. When updating, track the tip of NP2kai’s `wx_alpha` branch, the latest stable NeiroKit release and the latest stable major tag of `actions/checkout`.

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

To apply an update in a clean checkout, run `Scripts/bump-upstream --apply`. This leaves the submodule and generated file changes on a new branch. Add `--commit` to commit only after all checks pass. The script never pushes. Run `Scripts/bump-upstream --help` for details.

### NeiroKit

1. Check out the stable release tag in `Vendor/NeiroKit`. Update the submodule reference and release numbers in the [third-party notices](../../THIRD-PARTY-NOTICES.md) together.
2. Run `swift test` and `Scripts/build-mac --test` to verify mixer levels and state restoration in both modes and check the bundled notice.
3. To see the version in the running app, hold Option and choose **Help → Copy Diagnostics**.

Compare playback using the same music, SoundFont and mixer settings. Starting with 0.7, each 50 units of SF2 initial attenuation reduce the level by 2 dB, down from 5 dB. Version 0.15.0 changed velocity-dependent brightness in SF2 2.01 banks, stereo positioning, GS reverb and XG equalisation.

## Local checks and CI

Run these in order from the repository root.

```sh
Scripts/patch-upstream --check
Scripts/check-upstream-sources
Scripts/gen-core-api --check
Scripts/port-contract --check
Scripts/check-settings-map
Scripts/check-menu-map
swift build
Scripts/check-core-isolation
Scripts/check-licenses
swift test
```

| Check | Where to look for differences |
| --- | --- |
| `patch-upstream` | [Local patches](../../Patches/NP2kai/README.md#english), `NP2A-PATCHED-SOURCES` in `Package.swift` and the patched copies |
| `check-upstream-sources` | Upstream CMake, [Package.swift](../../Package.swift) sources and defines, [exclusions](../../Scripts/upstream-exclusions.txt) and `NP2KAI_GIT_HASH` |
| `gen-core-api` | C API declarations and generated function table |
| `port-contract` | Interfaces required of the port. Regenerate [IA-32](../port-contract.txt) and [i286](../port-contract-i286.txt) without `--check` and inspect the diff. |
| `check-settings-map` | The [settings map](../settings-map.tsv), Windows INI tables and each core’s `np2a_ini.c` |
| `check-menu-map` | The [menu map](../menu-map.tsv), Windows resources and commands added at runtime |
| `check-core-isolation` | Public, common and weak symbols of `NP2Core.o` and `NP2Core98.o` in each products directory |
| `check-licenses` | Compiled sources, object symbols, [third-party notices](../../THIRD-PARTY-NOTICES.md) and excluded files |

The `pc9821` and `pc9801` columns of the settings map distinguish `live` (in use), `unused` (saved only) and `absent` (missing from that core’s table). Its `status` describes the pane, unavailable features and hidden settings. Menu rows use `present`, `missing` or `not-applicable`. Each map script can list its inputs with `--list`.

Both GitHub Actions workflows run manually via `workflow_dispatch` and need a matching self-hosted Apple silicon runner. There are no push, pull request or scheduled triggers.

- [CI](../../.github/workflows/ci.yml) builds and tests the default package and an `NP2A_MIDI=0` configuration without a NeiroKit checkout. Test the Mac app separately on a local machine.
- [Upstream watch](../../.github/workflows/upstream-watch.yml) performs a dry run. For the default `head` target it also reports dependency differences.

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
