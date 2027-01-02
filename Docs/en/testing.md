# Testing the Mac app

[NP2A](../English.md) · [All documentation](../README.md) · [日本語](../ja/testing.md)

Use `Scripts/test-mac` for a [built Mac app](build.md) and `swift test` for the package.
See [core performance and compatibility](performance.md) to compare the same inputs with and without the optimisations.
See [FM synthesis](sound.md) for PCM comparisons and timing against the previous version.

## Check both machines

```sh
Scripts/test-mac
```

The [script](../../Scripts/test-mac) checks the signature of `out/NP2A.app`, the download entitlement, the standard bank notice and the absence of bundled banks. It boots generated media on PC-9821 and PC-9801 and checks input, video, FM sound, save states and mode switching. Normal tests stay offline.

On success, look for paths to each `report.json` and the lines `pc9821 OK` and `pc9801 OK`. On failure check the exit code and `failures`.

## Check the font and ROM switches without hardware images

```sh
swift build -c release --product np2a-headless
Scripts/test-font "$(swift build -c release --show-bin-path)/np2a-headless" --output "$(mktemp -d)/specimen"
Scripts/test-core-devices
```

To test ROM selection with several names that differ only in case, pass a writable directory on a case-sensitive volume. The tests create and remove a private subdirectory for each machine.

```sh
NP2A_TEST_ROM_ROOT=/Volumes/CaseSensitive swift test -c release --filter romNamesFromOtherSystems
```

[The font test](../../Scripts/test-font) boots an original IPL that writes kana, kanji, alphanumerics and symbols to text VRAM. It checks both machines with an empty read-only ROM folder, a missing font name, Hiragino Sans W3, and a synthetic external font switched on and off. Omit `--output` and its argument to skip keeping the PNGs. [The device test](../../Tests/CoreBench/Devices/rom.inc) checks the underlying memory immediately after reset without executing the dummy option ROMs.

