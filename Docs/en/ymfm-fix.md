# Updating ymfm-fix and maintaining the optimisations

[Development docs](../README.md) · [日本語](../ja/ymfm-fix.md) · [Experiments and rejected approaches](ymfm-experiments.md) · [Board routing and levels](sound.md)

This guide describes [ymfm-fix `16a39d8`](https://github.com/madscient/ymfm-fix/tree/16a39d8722f9e239733396d1dbceac6115c19f1d) with NP2kai `5939e0c`. For a later checkout start with the dependency line in [0027](../../Patches/NP2kai/0027-ymfm-fix.patch). Review the synth and the wiring on the NP2kai side separately.

After build 24, [upstream changed how it compares sustain levels](https://github.com/madscient/ymfm-fix/commit/e06771d986bb21ba89960a0ee8bc3133c02fda4d). The engine discards the low four bits of the attenuation on OPN and five on OPL3 before comparing with the cached target. [Block rendering](../../Sources/NP2Core/ymfm/np2_fm.h) stops at the same boundary. If a step skips the selected band, decay continues.

The [boundary test](../../Tests/YMFMFix/tables.cpp) writes all 16 sustain levels to register `80h` on YM2203, YM2608 and YMF262. It checks 1,024 attenuations per setting. The last setting maps to 31. Both normal and stress captures matched the build 24 library byte for byte, including PCM and saved chip state.

[Build 24](https://github.com/madscient/ymfm-fix/compare/ba57f8d0383743455a31e82f42673f73223fbaf9...5d523b096b9ec43bd7521aa340048920a6c25067) adds OPM and OPZ phase modulation cache fields and changes the shared silence and volume checks. OPN and OPL3 still use zero for both `eg_shift` and `op_volume_offset`. The fast mixer relies on this. Recheck both values and regenerate the operator header when updating. The regular and stress captures matched across both revisions, including PCM and saved chip state.

The [slow envelope rates](https://github.com/madscient/ymfm-fix/commit/00bb76f236280f43ea961f48b55a14110a8abbea) and [decay to sustain transition](https://github.com/madscient/ymfm-fix/commit/cec31155896733936ff80d3085ff6f5c6ceff94c) changed upstream. Each FM channel sees 12 counter bits on OPN or 16 on OPL3, plus the two low divider bits. Keep the full counter for ADPCM-A and saved state. When the sustain level changes mid-decay, sustain begins only if attenuation enters the selected band.

Build 21 includes the [YM2414 key-on fix](https://github.com/madscient/ymfm-fix/commit/9f91943). It changes how bits 4 and 5 of register `08h` select operators. Only `ymfm_opz.cpp` and `ymfm_opz.h` changed under `src` since build 20. NP2A uses the same OPN-family and OPL3 synthesis code, saved state formats and clocks.

Build 20 includes the [YM2414 timer B change](https://github.com/madscient/ymfm-fix/commit/2a20bd9). The PC-98 boards in NP2A do not use the YM2414. The default prescaler remains 16. The new override returns 32 for OPZ.

Build 19 picks up the upstream [YM2608 prescaler restore change](https://github.com/madscient/ymfm-fix/commit/1f41aba). The NP2A adapter also validates the YM2203 and YM2608 divisors and configures resampling on restore. Compare both paths with `Scripts/test-ymfm --stress`. The additional YM2610 state field in the same update does not change the format for the chips that NP2A uses.

Build 18 follows the [CSM hardware measurements](https://github.com/madscient/ymfm-fix/blob/eda2226b07c931233e52b6c1ce38f2edc64c3f6d/doc/fork/upstream-review.md#L360-L428). Starting Timer A in CSM mode or overflowing it triggers a one-clock key-on. `csm_clock` checks enabling CSM on a running timer, the effective attack-rate threshold and restores around the pulse. OPN phase reset and OPL3 phase and envelope test modes clock even silent operators individually. OPL3 also rounds phase steps differently at low pitches.

Build 15 updated the pin to `7c4ea3a`. The changes in the synthesis code affect YMF278B PCM. NP2A compiles `ymfm_pcm.cpp` but the PC-98 boards emulated here do not use this chip. The [earlier measurements](ymfm-experiments.md) refer to the tested revision `f20308e`.

**Within each upstream revision, switching the optimisations on and off must produce the same samples and the same subsequent notes.** A chip correction upstream may legitimately change PCM between revisions. Test what happens when a muted voice is turned back up and when old samples leave the filter after a new write.

## Update procedure

### 1. Locate the affected paths

Use a clean working copy. Run `Scripts/test-ymfm` once at the current pin from the NP2A root. `Scripts/check-dependencies` compares the remote, index and checkout. `Scripts/bump-upstream` handles NP2kai itself.

```sh
chip=Vendor/ymfm-fix
old=$(git rev-parse ":$chip")
git -C "$chip" rev-parse HEAD
git -C "$chip" fetch origin main
next=$(git -C "$chip" rev-parse FETCH_HEAD)
git -C "$chip" log --oneline "$old..$next"
git -C "$chip" diff --stat "$old" "$next"
git -C "$chip" diff -W "$old" "$next" -- src/ymfm_fm.h src/ymfm_fm.ipp
git -C "$chip" diff -W "$old" "$next" -- 'src/ymfm_opn.*' 'src/ymfm_opl.*' 'src/ymfm_ssg.*'
```

If HEAD differs from `old`, identify the local changes first. `-W` shows surrounding functions, including the order of side effects and rounding. Check the summary for changes to `ymfm.h`, PCM, ADPCM, new files and licences as well.

| Changed upstream | Review in NP2A | What can change | First checks |
| --- | --- | --- | --- |
| `fm_engine_base::clock`, `prepare`, `save_restore` in `ymfm_fm.ipp` | `Preparation`, `Device::transfer`, `timer_a` | Refresh boundaries, pending writes, key release in CSM | `csm_clock`, `channel_blocks`, `stress` |
| `fm_operator::clock`, `clock_envelope`, `clock_ssg_eg_state` | `fixed_span`, `Sustained`, OPNA specialisations | First level change, state transition, phase restart | `check_operator_tables`, `envelopes`, `ssg_eg` |
| `attenuation_to_volume`, `abs_sin_attenuation`, `compute_volume` | `Levels`, `opn_sine`, `Slot::sample` | Sign, first guaranteed zero, fractional phase | `check_operator_tables`, `sustained` |
| `fm_channel::clock`, `output_2op`, `output_4op` | `carriers`, `Sustained::mix`, `silent_channels` | Operator order, feedback and clipping at each addition | `channel_blocks`, `wake`, `opn2_dac` |
| `clock_noise_and_lfo`, `compute_phase_step`, `cache_operator_data` in `ymfm_opn.cpp` | `modulated`, `advance_opn`, `Device::transfer` | AM and PM changes, reserved step value, disabled LFO output | `channel_blocks`, `sustained`, `resume_idle` |
| Chip-specific `generate`, `clock_fm_and_adpcm`, `update_prescale` | `Device::fm_tick`, `multiplex`, `write_reg`, `Rates` | DAC, pan, divisors, duplicate ADPCM output | `reference`, `opn2_dac`, `pan`, `YMFMTests` |
| `clock` and `output` in `ymfm_ssg.cpp` and declarations in `ymfm_ssg.h` | `advance_counters`, `fixed_tones`, `changing_runs` | Period zero, first edge after shortening a period, simultaneous edges | `silent_clock`, `tone_edges`, `noise_boundaries` |
| `ymfm_opl.cpp`, `output_rhythm_ch*`, `keyonoff` in `ymfm_fm.ipp` | `opl_generate`, `released`, OPL3 key handling | Cross-channel phases, four-operator remapping, retrigger | `opl`, `opl_parity` |
| Clock, sample type, output range or frame count | `Filter`, `Stream`, `Device::mix_to` | Clipping, rounding, overwritten history, pan transitions | `filters`, `filter_batches`, `ssg_windows`, `stereo_tail`, `ssg_dc` |

Start at the named functions in the [FM engine](https://github.com/madscient/ymfm-fix/blob/16a39d8722f9e239733396d1dbceac6115c19f1d/src/ymfm_fm.ipp), [OPN](https://github.com/madscient/ymfm-fix/blob/16a39d8722f9e239733396d1dbceac6115c19f1d/src/ymfm_opn.cpp), [OPL](https://github.com/madscient/ymfm-fix/blob/16a39d8722f9e239733396d1dbceac6115c19f1d/src/ymfm_opl.cpp), [SSG](https://github.com/madscient/ymfm-fix/blob/16a39d8722f9e239733396d1dbceac6115c19f1d/src/ymfm_ssg.cpp), [adapter](../../Sources/NP2Core/ymfm/), [signal tests](../../Tests/YMFMFix/check.cpp), [exhaustive checks](../../Tests/YMFMFix/tables.cpp) and [guest tests](../../Tests/NP2KitTests/YMFMTests.swift).

### 2. Try a revision without moving the checkout

```sh
Scripts/test-ymfm --candidate "$next"
Scripts/test-ymfm --candidate "$next" --stress
```

[The test driver](../../Scripts/test-ymfm) extracts `src` from a local commit into a temporary directory. It keeps the original headers for the reference and regenerates the patched pair for the optimised build. A temporary adapter copy prevents quoted includes from finding the previous headers beside the source file. The working tree, submodule HEAD and index stay in place. With `--candidate` omitted, stale generated headers fail the check before compilation.

Pass a local commit ID or `FETCH_HEAD` to `--candidate`. Uncommitted edits in the dependency are excluded. `--ymfm-dir` points to another ymfm-fix checkout. `--upstream` selects a separate NP2kai tree with the sound patch applied. Once the isolated candidate passes, check the app build with the steps below.

#### A real change to try

[Between `1c51411` and `f20308e`](https://github.com/madscient/ymfm-fix/compare/1c514115c9940bdef321194d1ac5ed1e0845e104...f20308e15af506bfc3f6f30e14484b330acee89b), upstream moved the definitions of `ssg_inverted` and `ssg_inverted_ignoring_key` from `ymfm_fm.ipp` into `ymfm_fm.h`. With an old `np2_operators.h` the optimised build could see only declarations while the implementation file no longer supplied definitions. The patches apply cleanly to both revisions.

Running `--candidate` on both commits gave identical 53,020,972-byte captures between the reference and optimised binaries within each revision. In a test tree with intentionally stale headers, the ordinary run stopped before compilation and `--candidate` finished without modifying the tree.

### 3. Refresh the small header patches

`switch` changes the working submodule's checkout. `apply --check` tests applicability without writing the headers.

```sh
git -C "$chip" switch --detach "$next"
git -C "$chip" apply --check "$PWD"/Patches/ymfm-fix/*.patch
cmp "$chip/LICENSE" Notices/ymfm-fix.txt
Scripts/patch-upstream --check
```

Review any licence changes before updating the [bundled notice](../../Notices/ymfm-fix.txt) and [credits](../../THIRD-PARTY-NOTICES.md). [0001](../../Patches/ymfm-fix/0001-ssg-silent-clock.patch) declares counter and run helpers on `ssg_engine`. [0002](../../Patches/ymfm-fix/0002-fm-constant-level.patch) lets `Sustained` access the phase and feedback fields of `fm_operator` and `fm_channel`. Both keep the original instance layout.

- Leave `Vendor/ymfm-fix` pristine. [The generator](../../Scripts/patch-upstream) calls [`np2a_ymfm_headers`](../../Scripts/lib/ymfm.sh) on temporary copies to make `np2_ssg.h` and `np2_operators.h`. A patch conflict needs a change to the patch. If only the checked-in copies differ, read the upstream changes, regenerate with `Scripts/patch-upstream` and inspect the result.
- Include the generated headers before `ymfm_opn.h` and related headers. They use upstream's `YMFM_SSG_H` and `YMFM_FM_H` guards. If guards or include order change, make sure every translation unit sees the same class definitions.
- [np2_ymfm.cpp](../../Sources/NP2Core/ymfm/np2_ymfm.cpp) includes the OPN and SSG implementations, [np2_opl.cpp](../../Sources/NP2Core/ymfm/np2_opl.cpp) includes OPL and [np2_ymfm_aux.cpp](../../Sources/NP2Core/ymfm/np2_ymfm_aux.cpp) includes ADPCM and PCM. Clang can inline across the calls and see specialisations before instantiation. Check [SwiftPM](../../Package.swift) and the [standalone build patch](../../Patches/NP2kai/build/ymfm-fix.patch) for accidental double compilation of included `.cpp` files.
- A clean patch application can still bypass a new upstream fix. Compare the `template<>` definitions in `np2_ymfm.cpp` and `Sustained` in `np2_fm.h` against the table above. When equivalence is uncertain, route the affected case through the original per-tick code while investigating.

### 4. Check correctness and pin the revision

```sh
Scripts/patch-upstream
Scripts/patch-upstream --check
Scripts/test-ymfm
Scripts/test-ymfm --sanitize
Scripts/test-ymfm --stress
Scripts/test-ymfm --guards
Scripts/test-ymfm --size
Scripts/test-ymfm --universal    # extra check on Apple silicon with Rosetta
Scripts/test-fmgen
Scripts/benchmark-sound
```

`Scripts/test-ymfm` builds two renderers against the same dependency. The reference defines `NP2_YMFM_REFERENCE` and `NP2_YMFM_SCALAR`, uses the original headers and synthesises a tick at a time. Both builds write PCM and serialised chip state in the same order for `cmp`. `--stress` exercises active and silent periods as well as the gap between a write and the next note. Use `--guards` to reproduce [twelve negative controls](ymfm-experiments.md) in separate temporary copies.

**The renderers share some code.** Filtering policy, board gain and OPL3 retrigger behaviour need additional evidence. Use the [public `generate()` checks](../../Tests/YMFMFix/check.cpp), single-tone frequency and amplitude measurements, and [guest port tests](../../Tests/NP2KitTests/YMFMTests.swift). For an intentional upstream change, check the upstream commit, chip measurements and a small reproducible register sequence before changing any gain.

The optional build supplies current test states to the standard build. Keep their build products separate.

```sh
work=$(mktemp -d)
mkdir "$work/states"
export NP2A_TEST_FMGEN_STATE="$work/states"
NP2A_FMGEN=1 swift test --scratch-path "$work/optional" \
  --filter 'YMFMTests|AudioRateTests|StateSaveSoundTests|BoardOptionsTests'
NP2A_FMGEN=0 swift test --scratch-path "$work/standard"
unset NP2A_TEST_FMGEN_STATE
Scripts/check-licenses "$work/standard/out/Products/Debug" "$work/optional/out/Products/Debug"
```

If SwiftPM uses different paths, supply both directories containing `NP2Core.o` and `NP2Core98.o`. Once both renderers have been checked, set `Dependency: madscient/ymfm-fix` in `0027` to the full `next` commit ID. Update current-version links in the [sound guide](sound.md) and keep historical experiment links pinned.

```sh
patch="$work/NP2kai-ymfm-fix.patch"
Scripts/export-sound-patch --fmgen-optimisation > "$patch"
Scripts/test-core-patch --sound-patch "$patch"
Scripts/test-core-patch --sound-patch "$patch" --fmgen
Scripts/test-core-patch --sound-patch "$patch" --sdl3
Scripts/test-core-patch --sound-patch "$patch" --sdl3 --fmgen
```

These checks use CMake, Ninja, SDL3 and SDL3_ttf. Export checks `0027` against the dependency HEAD. See [standalone build instructions](sound.md) for details. Stage the submodule pointer, `0027`, affected patches, generated headers and tests together. Run `Scripts/check-dependencies` after staging `Vendor/ymfm-fix` because the check reads the index.

For speed comparisons use the [four builds and experimental record](ymfm-experiments.md). Time the previous and new upstream revisions with the same workload and both renderers. This separates a change in chip cost from a change in optimisation benefit.

## Design

### Find the safe interval first

An FM tick produces one new FM sample, an SSG tick advances the SSG counters once, and an output frame is a stereo pair. Guest video frames in whole-machine benchmarks use a different time base.

At the 86's normal setting the master is 7,987,200 Hz. FM runs at master/144 and SSG at master/32. Maximum-fidelity generation repeats each FM value 18 times and each SSG value four times. Sampling each source once at its own clock avoids that work, allows filtering before downsampling and keeps both gains independent.

| Path | Signal flow |
| --- | --- |
| FM | Chip-specific synthesis → FIR → routing, VR and volume → mixer |
| SSG | Tone and noise generation → FIR → DC removal and volume → mixer |
| Other streams | NP2kai ADPCM-B, external rhythm WAVs, PCM86 and others → mixer |

NP2kai renders up to each guest register write. All streams stop at the same time even though they may take different numbers of ticks.

- `Stream::pending` uses integer arithmetic including the phase carried from the previous call. `window` selects only complete frames that fit the tick budget. Even a one-frame call may be followed by a write. Synthesising ahead would change the next note.
- The 3.9936 MHz YM2203 clock is expressed in the same units. On YM2203 and YM2608 the address cycle at 2Dh–2Fh switches the FM divisor among 144, 72 and 48 and the SSG divisor among 32, 16 and 8. `select` maps the fractional phase to the new period. YMF288 has fixed divisors.
- NP2kai schedules timers and IRQs and forwards Timer A events for CSM. It also maintains ADPCM-B RAM, external WAV rhythm, PCM86 and MIDI. Check [OPNA routing](../../Sources/NP2Core/patched/sound/opna.c) and the [prescaler patch](../../Patches/NP2kai/0030-ymfm-prescaler.patch) for two streams playing the same write.

### FM clock and channel order

The main code is in `Preparation`, `ChannelBlock` and `Sustained` in [np2_fm.h](../../Sources/NP2Core/ymfm/np2_fm.h). The refresh threshold of 4096 and the envelope schedule come from upstream. NP2A tuning choices include the 128-tick block, the 12-tick minimum, the 18-tick LFO minimum and the 16- and 32-frame SSG thresholds. Rerun boundary tests when tuning these choices.

1. **Respect the refresh.** Upstream prepares channels on a write flagged by `m_modified_channels` or when `m_prepare_count++ >= 4096`. The increment comes after the comparison. A starting value of 4095 leaves one tick before refresh. If `stable` fails, follow the original order. Even a silent interval can contain a CSM release.
2. **Advance shared state in sample order.** Work in chunks of up to 128 ticks within the boundary. Once counters, modulation and noise are known for each tick, operators and feedback can stay local while one channel runs across the block. Below 12 ticks setup costs favour the ordinary loop.
3. **Stop before the first possible envelope change.** The low two bits of the OPN envelope counter cycle through 0, 1 and 2. From `first` the counter after `n` ticks is `first + n + (n + (first & 3)) / 3` with unsigned 32-bit wrap. OPL3 adds four each tick. `clock_envelope` shifts the upper counter bits by a rate-dependent amount and may step when the bottom 11 bits are zero. The periods are powers of two, so `fixed_span` can use the fastest operator to bound all of them. Let the original logic handle the event tick, then reassess. The end of attack, transition from decay to sustain and SSG-EG direction changes or phase restarts need particular care. Repeated runs shorter than four ticks go back to the regular loop.
4. **Hoist only invariants.** `Sustained::mix` keeps the waveform row, phase step and routing local. Advance phase, modulation and feedback every tick and write back the final state. `carriers` keeps all eight OPN algorithms, including shifts between operators and saturation after each carrier addition. If the first three operators are guaranteed silent for at least three ticks, only the last carrier needs a lookup. Advance the other phases and clear the three feedback values.
5. **Ask upstream where modulation changes.** With OPNA LFO enabled, preview `clock_noise_and_lfo` on a copy of the registers for blocks of at least 18 ticks. Share `compute_phase_step` while both AM and PM stay constant, then restore `PHASE_STEP_DYNAMIC`. If the real step equals that sentinel, take the original clock path with the actual PM. Revisit the preview if copying or clocking the registers starts to affect other state.
6. **Advance silent channels.** In `silent_channels` all operators must have finished release or have a stationary, inaudible sustain. Exclude SSG-EG and dynamic phase steps. Pending writes, feedback or leftover SSG-EG direction can require three live ticks first. Writes, Timer A and loads invalidate `resting`. Refresh boundaries force reassessment. Continue output processing until the filter tail is empty.

At 41,600 Hz, 3,072 frames consume exactly 4,096 FM ticks with the normal divisor. `channel_blocks` checks 3,071, 3,072 and 3,073 frames and the following single frame. Phase has a separate trap. The product `0x55555555 × 3 = 0xffffffff` is a valid 32-bit increment, but the phase-step cache reserves that value for dynamic updates. `Sustained::advance` adds the unsigned product directly to phase without storing it in the cache.

SSG-EG is the special envelope of an FM operator. The separate SSG produces square waves and noise. When upstream changes SSG-EG, start with the [hardware observations](https://github.com/madscient/ymfm-fix/blob/16a39d8722f9e239733396d1dbceac6115c19f1d/doc/fork/upstream-review.md#L326-L358) and `ssg_eg`.

#### Example of a return to ordinary synthesis on tick 12

Take an OPN channel with a counter of zero just before the block and a fastest effective operator rate of 36. Assume SSG-EG is off and no state transition such as the end of attack is pending.

Upstream calls `clock_envelope` every third tick with the current counter shifted right by two bits.

| Ticks | Counters | Argument | After shift | Low 11 bits |
| --- | --- | ---: | ---: | ---: |
| 1–3 | 1, 2, 4 | 1 | 512 | 512 |
| 4–6 | 5, 6, 8 | 2 | 1024 | 1024 |
| 7–9 | 9, 10, 12 | 3 | 1536 | 1536 |
| 10–12 | 13, 14, 16 | 4 | 2048 | 0 |

Rate 36 gives a left shift of `36 >> 2 = 9` bits. Shifting 1, 2 or 3 leaves a nonzero value in the low 11 bits. The first opportunity to update is `4 << 9 = 2048`. The first counter supplied to `fixed_span` is **1**, after the initial increment. The function returns **11**. Phase and feedback advance for eleven ticks at a fixed level. Upstream renders tick 12 so its output includes any change on that tick. The [table tests](../../Tests/YMFMFix/tables.cpp) check rates 1–63 one tick at a time, including the 32-bit wrap.

### Amplitude tables and per-chip behaviour

- `Levels` is built from upstream's `attenuation_to_volume`. A 13-bit value becomes zero after 13 right shifts. This gives a guaranteed silence threshold of 832 (13 × 64) in envelope units. Recheck attenuation scaling, output width and SSG-EG shifts if the representation changes.
- All OPN operators use the same sine. `opn_sine` gives each attenuation a signed full period so each tick takes one lookup. Including the zero row this costs 833 rows × (1,024 points + 32 padding points) × 2 bytes = 1,759,296 bytes shared within each core. The 64 bytes of padding reduce cache conflicts between rows. Keep all 32 phase bits during advancement and drop ten low bits only at lookup.
- YM2203 applies `roundtrip_fp` before duplicating the result to stereo. YM2608 and YMF288 use the extended-mode output mask. YM3438 uses `shift=5` and `limit=256`. With DAC enabled, channel six still clocks and only its routed output is replaced by the signed nine-bit sample. YM3438 has no SSG.
- OPL3 has per-operator waveforms. Only its stable two-operator runs use `Sustained`. Four-operator output keeps upstream's routing. Either form of modulation and rhythm mode disable channel reordering. Percussion reads phases across channels 6–8, so keep them out of the silent mask in rhythm mode.
- `keyonoff` and `clock_keystate` in `np2_opl.cpp` handle an NP2kai key-off and key-on between samples. They reserve `m_key_state == 2` for a pending retrigger. When upstream changes this field or its key processing, check whether these specialisations are still needed. The reference includes them too.

### SSG edges and noise

`advance_counters` computes the final state. `fixed_tones` or `changing_runs` reconstruct intermediate output. Disconnected oscillators must keep advancing in case the next write reconnects them.

| Condition | Action | Reason |
| --- | --- | --- |
| Fewer than 16 output frames | Call `clock` and `output` at each tick | Avoid setup for small calls, stop at the next write |
| All channel volumes zero, rounded DC estimate zero, history empty | Advance counters and filter position | Restore the right phase when a voice returns |
| Fixed volume, no audible noise | Ask upstream for three high levels and form eight sums | Apply `× 2 / 3` after the sum and handle simultaneous edges |
| Audible noise or envelopes | Use a copy to find the earliest possible output change, then clock upstream | Include three tones, noise and envelope |
| Frequent changes in that last case | Use per-tick output if the sum of integer `256 / p` over relevant periods exceeds 64 | Avoid paying to detect nearly every tick as an edge |

If a new period is shorter than the current count, the next tick produces one edge. Start with `min(count, period - 1)`. A zero period acts as one. Noise shifts at twice that interval. For hold or non-continuing envelopes, reproduce the clamp to 32 in upstream `output`.

Noise uses a 17-bit shift register with feedback from bits 0 and 3. The next 14 feedback bits depend only on the current register. For longer gaps split the 17 input bits into groups of 6, 6 and 5. Look up each group's contribution after 224 shifts and combine by XOR. The table takes 3 × 64 × 4 = 768 bytes. Finish in groups of 14, then handle the remainder. If upstream changes the taps or initial state, revisit `noise_boundaries` and `silent_clock`.

### Rate conversion and Apple silicon

`Filter` in [np2_rate.h](../../Sources/NP2Core/ymfm/np2_rate.h) uses a Blackman-windowed sinc with 256 phases and 32–512 taps. After rounding to Q15, add the remainder to the centre coefficient so each row sums to 32,768. Mirror the 512-entry ring to keep reads contiguous across a wrap.

- **General dot product.** NEON multiplies eight pairs of signed 16-bit samples and coefficients, then widens the 32-bit products to 64-bit sums. Round once at `(sum + 16384) >> 15`.
- **32-tap FM.** Group coefficients by index modulo four and sum their absolute values. If every lane in all 256 phases stays below 65,536, multiplying by the maximum input magnitude 32,768 remains strictly below 2³¹. Only then use 32-bit partial sums and a widening horizontal add. One failed bound selects the general path for the entire filter. Using the signed coefficient sum would hide intermediate overflow from negative lobes.
- **Shared stereo output.** Require equal left and right inputs for the whole filter window and the current block. A previous pan can leave different tails even after centring. If new samples plus taps exceed 512, `batch` processes a frame at a time before older samples are overwritten.
- **Sparse SSG.** Cache up to 16 recent constant runs. With cumulative coefficients `step`, a window whose newest `k` values are `x` and the rest `y` has dot product `32768 × y + (x - y) × step[k - 1]`. For more edges add a term per transition, then round once.
- `sparse` needs the ordinary SSG divisor of 32, at least one tick per output frame and a call of at least 32 frames. Use prefix sums only when the bound `1 + Σ ceil(taps / p)` fits `min(16, taps / 8)`. Use the general dot product while cached history is insufficient. For DC removal only even coefficients can be halved before multiplication. An odd coefficient changes rounding, including for negative values.

#### Example of independent choices for SSG synthesis and filtering

Consider 256 frames at 44,100 Hz on an 86 with the normal divisor. With the SSG at 249,600 Hz, rounding `24 × 249600 / 44100` up to a multiple of eight gives 136 taps. Prefix sums can cover at most 16 spans here.

| Signal | Active periods in SSG ticks | Synthesis | Filter |
| --- | --- | --- | --- |
| `ssg` | 125 | Fixed-level edges | Bound `1 + 2 = 3` allows prefix sums |
| `noise-env` | 125, 24, 91 | Density `2 + 10 + 2 = 14` allows edge search | `1 + 2 + 6 + 2 = 11` allows prefix sums |
| Three fast fixed-level tones | 14, 18, 12 | Fixed-level edges | `1 + 10 + 8 + 12 = 31` requires the regular dot product |
| `dense` | 4, 2, 1 | Density `64 + 128 + 256 = 448` calls for clocking every tick | Regular dot product |

Noise period register values 12 and 0 correspond to 24 and 2 ticks respectively. Even when synthesis can use edges, a window with many transitions can favour a NEON dot product. This distinction helps interpret the separate costs measured by `edges-only` and `ssg-history` in the [experiments](ymfm-experiments.md).

### Check board levels

At volume 64 use a single TL=0 carrier with a peak near 8,170. FM scale factors for YM2203, YM2608-class and YM3438 are 2, 4 and 3 respectively. Multiply by volume and divide by 128. SSG uses a 15 Hz DC blocker, then volume times 15 or 18 divided by 2,560. Target single-channel peak ratios are about 25% on 86 and 118 and 30% on 26K and Speak Board. See [board evidence and routing](sound.md).

Measure the two sides separately for isolated FM and SSG. Then check the second chip, VR, pan, volumes 0 and 64, solo streams and their sum. Optional fmgen retains its previous volume curve. Its optimisation and SSG restoration changes live in [0028](../../Patches/NP2kai/0028-fmgen-quiet.patch) and [0032](../../Patches/NP2kai/0032-fmgen-psg-state.patch).

On the 86, [measure pitch and levels](../../Tests/CoreBench/measure-tone.py) over the same window as the [six-rate listening test](../sound-86-rates.tsv). The register targets are 440.104 Hz for FM and 439.437 Hz for SSG. Rounding in fmgen puts the FM note about 10.7 cents flat at 88,200 Hz. Separate differences between engines from a change within one engine.

### Diagnosing a difference

When `cmp` gives a first differing byte, rerun the same commit and test mode with `--locate` and that position. This example comes from the [DC rounding experiment](ymfm-experiments.md).

```sh
Scripts/test-ymfm --candidate HEAD --locate 39897969
```

`byte` uses the one-based position from `cmp`. `record` counts PCM blocks and state blobs together from 1 for that case. `frame` and `channel` start at 0 within the block. In stereo, left is 0 and right is 1. YMF262 has four outputs. `state offset` counts from 0 within the saved bytes. An arrow indicates a restore at a different output rate.

Keep `--stress` for a stress capture and give `--candidate` the exact commit you tested. A change to test order or state size moves the positions, so old offsets cannot establish a pass or fail on a new revision. If an individual assertion fails first, start with the indicated function and condition.

| Symptom | Check first |
| --- | --- |
| Disagrees with public `generate()` | Chip, prescaler, output mask, DAC replacement, shift and intermediate clipping |
| Timing shifts only in optimised builds | Post-increment in `stable`, final tick in `fixed_span`, modulation boundary |
| Differs just after silence or retrigger | Three feedback values, SSG-EG direction, ten low phase bits, noise progress, filter tail |
| Differs after saving immediately after a write | Cache invalidation in `save_restore`. A premature `prepare` can release a CSM key. Preserve pending writes and the refresh schedule |
| arm64 or rate-specific | Failing `--breakdown` comparison, absolute coefficient sums, ring wrap, 48 kHz DC rounding, single-frame vs batch |
| Standalone tests pass, app differs | Second chip, board mixer, `xspeaker`, VR, writes to absent hardware |

To reduce a failure, fix the chip, prescaler, output rate, register sequence and number of frames between writes. Render the same sequence one frame at a time and in blocks. Record the first divergence and continue through the next key-on. The [experiment log](ymfm-experiments.md) covers interpretation, failed trials and measurement commands.
