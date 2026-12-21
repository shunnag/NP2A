# Build NP2A with fmgen on your Mac

[NP2A](../English.md) · [日本語](../ja/fmgen.md) · [FM synthesis](sound.md) · [Build guide](build.md)

The [official download](https://github.com/shunnag/NP2A/releases/latest) uses ymfm-fix. If you want to hear how the same OPN board sounds with fmgen, you can build an app that lets you choose between the two engines. The fmgen edition is source-only. There is no downloadable fmgen binary, update checker or automatic installer.

This walkthrough uses the source for build 14 of the standard edition. **0.86.104.260905.14f** in About NP2A means fmgen is available. The default engine is still ymfm-fix. Step 4 shows how to switch.

## 1. Prepare your Mac

- Use a Mac with Apple silicon and macOS 27.3 or later.
- Install [Xcode](https://developer.apple.com/xcode/) with the macOS 27.3 SDK and Swift 6.4 in Applications. Launch it once to accept the licence and finish installing components.
- Open Terminal. Run the commands below in the same window. `DEVELOPER_DIR` selects Xcode for this shell session only.

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
uname -m
xcodebuild -version
xcrun --sdk macosx --show-sdk-version
xcrun swift --version
git --version
/usr/bin/python3 --version
```

Look for `arm64`, an Xcode version, SDK 27.3 or newer, Swift 6.4, Git and Python 3. The app is signed locally. No paid developer membership, update signing key or PC-98 disk is required for these steps.

## 2. Get NP2A and the pinned dependencies

The commands create a new `NP2A-fmgen` folder in your home directory. If you already have one, choose a new name in both `git clone` and `cd`. The source ZIP on GitHub omits the contents of the submodules, so use Git.

```sh
cd "$HOME"
git clone --branch v0.86.104.260905.14 https://github.com/shunnag/NP2A.git NP2A-fmgen
cd NP2A-fmgen
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
Scripts/app-version --fmgen
```

Git may report a `detached HEAD` when checking out a tag. This is expected. The last command should print `0.86.104.260905.14f`. NP2kai already includes fmgen. The repository supplies the local patches.

## 3. Build and test the app

```sh
Scripts/build-mac --fmgen --test
```

The first build can be quiet for a while. `--fmgen` adds the engine. `--test` verifies the signature and boots both machines with generated media to check keyboard input, video, audio, save states and more. Look for `pc9821 OK`, `pc9801 OK` and the final path ending in `out/fmgen/NP2A.app`.

```sh
plutil -extract NP2AVersion raw out/fmgen/NP2A.app/Contents/Info.plist
open -R "$PWD/out/fmgen/NP2A.app"
```

Finder selects the app you just built. You can copy it to a dedicated folder such as `~/Applications/NP2A-fmgen/`. Both editions are named `NP2A.app`, so keep them in different folders.

**Before switching editions**, save your work in the guest, quit NP2A and back up your disk images and important states. The fmgen build has its own container, `io.github.shunnag.NP2A.fmgen`. It does not automatically import the standard edition’s settings, ROMs, SoundFonts or resume data. See [file locations](disks.md#roms-and-saved-files) and select the files you need in the new app. Never open a writable disk image in both apps at once.

## 4. Select fmgen

```sh
open "$PWD/out/fmgen/NP2A.app"
```

1. Check the trailing `f` in **NP2A → About NP2A**. For a second check, open Help, hold **Option**, choose **Copy Diagnostics** and paste into a text editor. Look for `fmgen yes` under `Core features`.
2. Save your work in the guest, then choose **Machine → Machine Mode** to select the PC-9801 or PC-9821.
3. In **NP2A → Settings… → Sound**, select an OPN board your software supports, such as **PC-9801-86**.
4. Under **FM and SSG engine**, select **fmgen**. Save your work, then choose **Machine → Reset…** (**⌥⌘R**) to apply the setting.

The engine is set separately for each machine. Repeat the steps in the other mode if needed. OPL3 always uses ymfm-fix. [MIDI and SoundFonts](midi.md) have separate controls.

## 5. Update or return to the standard edition

- **Build a newer version.** Find the NP2A tag on the [releases page](https://github.com/shunnag/NP2A/releases). Repeat steps 2 and 3 with that tag and a fresh folder name. Keep your previous app until the new one works. The `fluidr3-1` tag is for the SoundFont only.
- **Continue in the standard edition.** An fmgen state needs the fmgen build. Open it there and use the guest software to save your progress to disk. Wait for writes to finish and quit. Boot the same disk in the standard app, then use the guest’s load command. Avoid resuming an older state against the changed disk.
- **Loading a state changes the sound.** States restore the engine in use when they were saved. Save your work and reset to apply the current engine setting again. See [FM synthesis](sound.md).

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| `xcodebuild` points to Command Line Tools | Open the full Xcode app, then repeat the `export` line in step 1 in this Terminal window. |
| `Scripts/build-mac` is missing | Run `cd "$HOME/NP2A-fmgen"` or change to the folder you chose in step 2. |
| Missing files under `Vendor` or a patch mismatch | Run `git submodule status`. For lines starting with `-` or `+`, save any local changes and repeat the submodule command in step 2. |
| No `f` suffix | Build with `--fmgen` and open `out/fmgen/NP2A.app` directly. A normal Xcode build uses the standard configuration. |
| No engine selector | Check the `f` suffix and select a board with an OPN chip. |
| Only `Dock tile: the reset does not show the bundle's icon` fails | The icon reset check can fail in a temporary directory. Try a fresh checkout under your home directory as in step 2 and repeat step 3. |
| A self-test fails | Inspect `failures` in the reported `report.json`. See [app tests](testing.md). |

Read the [original fmgen licence and modification notes](../../Notices/fmgen/) and [third-party notices](../../THIRD-PARTY-NOTICES.md) for licensing details.