To reproduce NP2A Dot 16, compare the result of `Scripts/generate-dot16 /path/to/DotGothic16-Regular.ttf | cmp - Sources/NP2Core/port/dot16.h` using [the pinned source](https://github.com/fontworks-fonts/DotGothic16/tree/14517183ab2f75e8bccafc5a0bff6685d268c687). Normal builds need no TTF download or installation. The generated font is under [OFL 1.1](../../Notices/NP2A-Dot-16.txt).

## Run a custom test

The [self-test](../../App/macOS/SelfTest.swift) uses the app’s session, Metal renderer and muted audio output without showing a window. This example boots a generated floppy and saves a state during scripted input.

```sh
out/NP2A.app/Contents/MacOS/NP2A --selftest - --core pc9821 --test-floppy --frames 660 \
  --keys '300:n,312:p,324:2,336:a,450:o,462:k' --save-state 410
```

`--selftest -` creates a fresh temporary directory in the app container and prints its path after `NP2A_SELFTEST_OUTPUT=`. If you specify paths, use locations inside `~/Library/Containers/io.github.shunnag.NP2A/Data/` (or `~/Library/Containers/io.github.shunnag.NP2A.fmgen/Data/` for fmgen). Debug builds also accept `/private/tmp/`.

| Option | Behaviour |
| --- | --- |
| `--core pc9821` / `--core pc9801` | Select the core. The default is `pc9821`. |
| `--frames N` | Run N frames in real time. The default is 400. |
| `--playback-only` | Stop after the screenshot and playback report, skipping subsequent UI and device checks. Incompatible with `--switch`. |
| `--playback-timeout N` | Set a positive whole-second limit for `--playback-only`. The default is `10 + 1.5 × frames ÷ 56.4` seconds. The timer stops during system sleep. The report records the limit in `playbackLimitSeconds`. |
| `--presentation-window` | Show `--playback-only` in a nonactivating panel without routing input. The default is offscreen. |
| `--presentation-start N` | Show the panel after frame N. Requires `--presentation-window` and a positive frame number before the end. |
| `--report-only` | With `--selftest -`, print the JSON report on stdout after `NP2A_SELFTEST_REPORT=`. On exit, remove this run's temporary folder, including its screenshots, saved state and report. An explicit output path is rejected before the test starts. For repeated tests, run `Scripts/test-mac --report-only`. |
| `--core-bench` | Used by `Scripts/benchmark-app` with `--selftest -`. Reads a 1,024-byte boot sector from stdin. Cannot use other disks or an existing base directory. |
| `--test-floppy` / `--floppy PATH` | Generate a keyboard echo disk with a 440 Hz FM tone or insert a read-only floppy in FDD1. Choose one. |
| `--hdd PATH` | Repeat to attach compatible disks to IDE or SASI, then SCSI. The machine resets before execution. |
| `--blank-hdd` | Create a blank 5 MB `blank.hdi` in the output directory and attach it first. Omit floppies to test the hard disk lamp. |
| `--base-dir DIR` | Read existing `np2a.ini` and `ROMs/`. Settings are not saved. NP2A may add `ROMs/README.txt` and `States/`. |
| `--keys SCRIPT` | Send input at specific frames through the app’s keyboard controller. |
| `--mouse SCRIPT` | Send mouse input to the guest at specific frames. Requires `--playback-only` in the app. |
| `--shot-at N` | Capture a frame. Requires `--playback-only`. Repeat for distinct numbers from 1 through `--frames`. |
| `--shot-every N` | Write the PC-98 framebuffer to `frame-NNNNNN.png` every N frames. |
| `--sample-rate HZ` | Select 11025, 22050, 44100, 48000, 88200 or 96000 Hz. Default 44100. |
| `--switch-rate HZ@FRAME` | Change the rate and reset at the specified frame without saving the change. |
| `--save-state FRAME` | Write `state.np2s` and check audio afterwards. |
| `--switch` | After the run, test mode switches with separate preferences and files. |

The frame for `--switch-rate` and `--save-state` must precede the end of the run. The floppy starts playing about 250 frames after boot or reset. Leave at least one complete sampling interval of one second after a save.

## Replay a core workload in the Mac app

Use `Scripts/test-mac` first to create the app container. This example runs the same synthetic floppy as the PC-9821 core benchmark, with continuous screen updates and FM.

```sh
run=$(mktemp -d "$HOME/Library/Containers/io.github.shunnag.NP2A/Data/tmp/NP2A-run.XXXXXXXX")
Scripts/benchmark-core --case mixed --write-disk "$run/mixed.hdm"
out/NP2A.app/Contents/MacOS/NP2A --selftest "$run/report" --playback-only --core pc9821 \
  --floppy "$run/mixed.hdm" --sample-rate 96000 --frames 1800
```

`--write-disk` accepts one synthetic `--case` and requires a new filename. Use `overlay` for text over graphics or `score` for continuous playback with retrace waits. Both also run on PC-9801. Check `renderer` in `report.json` for screen updates and `audio.underruns` and `audio.droppedFrames` for audio starvation or skipped samples.

### Compare whole-app CPU time

```sh
Scripts/build-mac --test
Scripts/benchmark-app --baseline-through 37 --repeat 5 > app-times.tsv
Scripts/benchmark-app --x87 --repeat 4 > x87-app-times.tsv
```

[benchmark-app](../../Scripts/benchmark-app) builds a temporary reference and alternates it with the standard app you just built. The first example uses performance patches through 0037 and ordinary texture uploads in the reference. Omitting the number excludes all performance patches from that reference. To compare only the upload paths, use the highest performance patch number in your checkout.

The script runs `mixed` on PC-9821 and PC-9801, plus `overlay` and `score` on PC-9821, for 1,800 frames at 96 kHz. Five pairs take about 25 minutes across 40 runs. Each row shows CPU seconds in `cpu_s`. Check `elapsed_s`, acquired frames, dropped presents, audio underruns and discarded samples alongside CPU time. These runs are paced in real time.

The second example uses `--x87` to keep rendering identical. By default its reference keeps performance patches through 0099 and all fixes, including precision control. The script runs `x87-madd53`, `x87-div` and `x87-3d` on PC-9821 and checks that every run of each workload uses the same upload path and completes the same number of guest iterations (`guest_progress`).

In both modes the app creates a temporary disk, boots it read-only, checks that it is unchanged, returns the report on stdout and removes the temporary files. The script needs no access to the app's container.

#### Interpreting skipped frames

`framesNotShown` counts images replaced by a newer one before the renderer could acquire them. `droppedPresents` counts refreshes where the renderer had work but could not draw. When the first counter rises, check `renderer.refreshSource` in the app's JSON report and divide `refreshes` by `seconds` in each entry of `intervals`.

We ran PC-9801 `mixed` in four alternating pairs on an M4 Max with a 120 Hz display. Both versions used shared buffers. We added only the benchmark input and output to the [build 13 sources](https://github.com/shunnag/NP2A/tree/v0.86.104.260905.13). All eight runs completed 122,638 guest loops each with no dropped presents, audio underruns, discarded audio frames or resynchronisation.

| Build | Replaced frames per run | Total / published | Lowest observed refreshes per second in each run |
| --- | --- | ---: | --- |
| Build 13 | 20, 36, 2, 2 | 60 / 6,472 | 72.6, 69.0, 110.3, 115.6 |
| Through 0106 | 0, 16, 0, 33 | 49 / 6,472 | 119.1, 76.2, 118.9, 57.8 |

Replacements clustered in intervals with fewer display callbacks. Run-to-run variation is too large to infer a change in rendering performance.

## Replay input

[The headless tool](build.md#run-without-a-window) accepts the same `--keys` script. Separate `FRAME:KEY[+HOLD]` entries with commas. For example, `600:RETURN,900:DOWN,905:z+40` presses Return after 600 frames, Down after 900 and Z after 905. The default hold is six frames. The Z in this example lasts 40. A second is about 56.4 frames.

Overlap holds to make chords, as in `100:SHIFT+12,102:1`. Key names are case-insensitive.

| Group | Names |
| --- | --- |
| Characters and codes | Letters, digits and `0x00`–`0x7f` |
| Navigation and editing | `ESC RETURN SPACE TAB BS UP DOWN LEFT RIGHT HOME ROLLUP ROLLDOWN INS DEL` |
| Modifiers, conversion and special keys | `SHIFT CTRL GRPH CAPS KANA XFER NFER STOP COPY HELP` |
| Function keys | `F1`–`F10`, `VF1`–`VF5` |
| Keypad | `KP0`–`KP9`, `KPPLUS KPMINUS KPASTERISK KPSLASH KPEQUALS KPCOMMA KPPERIOD` |
| Punctuation | `MINUS CARET YEN AT LBRACKET RBRACKET SEMICOLON COLON COMMA PERIOD SLASH UNDERSCORE` |

The app and `np2a-headless` share the same `--mouse` syntax. Use `FRAME:DX/DY` for relative motion, `FRAME:@X/Y` for a seamless pointer position (0–65535 per axis) and `FRAME:L[+HOLD]` or `FRAME:R[+HOLD]` to hold a button for six frames by default.

In the app, `--playback-only --frames 90 --mouse '12:@32768/32768,15:L+2,33:4/-5' --shot-at 45 --shot-at 90` clicks at the centre, moves by a relative offset and captures frames 45 and 90. A frame that also matches `--shot-every` is saved once. Both `--mouse` and `--shot-at` are incompatible with `--core-bench`.

## Read the results

`screen.png` is rendered offscreen with Metal. `report.json` records results, the screen, core messages, keys, audio, rendering and settings checks. Some fields depend on the build and options.

| Field | What to look for |
| --- | --- |
| `result`, `failures` | Outcome and failure messages |
| `appVersion`, `includesFMGen` | [Full version](build.md#reading-the-version) and whether the running core includes fmgen |
| `machineType`, `coreVersion`, `apiVersion`, `neiroKitVersion` | Machine and component versions |
| `processCPUSeconds`, `elapsedSeconds` | CPU time across all app threads during active playback, including rendering and audio, and elapsed wall time in seconds. CPU time excludes setup, work during pauses and execution on the GPU. |
| `framesRun`, `speedPercent`, `screen`, `keys` | Frames, speed, text screen and input. The example shows `NP2A BOOT TEST OK` on row 12 and `np2aok` on row 14. |
| `mouse`, `screenshots` | Counts of mouse events sent and skipped at or after the last frame, and paths of saved frames |
| `intervals` | Roughly once per second, `endFrame`, `frames`, `seconds`, `framesPerSecond`, display counts and pre-mute `audioPeak` and `audioRMS` (1.0 is full scale) |
| `renderer` | Refresh, publication, upload, draw and missed presentation counts |
| `audio.rateSwitch` | Agreement between the core and output rates and between the queue and pacer targets before and after a switch. Audio statistics cover the period after the switch. |
| `stateSave` | Save result, `peakBefore`, `peakImmediatelyBefore`, `peakAfter` and `intervalsAfter`. Silence after a save fails the check if audio was playing immediately before it. |
| `machineTypeSwitch` | Cancelling, per-mode settings, drives, icons, recent images, write protection, states, shared SoundFont and recovery from a failed start |

### Rendering and interface checks

`newDiskSheet` compares the initial sheet with one rendered with “Leave the boot sector empty” selected. The option starts off for HDI and NHD and is hidden for other formats. The test also saves the NHD sheet in `new-disk.png`.

An offscreen `CAMetalLayer` follows display refreshes up to 120 Hz. A 120 Hz timer takes over when no display is available or no refresh arrives for half a second. The test cannot count actual presentations by the window server.

- `refreshes` counts update requests. `idleRefreshes` counts requests with nothing new to draw. `framesPublished` counts changed pictures and can be zero on a still screen.
- `uploads` counts pictures acquired by the renderer. Of these, `sharedFrames` used shared memory. Subtract the two to find the number of extra texture copies. `framesNotShown` counts pictures replaced before acquisition and `draws` counts rendered pictures.
- `droppedPresents` combines `droppedBusy` (GPU busy) and `droppedNoDrawable` (no drawable available). Published frames with no acquisitions or no draws fail the run.
- `statusBar` checks first-launch centring, actual and double sizes, visibility, hit testing, notices, speed and access lamps. Runs of 300 frames or more check lamp activity for the boot medium.
- `settingsDefaults` and `settingsRestore` cover initial values, restoration, pending resets, retained disks and saved settings. The initial defaults check is skipped for an existing base directory or a non-default initial sample rate.
- `settingsAdvanced`, `settingsPanes` and `boardSheets` cover localisation, pane sizes and board options. `menus`, `keyMapping`, `machineControls`, `recentImages` and `hardDiskMessage` cover help, keyboard input, mode controls, history and disk errors.
- `appIcon` checks the app and per-mode Dock icons. `midi` uses a generated bank and checks playback, indicators, panic and restoration. The output directory also contains images such as `help.png` and `devices.png`.

### Exit codes

| Code | Meaning |
| --- | --- |
| 0 | Passed |
| 1 | A check failed or the run exceeded 1.5 times the requested real-time duration plus 10 seconds. |
| 2 | Argument or setup error |
| 3 | Overall timeout. Add 40 seconds to the run limit and a further 60 seconds for `--switch`. |

### Diagnosing a black screen

While the screen is black, hold Option and choose **Help → Copy Diagnostics**. Check the `[Video]` section.

- `Latest published frame` shows whether the store has received a picture, whether it is all black, or whether only the one-pixel border has colour. This check runs on request and records no image or pixel values.
- `Window presentation` is `confirmed` once Metal reports a presentation. The check restarts when the window becomes visible again. A confirmation can refer to an earlier picture.
- Copy the report again a few seconds later. If the frame number changes, compare `refreshes`, `uploads` and `draws` under `Renderer activity` to see where updates stop. A still picture can keep the same number.

Set `NP2A_TRACE_BLACK_FRAMES=1` to count the images handed to the renderer during playback. The report contains the total in `publications.total` and the number with all visible RGB components zero in `publications.black`. Row padding and the unused byte of each pixel are ignored. Leave scanning off for speed measurements.

The `--presentation-window` option uses the regular window's screen view. The report sets `renderer.windowPresented` when Metal supplies a nonzero presentation time for an image. An entirely black image can pass this check.

`renderer.windowRetries` counts repeat submissions of the same picture after Metal reports a presentation time of zero. A static picture gets up to seven retries at increasing intervals between display refreshes. A newer picture takes priority.

This example starts offscreen and opens the panel at frame 300 to check that even a static picture appears.

```sh
NP2A_TRACE_BLACK_FRAMES=1 out/NP2A.app/Contents/MacOS/NP2A --selftest - --report-only \
    --playback-only --test-floppy --frames 360 --presentation-window --presentation-start 300
```

On a Mac with an active display, run `NP2A_TEST_PRESENTATION=1 Scripts/test-mac --report-only` to include the visible panel test.

### Separating frame transfer delays from audio underruns

In the app self-test report, `audio.underruns` counts calls that ran short after playback began. `audio.underrunFrames` counts the missing stereo frames in those calls. A request for 256 frames that receives only 128 adds one underrun and 128 missing frames. Divide by `audio.sampleRate` for seconds. The interval field is `audioUnderrunFrames`. Priming, silent fast forward and frames dropped to limit latency are excluded.

The self-test records audio from the last periodic sample to the end of playback in `audio.partialInterval`. Rates and save checks still use only the full seconds in `intervals`. If the audio output stayed the same, add the partial interval to the full ones to check total underruns, padded frames and dropped frames.

Launch the app with `NP2A_TRACE_PACING=1` to sample normal-speed frames. It keeps the worst examples of late starts, time in the core, CPU time on the emulation thread, the difference between elapsed and CPU time, publication time and increases in the underrun counter. It also keeps the first twelve frames with underruns. One frame can qualify more than once. Each sample prints two lines to stdout at shutdown. Times are in nanoseconds.

- `NP2A_PACING` gives the frame number, lateness, elapsed core time, post-core time, queued and target audio frames, and cumulative underruns.
- `NP2A_PUBLICATION` gives the frame number, start, end of core work, end of publication, thread CPU durations for core and publication, framebuffer ready, end of the copy decision, start of lock wait, lock acquired, lock released, dirty and resized flags, message count, queued audio frames at start and new underruns. The three lock timestamps are zero when no copy took place.
- `NP2A_AUDIO_DROP` reports a latency trim between consecutive normal-speed samples. It gives the frame number, end time, time since the previous sample, time with no observed increase in rendered audio through the previous sample, previous and current queue levels, target level and increase in dropped frames. The last four values count audio frames. The trace keeps the first twelve observations and the largest later increase. The audio thread runs independently, so these samples cannot establish the exact callback timing or duration of a device stall.

Elapsed time beyond thread CPU time includes waits and scheduling delays. No pixel data or message text is logged.

## Check memory after repeated machine changes

The command-line test alternates PC-9821 and PC-9801, checks the boot message and shutdown on each start, and drains temporary objects before sampling the process footprint after each pair.

```sh
swift run -c release np2a-headless --switch-stress 12000 --frames 420
```

One M4 Max run completed all 24,000 starts with a footprint increase of about 1.1 MiB between the first pair and the end. The previous command held temporary objects until exit and grew by about 69.7 MiB in the same test. These numbers describe the headless test process and include memory the allocator may reuse.

## Check Windows 2000 Setup for PC-9800

The optional [boot test](../../Scripts/test-core-win2000) requires your own Japanese Windows 2000 Professional PC-9800 CD image (December 1999), Xcode, Python 3 and 7-Zip (`7zz` or `7z`). Substitute your local ISO path.

```sh
Scripts/test-core-win2000 --iso "/path/to/PC-9800.iso" --matrix
Scripts/test-core-win2000 --iso "/path/to/PC-9800.iso" --matrix --baseline-through 99
```

The test uses a PC-9821 with a Pentium III, 64 MB of extended memory and 16-bit I/O addressing. It reads four setup floppies from the CD and creates temporary 1,024 MB HDI and NHD images. Setup detects the machine automatically. With `--matrix`, the test also selects both single-CPU 10 MHz entries on the F5 menu, including the second timer option. The CPU speed stays the same.

For each selection, the test compares per-frame CPU and audio records and the final RAM checksum across both disk formats. It stops at the licence prompt or an unexpected screen. It never installs Windows or enters a product key. See also [how to prepare a disk](disks.md#prepare-for-windows-2000-for-pc-9800).

The second command adds a reference build without performance patches after 0099. It boots 12 times across three machine selections, two image formats and two builds. All four traces for each selection must agree.

These results use NP2kai `5939e0c` with patches through 0106, a 2.4576 MHz clock at 16× and 44.1 kHz audio. The RAM CRC32 covers the first 64 MiB except the hardware region at A0000h–FFFFFh.

| Setup selection | Frames to the licence prompt | RAM CRC32 |
| --- | ---: | --- |
| Automatic | 13,235 | `04e99fc2` |
| 10 MHz | 13,996 | `4e783038` |
| 10 MHz with second timer | 14,063 | `076f550c` |

## Optional live downloads

Only these tests contact external servers and download the bank to a temporary directory. You can skip them for routine checks.

```sh
NP2A_TEST_FLUIDR3=1 Scripts/test-mac
NP2A_TEST_FLUIDR3_BACKUP=1 swift test --filter liveSoundFontFallback
```

The first checks download, switching and removal in the signed app. The second simulates a timeout at soba.dev and verifies a download from a [fallback source](midi.md#standard-bank-download).
