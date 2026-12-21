# FM synthesis

[Documentation](../README.md) · [日本語](../ja/sound.md) · [Settings](settings.md) · [Core performance and compatibility](performance.md)

Both the PC-9801 and PC-9821 use [ymfm-fix](https://github.com/madscient/ymfm-fix/tree/7c4ea3ad08693ca853f82a27ca3fc9792aecfcc5) by default. The standard build needs no engine selection.

See [Build NP2A with fmgen](fmgen.md) for setup and engine selection. The two editions store settings and resume data separately.

## Mixer and engine choice

- In Settings → Sound, the FM and SSG controls take effect immediately. Each goes from 0 to 128 with a reference setting of 64. SSG provides square waves and noise. Lower the levels if many loud voices together cause clipping.
- Builds with fmgen add an engine selector for boards with OPN-family chips. Choose the engine separately for each machine and reset to apply. OPL3 always uses ymfm-fix.
- Loading a state restores the saved engine. Your preference stays in place and takes effect again at the next reset. To load an fmgen state, use a build with fmgen.
- The standard build [checks for fmgen](../../Patches/NP2kai/0037-fmgen-state-check.patch) before it changes the running machine or ejects disks. If automatic resume needs fmgen, choose **Keep and Quit** to preserve the session before the guest can write to its disks.

## Board levels

The reference is a sine wave from one FM slot at TL 0. The ratios compare one SSG channel at level 15 with that sine wave, before summing the stereo channels. Mixer positions and the loudness of a complete song are separate quantities.

| Board | Chip | SSG / FM in ymfm-fix | Routing |
| --- | --- | ---: | --- |
| PC-9801-86 | YM2608 | 25% | Follows extended port mode and pan |
| PC-9801-26K | YM2203 | 30% | Mono |
| Speak Board | YM2608 | 30% | Includes VR controls |
| PC-9801-118, WaveStar | YMF288 | 25% | Fixed clock, with board gain on WaveStar |
| Little Orchestra L | YM2203 | 30% | FM left, SSG right |
| Multimedia Orchestra | YM2203 | 30% | SSG left, FM right |
| YM3438 section | YM3438 | — | No SSG |

The 25% figure for the YMF288 comes from [Yamaha’s data sheet, §5-2-2](https://www.cpcwiki.eu/imgs/e/ea/YMF288.pdf#page=13). Boards with analogue mixers use estimates from [RetroJapSound’s table](https://github.com/yuuqilin/RetroJapSound#relative-ssg-to-fm-volume-ratio) and [a study of PC-98 output levels](https://est.ceres.ne.jp/2023/08/06/fm-ssg/). Amplifiers and individual boards can differ. The optional fmgen engine retains its earlier gain curve, so SSG sounds louder at the same settings.

[Board-specific voice control](../../Patches/NP2kai/0036-fmgen-board-capabilities.patch) also applies to fmgen. The 26K lacks rhythm and the YM3438 on Spark Board, PX1 and PX2 has no SSG. The stock 86 has PCM86 but [lacks ADPCM memory](https://nonakap.org/np2/html/help/ja/sndboard.html). Choose the 86 with Chibi-oto or Speak Board for ADPCM playback.

On Speak and Spark boards, selecting both Reverse the channels and the global `xspeaker` option cancels the swap. On PX1 and PX2, only `xspeaker` swaps the whole mix. As in NP2kai, the two engines route panned FM notes to opposite sides on the Speak and Spark circuits. The VR controls apply to ymfm-fix. The 86-compatible section at 0288h on PX2 bypasses VR.

At 44,100 Hz, the tone test measured an FM amplitude of about 8,170 (about −12 dBFS in 16-bit audio) and SSG ratios of 25.08% and 30.10%. Across the six selectable rates the ratios ranged from 25.07 to 25.17% and from 30.09 to 30.20%.

To hear an example, set the board to port 188h, put this [original listening test](../../Tests/CoreBench/sound-check.S) in drive 1 and boot it. The same eight notes play on FM, then SSG, then the two voices play together.

```sh
Scripts/benchmark-sound --write-demo /tmp/PC98-SOUND-CHECK.hdm
```

<details>
<summary>Measure pitch and levels on the 86 at all six output rates</summary>

[Recordings of the listening test](../sound-86-rates.tsv) cover both engines at six rates on each of the PC-9821 and PC-9801 (80286). With ymfm-fix, all 12 first FM notes measured 440.104 Hz to three decimal places. The SSG ratio ranged from 24.61% to 24.97%. All 12 WAVs matched byte for byte when selecting ymfm-fix in a build that also included fmgen.

At 88,200 Hz on the PC-9821, the first FM note measured 440.104 Hz with ymfm-fix and 437.392 Hz with fmgen. The latter stores its [clock ratio](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/sound/fmgen/fmgen_opna.cpp#L111-L133) with seven fractional bits. It rounds `(7987200 / 144) × 128 / 88200 ≈ 80.496` to 80. We preserved this behaviour, which puts the note about 10.7 cents flat.

The [measurement script](../../Tests/CoreBench/measure-tone.py) uses the left channel 40–110 ms into the first note of each solo. It interpolates rising crossings at 100 and fits a line to the crossing times against their indices to estimate the period. Register values give targets of 440.104 Hz for FM and 439.437 Hz for SSG. `SSG_percent` is `100 × SSG RMS / (√2 × FM RMS)`. Filtering and the finite window cause small differences from the isolated tone test above.

Run from the NP2A root. For the PC-9801, replace both instances of `pc9821` with `pc9801` and `[NP2A]` with `[NP2A.PC9801]`. The command prints the temporary recording directory just above the results.

```sh
(
  set -eu
  d=$(mktemp -d)
  Scripts/benchmark-sound --write-demo "$d/86.hdm"
  export NP2A_FMGEN=1
  swift build -c release --scratch-path .build/fmgen --product np2a-headless
  bin=$(swift build -c release --scratch-path .build/fmgen --show-bin-path)
  for engine in ymfm-fix fmgen; do
    use=false
    if [ "$engine" = fmgen ]; then use=true; fi
    for rate in 11025 22050 44100 48000 88200 96000; do
      name="$engine-pc9821-$rate"
      mkdir "$d/$name"
      printf '[NP2A]\nUSEFMGEN=%s\nSNDboard=04\nvolume_F=64\nvolume_S=64\n' "$use" > "$d/$name/np2a.ini"
      "$bin/np2a-headless" --base-dir "$d/$name" --deterministic --core pc9821 \
        --multiplier 8 --sample-rate "$rate" --fdd "$d/86.hdm" --frames 1040 \
        --wav "$d/$name.wav" --output "$d/$name/frame.png"
    done
  done
  echo "$d"
  python3 Tests/CoreBench/measure-tone.py "$d"/*.wav
)
```

</details>

## Builds

Initialise the submodules as described in [Building](build.md). The fmgen optimisation is in [0028](../../Patches/NP2kai/0028-fmgen-quiet.patch) and its PSG initialisation and restore fixes are in [0032](../../Patches/NP2kai/0032-fmgen-psg-state.patch). The build with fmgen also defaults to ymfm-fix.

```sh
Scripts/build-mac --test                  # out/NP2A.app
Scripts/build-mac --fmgen --test          # out/fmgen/NP2A.app
NP2A_FMGEN=1 swift test --scratch-path .build/fmgen
```

The two apps share their settings and save directory. Distributions must include the [BSD 3-Clause notice for ymfm-fix](../../Notices/ymfm-fix.txt). If you include fmgen, see its [original licence and change notices](../../Notices/fmgen/) and the [distribution terms](../../THIRD-PARTY-NOTICES.md), including the limits on commercial use.

### Standalone NP2kai

Run these commands from the NP2A root. They create a fresh source tree in a temporary directory. This example needs CMake, Ninja, SDL3 and SDL3_ttf. The tested upstream targets are SDL3 and Libretro on macOS arm64.

```sh
work=$(mktemp -d)
upstream="$work/NP2kai"
git clone --local Vendor/NP2kai "$upstream"
git -C "$upstream" checkout --detach 5939e0c6d5985c4c08fc70f289a83290e5d3e6f7
Scripts/export-sound-patch --fmgen-optimisation > "$work/NP2kai-ymfm-fix.patch"
git -C "$upstream" apply --check "$work/NP2kai-ymfm-fix.patch"
git -C "$upstream" apply --whitespace=nowarn "$work/NP2kai-ymfm-fix.patch"
cmake -S "$upstream" -B "$work/sdl" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DNP2KAI_YMFM_FIX_DIR="$PWD/Vendor/ymfm-fix" \
  -DBUILD_WX=OFF -DBUILD_X=OFF -DBUILD_SDL=ON -DUSE_SDL=3 \
  -DBUILD_I286=ON -DUSE_NETWORK=OFF
cmake --build "$work/sdl" --target sdlnp2kai sdlnp21kai
```

For CMake, add `-DNP2KAI_FMGEN=ON` when configuring if you want fmgen. For Libretro, pass `NP2KAI_YMFM_FIX_DIR` to `sdl/Makefile.libretro` and set `NP2KAI_FMGEN=1` to add fmgen. Use a fresh build directory or source tree when changing configurations.

The export flag `--fmgen-optimisation` includes both 0028 and 0032. Omit it to leave the upstream fmgen library untouched. Both exports build without fmgen by default. Apply the sound patch to a clean checkout as it includes its prerequisites. The [performance patch, V30 selection and single-step fixes](../../Patches/NP2kai/README.md) can be applied independently.

## Implementation and verification

See [updating ymfm-fix and maintaining the optimisations](ymfm-fix.md) and [experiments, rejected approaches and measurements](ymfm-experiments.md) for the design history.

The [adapter](../../Sources/NP2Core/ymfm/) runs FM and SSG at their own chip clocks. The YM2203 and YM2608 change prescalers on address selection at 2Dh–2Fh, as described in the [YM2608 manual, page 19](https://quarter-dev.info/archives/yamaha/YM2608_Applicatin_Manual.pdf#page=19). NP2 retains the timers, IRQs, ADPCM-B memory and playback, external WAV rhythm samples, PCM86 and MIDI. Selecting fmgen uses the existing OPNA path.

- Apple silicon uses NEON for sample-rate conversion. The Blackman-windowed FIR has 256 phases, 32–512 taps and Q15 coefficients. For 32-tap FM, each lane accumulates in 32 bits only if the sum of absolute coefficients stays below 65,536 in that lane for every phase. The final sum uses 64 bits. Other filters use 64 bits throughout. At low output rates the converter handles one frame at a time if batching would overwrite filter history.
- FM reuses a result only when the entire filter window has identical left and right inputs. Fixed-level SSG tones use the eight possible sums of the three channel values. With noise or envelope changes, the mixer calls ymfm-fix at each possible output transition, or every clock if transitions are frequent. For sparse signals the filter retains up to 16 constant spans. Partial coefficient sums give the same convolution with one final rounding step. A state load invalidates this cache.
- The OPN sine table uses ymfm-fix’s own attenuation values. The first OPN chip initialises about 1.68 MiB of tables shared within that core. OPL3 keeps its per-operator waveforms.
- Blocks of at most 128 clocks stop before register writes and internal updates. Each channel reuses its amplitude table up to the first possible change of envelope level. Phase and feedback advance on every tick. The event itself runs through ymfm-fix. OPNA reuses phase increments only while LFO amplitude and phase modulation are constant.
- With the OPN LFO disabled and no pending refresh, the adapter computes envelope counters directly. Once all channels and feedback are silent, that result can be reused until a write, Timer A event, state load or internal refresh. The mixer still plays the full filter tail. While noise is inaudible, the SSG advances its generator 224 shifts at a time using a 768-byte table. OPL3 percussion retains the original order because it uses phases from other channels.
- A Timer A key-on in CSM mode must release at the same instant even if all operators are muted. The test checks that saving, resuming and batching a long silent interval all match uninterrupted, single-frame synthesis.
- Tests compare filter history and phase over 2,520 FM blocks and 1,280 SSG windows, and SSG noise and envelopes over 3,072 intervals with single-frame processing. They also check the low ten fractional phase bits, counter wrap and loading a playing state over a silent chip.
- [Both machine modes](../../Tests/NP2KitTests/YMFMTests.swift) pair the 86 with a Speak Board or a 118. The 118 must keep its pitch when the 86 changes its prescaler, both before and after a save and reload. Additional tests cover the WaveStar mixer, PCM86 panning and gain, and ADPCM level changes across state loads. Libretro tests isolate the second chip on the 86 with Speak Board and check mute and unmute on both the master and FM controls.
- On the 86 with Chibi-oto, playing FM, SSG, ADPCM, rhythm and PCM86 together gave the exact sum of the five solo recordings, sample for sample, on both machines with either engine.
- The FM envelope tests follow the [fork’s YM2608 hardware notes](https://github.com/madscient/ymfm-fix/blob/7c4ea3ad08693ca853f82a27ca3fc9792aecfcc5/doc/fork/upstream-review.md#L320-L356). Changing SSG-EG mode mid-note reversed the envelope in three cases including 08h to 0Ch. Rewriting 08h left it unchanged. In mode 0Dh the hold was silent for 22 out of 100 notes. The exact notes affected depend on write timing.
- [Waveform and timing checks](../../Tests/YMFMFix/tables.cpp) compare all 1,048,576 phase and attenuation combinations for each of the YM2203 and YM2608. Both chips and the YMF262 also cover the first possible envelope step on either side of counter wraparound.
- We directed the listening test to 33 ports in 21 configurations across both machines and both engines. All 132 recordings passed pitch, stereo routing and relative level checks without clipping. Separate SSG, rhythm and ADPCM checks produced sound in all 20 supported cases and silence in all 28 cases where the hardware is absent.
- `Scripts/test-fmgen` compares 16,777,216 channel samples and 16,384 state snapshots against upstream. It also checks 64 PSG startup cases and restores all 16 envelope shapes into a separate instance.
- The YM3438 on Spark Board and PX boards uses its own clipping rules after each carrier addition. The DAC replaces the output of channel six while its FM phase continues to advance. Testing all 512 signed 9-bit codes with left, right, both and neither output enabled matched the public `generate()` function on all 98,304 frames. The tests also compare channel six phase and feedback when switching back to FM.
- In 144 guest recordings with different DAC panning and board and global swap settings, both channels matched the expected values over the last 22,050 stereo frames of each recording (3,175,200 frames in total). Swift tests also check the output after saving and reloading.
- For the optional build we compared fmgen with `b92eedf` plus 0032 alone, and ymfm-fix with the standard build. PCM matched exactly over 9,768,960 stereo frames per comparison across both machines, covering one and six FM voices, a square wave, mixed playback and a repeated score.
- `Scripts/test-ymfm` also compares 108,000 frames in eight configurations against ymfm-fix’s public `generate()`. It also compares PCM and save data byte for byte with and without the optimisations, including tests from 8,000 to 384,000 Hz. The reference and optimised builds on Apple silicon and under Rosetta produced identical PCM and state data across all four runs (53,020,972 bytes each). See [Settings](settings.md) for the rates offered in the app.

```sh
Scripts/test-ymfm --sanitize
Scripts/test-ymfm --stress
Scripts/test-ymfm --guards
Scripts/test-ymfm --universal    # Apple silicon with Rosetta, compare all four PCM and state captures
Scripts/test-ymfm --time
Scripts/test-ymfm --breakdown
Scripts/test-ymfm --variants
Scripts/benchmark-sound
Scripts/benchmark-sound --core pc9821 --repeat 7 --frames 4800 --show-samples
Scripts/test-core-patch --sound-patch "$work/NP2kai-ymfm-fix.patch" --case fm --case mixed --case cpu-check
Scripts/test-core-patch --sound-patch "$work/NP2kai-ymfm-fix.patch" --case fm --case mixed --case cpu-check --sdl3 --fmgen
```

The last two lines accept `--sdl3` to switch from Libretro to SDL3 and `--fmgen` to select fmgen. Each comparison uses the same engine on both sides. The two engines have different timbres and levels, so their PCM will differ.

The [defaults benchmark](../../Scripts/benchmark-defaults) needs NP2A `b92eedf` and the NP2kai and NeiroKit commits it used in your local Git history. It tests the working tree against a temporary copy of that revision. Before timing each scene it compares video, emulated time and sample counts over 650 frames across all five configurations.

```sh
Scripts/benchmark-defaults --all-rates > /tmp/np2a-defaults.tsv
```

`--stress` saves and reloads the chip even between a register write and its first audio sample. Across four chips and seven sample rates, 7,168 intervals covered 12,957,596 frames. Output matched single-frame rendering, and all 130,476,256 bytes of audio and state data matched between the reference and optimised builds.

## Apple silicon measurements

On an Apple M4 Max the isolated YM2608 synthesizer at 44,100 Hz measured 37.95× with one voice, 8.37× with six and 7.26× with six plus SSG. Rotating pitch, pan and instrument across six voices (`phrase`) measured 5.00×. The YM3438 measured 6.31× with six voices and 5.30× with five voices plus DAC. The YMF262 with 18 voices measured 5.00×. Both sides use the same ymfm-fix revision, resampling, levels and clocks.

On the same YM2608, SSG noise (`noise`) measured 13.45×, a square wave under envelope control (`envelope`) 20.23× and both together (`noise-env`) 11.15×. The shortest noise and envelope periods (`dense`) measured 6.65×.

The table below includes the PC-9821 guest CPU and mixer. It measures 4,800 frames after boot with an 86 at 44,100 Hz. Each value is a median of seven runs, alternating which build ran first. Each ratio uses the same engine before its own optimisations as the baseline. The last row repeats the listening test with changes of instrument and pitch. It includes time spent by the guest polling for vertical retrace. Both builds include all CPU changes through 0047. Only the audio optimisations differ.

| Workload | ymfm-fix before → after (ms) | Speed | fmgen before → after (ms) | Speed |
| --- | ---: | ---: | ---: | ---: |
| FM, single | 480.96 → 26.69 | 18.021× | 31.59 → 27.07 | 1.167× |
| FM, three | 608.30 → 58.60 | 10.381× | 75.15 → 75.88 | 0.990× |
| FM, six | 704.37 → 99.22 | 7.099× | 144.03 → 144.35 | 0.998× |
| FM, six with LFO | 789.17 → 122.43 | 6.446× | 161.55 → 161.55 | 1.000× |
| Attenuated operators | 706.71 → 97.06 | 7.281× | 178.86 → 133.03 | 1.344× |
| One SSG tone | 442.45 → 17.27 | 25.627× | 19.84 → 19.86 | 0.999× |
| FM, six plus SSG | 706.14 → 109.22 | 6.465× | 158.87 → 158.49 | 1.002× |
| Listening test on repeat | 502.55 → 49.13 | 10.230× | 47.96 → 46.26 | 1.037× |

The benefit of the fmgen optimisations varies with polyphony and attenuation. Values below 1× mean a longer run. In the [TSV for all 65 configurations](../sound-bench-m4-max.tsv), `1s` is the time per second of synthesis and `4800f` is the total for 4,800 guest frames.

### Comparing the two defaults

The old build (`b92eedf`) selected fmgen and this build selects ymfm-fix with the engine setting omitted. The builds link NeiroKit 0.15.0 and 0.19.0 respectively. The guest sends no MIDI performance data in these tests. The comparison includes CPU and mixer changes. Each run used the 86 board, an 8× CPU multiplier and 44,100 Hz output. Times are medians over seven shuffled runs of 4,800 frames after boot. The PC-9801 used the 80286.

| Workload | PC-9821 old → new (ms) | Speed | PC-9801 old → new (ms) | Speed |
| --- | ---: | ---: | ---: | ---: |
| FM, one voice | 36.89 → 27.89 | 1.323× | 31.71 → 27.67 | 1.146× |
| SSG, one voice | 26.38 → 17.31 | 1.524× | 19.92 → 17.11 | 1.164× |
| FM, six voices | 151.07 → 96.11 | 1.572× | 145.71 → 98.63 | 1.477× |
| FM, six voices with SSG | 165.07 → 109.87 | 1.502× | 159.49 → 110.02 | 1.450× |
| Repeated score | 952.60 → 49.72 | 19.158× | 52.17 → 49.56 | 1.053× |

Values below 1× mean the new default took longer. Timbre and levels differ. Sample counts, emulated time and guest progress matched across builds for each workload. [All trials](../sound-defaults-m4-max.tsv) include the old internal generator and both engines in the current optional build.

<details>
<summary>Speed at other output rates</summary>

| Machine | Hz | One FM voice | One SSG tone | Six FM voices | FM and SSG | Score |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| PC-9821 | 11,025 | 0.564× | 1.357× | 0.435× | 0.447× | 20.892× |
| PC-9821 | 22,050 | 0.835× | 1.446× | 0.798× | 0.809× | 20.651× |
| PC-9821 | 48,000 | 1.378× | 1.412× | 1.620× | 1.579× | 18.332× |
| PC-9821 | 88,200 | 1.739× | 1.613× | 2.539× | 2.549× | 15.172× |
| PC-9821 | 96,000 | 1.810× | 1.627× | 2.891× | 2.729× | 14.990× |
| PC-9801 | 11,025 | 0.359× | 0.681× | 0.384× | 0.392× | 0.498× |
| PC-9801 | 22,050 | 0.634× | 0.908× | 0.731× | 0.740× | 0.712× |
| PC-9801 | 48,000 | 1.197× | 1.100× | 1.575× | 1.537× | 1.075× |
| PC-9801 | 88,200 | 1.618× | 1.394× | 2.493× | 2.399× | 1.451× |
| PC-9801 | 96,000 | 1.689× | 1.439× | 2.678× | 2.558× | 1.520× |

</details>

Lower output rates favour fmgen for FM playback. Its [synthesis loop](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/sound/fmgen/fmgen_opna.cpp#L1355-L1382) runs once per output sample. With the usual 86 clock setting, ymfm-fix generates about 55,467 FM samples per second (7,987,200 ÷ 144) before [resampling](../../Sources/NP2Core/ymfm/np2_rate.h). That count stays the same even at 11,025 Hz output.

The score waits for display retrace. The PC-9801 core already uses `SEARCH_SYNC` in `io/gdc.c`. On the PC-9821, [0038](../../Patches/NP2kai/0038-perf-vsync.patch) now accounts for complete iterations of eligible polling loops up to the next event. The comparison against the old default includes that CPU change. See the [core comparison](performance.md) for the effect with fixed sound and the per-engine table above for the effect with 0038 enabled on both sides.
