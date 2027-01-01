# ymfm-fix optimisation experiments

[Development docs](../README.md) · [日本語](../ja/ymfm-experiments.md) · [Update guide and design](ymfm-fix.md) · [Board routing and levels](sound.md)

Advancing inaudible operators and filtering for the output rate accounted for much of the early cost. The central idea was to **find the next possible change and batch work up to it**. For FM this means envelope and modulation changes. For SSG it means tone, noise and envelope edges. For the filter, it means transitions still in the history. If a signal changes frequently, determining whether a shortcut applies can itself cost too much.

These measurements use [ymfm-fix `f20308e`](https://github.com/madscient/ymfm-fix/tree/f20308e15af506bfc3f6f30e14484b330acee89b), NP2kai `5939e0c`, an Apple M4 Max (12 performance and 4 efficiency cores), Apple Clang 21.0.0 and arm64. We did not directly compare a physical PC-98.

| Question | Evidence | Comparison |
| --- | --- | --- |
| Did an upstream change invalidate an assumption? | [Design and test map](ymfm-fix.md) | Reference and optimised renderers on the same revision |
| What did synthesis changes and NEON each contribute? | [Four builds and 88 cases](../ymfm-breakdown-m4-max.tsv) | One setting at a time with the same chip and sound |
| Why these algorithms and constants? | [Development trials](../ymfm-trials-m4-max.tsv) and [controlled variations](../ymfm-controlled-m4-max.tsv) | 294 development comparisons and 245 changing one part of the current build |
| Does guest execution benefit? | [Sound benchmarks](../sound-bench-m4-max.tsv) and [old and new defaults](../sound-defaults-m4-max.tsv) | Guest processing, core optimisations and switching synths |

## Reproduce the measurements

Start in the NP2A root. Check correctness first and time the renderers when other builds and benchmarks have subsided. Keep results separate from the source.

```sh
results=$(mktemp -d)
git -C Vendor/ymfm-fix rev-parse HEAD > "$results/ymfm.txt"
clang++ --version > "$results/compiler.txt"
Scripts/test-ymfm
Scripts/test-ymfm --stress
Scripts/test-ymfm --time > "$results/time.txt"
Scripts/test-ymfm --breakdown --show-samples > "$results/breakdown.tsv"
```

- `--time` interleaves the reference and optimised binaries. It measures 49 cases seven times per build for eight seconds of audio per trial. This is the isolated-synth method in the [sound guide](sound.md).
- `--breakdown` targets arm64. It builds the four variants below with `-O3 -DNDEBUG` and compares 53,020,972 bytes of PCM and state from each against A before timing. The separate `--stress` compares 130,476,256 bytes over 7,168 intervals between A and D. Sizes refer to this revision.
- To test an upstream candidate add `--candidate "$next"` to each test command. See the [update guide](ymfm-fix.md) for how to set `next`. `--breakdown` and `--variants` send TSV to stdout and check results to stderr. Omit `--show-samples` for fewer columns.

| Build | Time column | Synthesis and history | Explicit NEON FIR |
| --- | --- | --- | --- |
| A | `reference_scalar_ms` | Reference | Off |
| B | `reference_neon_ms` | Reference | 64-bit accumulation |
| C | `optimized_scalar_ms` | Optimised | Off |
| D | `optimized_neon_ms` | Optimised | 64-bit accumulation and bounded 32-bit partial sums for eligible 32-tap FM |

`NP2_YMFM_REFERENCE` uses the original headers and disables synthesis shortcuts, stereo sharing and SSG prefix sums. `NP2_YMFM_SCALAR` removes explicit NEON intrinsics. Compiler auto-vectorisation stays enabled. All builds share the filter design, gain and OPL3 retrigger handling. The A/D ratio excludes the cost of introducing those shared features.

[The signal tests](../../Tests/YMFMFix/check.cpp) warm up for 1,024 frames, then render eight seconds in 256-frame calls. The [measurement script](../../Tests/YMFMFix/breakdown.py) starts with A, B, D, C and rotates the assignments over eight trials. Each build occupies each position twice. Immediate predecessors within a run are balanced over each set of four trials. Timed scenes also require equal peaks and zero clips.

There are 13 YM2608 scenes at six rates, six YM3438 scenes at 44,100 Hz and four YMF262 scenes at 50,000 Hz. `single` has one carrier, `six` uses six channels and `mixed` adds SSG to six channels. `phrase` releases a note every 2,048 frames, then changes instrument, pitch, pan and levels before attacking again 256 frames later. `dense` uses tone period 4, noise period 0 and envelope period 1. OPL3 bypasses this FIR and serves as a control for the NEON comparison.

### Current breakdown

Each time is the median of eight runs. A/B measures NEON in the reference. A/C isolates the other changes with explicit NEON off. C/D measures NEON after optimisation. A/D is their combined effect. Ratios divide the first time by the second. The time for one second of audio measures the renderer. Use the guest benchmarks for whole-machine performance. Ratios can differ slightly from the sound guide because these were separate runs with a different trial count.

| Hz and scene | A (ms) | B (ms) | C (ms) | D (ms) | A/B | A/C | C/D | A/D |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 44,100 `single` | 5.7189 | 4.0899 | 0.4799 | 0.1516 | 1.40× | 11.92× | 3.17× | 37.73× |
| 44,100 `six` | 7.9286 | 6.1326 | 1.2787 | 0.9619 | 1.29× | 6.20× | 1.33× | 8.24× |
| 44,100 `lfo` | 8.8360 | 6.8969 | 1.6010 | 1.2832 | 1.28× | 5.52× | 1.25× | 6.89× |
| 44,100 `mixed` | 7.9115 | 6.0762 | 1.4356 | 1.0977 | 1.30× | 5.51× | 1.31× | 7.21× |
| 44,100 `phrase` | 8.9174 | 6.9779 | 2.4457 | 1.7801 | 1.28× | 3.65× | 1.37× | 5.01× |
| 44,100 `ssg` | 5.1255 | 3.4965 | 0.1345 | 0.1348 | 1.47× | 38.09× | 1.00× | 38.03× |
| 44,100 `noise` | 5.3483 | 3.7335 | 0.3779 | 0.3938 | 1.43× | 14.15× | 0.96× | 13.58× |
| 44,100 `dense` | 5.4157 | 3.7750 | 2.0589 | 0.8141 | 1.44× | 2.63× | 2.53× | 6.65× |
| 44,100 `opn2-six` | 6.1298 | 5.3061 | 1.2967 | 0.9920 | 1.16× | 4.73× | 1.31× | 6.18× |
| 50,000 `opl18` | 6.4967 | 6.4768 | 1.3523 | 1.3503 | 1.00× | 4.80× | 1.00× | 4.81× |
| 11,025 `mixed` | 7.5810 | 6.1190 | 1.3321 | 1.0324 | 1.24× | 5.69× | 1.29× | 7.34× |
| 96,000 `mixed` | 9.1572 | 6.3952 | 2.0200 | 1.2890 | 1.43× | 4.53× | 1.57× | 7.10× |

C/D is 3.17× on a single FM voice and 1.33× on six voices. A single voice needs less synthesis, leaving the dot product a larger share of the work. `dense` measures 2.53× and `noise` 0.96×. With few transitions the prefix sums can replace many dot products. The `opl18` control measures 1.00×.

For a measure of dispersion divide the median absolute deviation of trial times by their median. Across 4 builds × 88 scenes the median of this statistic was 0.54%. An earlier run under load gave 3.81% and even `opl18` measured 1.152× for C/D. The table reports a full rerun at lower load. Scheduling and clock frequency on Apple silicon can vary with load. See [Apple's scheduling guidance](https://developer.apple.com/videos/play/tech-talks/110147/) and [LLVM's benchmarking tips](https://llvm.org/docs/Benchmarking.html#general).

### Why timing the score alone can mislead

We ran `Scripts/benchmark-defaults --all-rates` twice with the same ymfm-fix and synthesis optimisations, rebuilding around a NeiroKit update. These rows use PC-9821, an 86, 44,100 Hz and CPU multiplier 8. Each cell shows median and range in ms over seven runs of 4,800 frames. The earlier default at `b92eedf` used NeiroKit 0.15.0 in both sessions.

| Workload | Session 1 (new default links 0.18.0) | Session 2 (new default links 0.19.0) |
| --- | ---: | ---: |
| Earlier default, fmgen `mixed` | 163.85 (163.11–164.89) | 163.30 (162.87–163.96) |
| Earlier default, fmgen `score` | 951.19 (935.02–964.17) | 946.94 (941.00–958.52) |
| New default, ymfm-fix `mixed` | 106.04 (104.55–106.36) | 105.80 (105.61–106.40) |
| New default, ymfm-fix `score` | 577.45 (573.59–583.97) | 505.30 (502.38–513.76) |

`mixed` sustains six FM voices and SSG while the guest waits for interrupts. `score` changes instruments and pitch and [polls port A0h for retrace](../../Tests/CoreBench/sound-check.S). Neither plays MIDI. Stereo frame counts (3,751,680), guest time and guest progress agreed across sessions for each row. The change in elapsed time for the new default was about 0.2% for `mixed` and 12.5% for `score`.

The builds and measurement sessions both changed. These numbers cannot isolate a NeiroKit or FM effect. Even a tight range within one build can hide a large difference between builds. Follow up a change in the score with a standalone chip test and a guest workload with different waiting behaviour. The [archived comparison of defaults](../sound-defaults-pre-vsync-m4-max.tsv) uses session 2 only.

Both sessions predate the [PC-9821 retrace optimisation](performance.md). The [current default measurements](../sound-defaults-m4-max.tsv) also include the CPU changes.

## Trials during development

The headings below refer to the `experiment` column of the [trial data](../ymfm-trials-m4-max.tsv). Compare candidates **within one experiment, sample rate and scene**. Baselines changed between prototypes and some work overlaps. Multiplying these ratios would overstate the combined benefit.

The 294 development records capture different stages of the work. Only the measurements survived for some intermediate sources. `trials` counts runs and `seconds` counts seconds of synthesised audio per run. Times are medians in milliseconds per second of audio. The ratio is baseline time divided by candidate time. A result below one means the candidate took longer. Blank candidate times indicate a log that retained the ratio alone. Early timings were printed to three decimal places.

- `wall` measures elapsed time, `thread-cpu` CPU time on the rendering thread, and `process-cpu` process CPU time via `std::clock()`. They treat time spent waiting for other processes differently.
- Unless specified, figures refer to YM2608 at 44,100 Hz. OPL3 uses YMF262 directly at 50,000 Hz. Compare identical levels, instruments, voice counts and routing. Small differences on their own carry little weight.
- The aim was to avoid repeating work while preserving the signal. Retain the ordinary paths where shortcuts cost more. The [controlled trials](../ymfm-controlled-m4-max.tsv) and the [four builds](../ymfm-breakdown-m4-max.tsv) revisit the choices on the current implementation.

### How much can compiler settings do?

`compiler` started from generic arm64 `-O3` with explicit NEON. Six voices took 5.624 ms. `-mcpu=apple-m1` took 5.685 ms and `-mcpu=apple-m4` took 5.582 ms. Targeting M4 changed the mixed scene from 5.919 to 5.938 ms. ThinLTO improved the LFO scene from 6.459 to 6.069 ms but took six voices from 5.624 to 5.720 ms. There was little reason to require a specific CPU generation or ThinLTO.

On one SSG voice, removing explicit NEON changed 1.131 to 2.561 ms. Size-oriented `-Os` took 2.267 ms. It took the mixed scene from 5.919 to 8.591 ms. Use `-O3` for release synthesis and retain the `--size` correctness check. Filter coefficients depend on rounding, so keep the ordinary floating-point rules.

### Process FM one channel at a time

| Experiment | Trial and observation | Decision |
| --- | --- | --- |
| `block-length` | Six voices took 4.834 ms a tick at a time, then 4.061, 4.053 and 4.052 ms with 64, 128 and 256 ticks. The mixed scene was fastest at 64 | Choose 128. It nearly matched 256 for six voices with half the scratch array. Respect writes and refresh boundaries |
| Same trial with modulation | With LFO still excluded, 5.502 → 5.511 ms at 128 ticks. Block length made little difference | Preview upstream AM and PM and reuse only stable intervals. Fall back for short blocks and reserved values |
| `operators` | Holding the step, waveform row and routes over a stable interval took six voices from 3.166 to 1.510 ms | Find the next possible envelope event first. Handle the event tick in the normal path |
| Testing for silence | Testing each operator against attenuation 832 every tick took six voices from 1.510 to 1.860 ms and 18 OPL3 voices from 1.338 to 4.073 ms | Check at the start of the stable run, avoiding the per-sample branch |
| Last carrier | Removing the shortcut for three silent operators took one voice from 0.369 to 0.512 ms and three from 0.481 to 0.887 ms. Six took 1.510 → 1.493 ms | With at least three guaranteed-silent ticks on the first three operators, advance their phases in bulk and retire the feedback |

`waveform` used the earlier power lookup as its baseline. For six voices, a signed full period measured 1.257×, half with a sign calculation 1.155×, a reflected quarter 1.040× and a half wave with 64 attenuation rows and a shift 1.109×. One voice measured 0.996×, 1.002×, 1.018× and 1.005× respectively. The gain at higher operator counts justified about 1.68 MiB for a full table shared within a core. OPL3 keeps its per-operator waveforms.

### Batch FM filter work

For `fm-block` all columns compare against the same per-output history update. Changes accumulate from left to right.

| Scene | Batch contiguous writes | Plus computed OPN counters | Plus bounded 32-bit multiply-accumulate |
| --- | ---: | ---: | ---: |
| Single | 1.348 | 1.927 | 2.052 |
| Six voices | 1.081 | 1.189 | 1.206 |
| LFO | 1.059 | 1.100 | 1.113 |
| Phrase changing timbre, pitch and pan | 1.019 | 1.053 | 1.067 |

Frequent writes shorten the available runs. The prototype checked bounds for eight lanes. The current implementation accumulates into four, so the proof uses the coefficients that actually enter each lane. Revisit the [bound](ymfm-fix.md) whenever that grouping changes.

### Follow changes in the SSG output

1. **Fixed level** (`fixed-tone`). Reusing output until the next edge improved one square wave from 1.066 to 0.476 ms, and FM plus SSG from 5.995 to 5.302 ms. Three fixed-level voices allow eight combinations. Ask upstream for the levels and round after the sum.
2. **Short history** (`short-history`). Supporting two, three or four constant runs per filter window measured 1.054×, 1.651× and 1.737× on one tone of period 62. A fast trio measured 0.852×, 0.872× and 0.831×. A trio in short 16-frame calls measured 0.936×, 0.916× and 0.913×. An insufficient history pays both the search cost and the full dot product.
3. **Noise and envelopes** (`ssg-density`). All three prototypes fell back to per-tick output for dense changes. Early edge handling (`edges`), rendering from a copy and advancing the real chip in bulk (`adaptive`), and directly clocking the real chip when dense (`direct-chip`) gave 2.694×, 2.621× and 2.657× on noise. The densest case gave 0.950×, 1.441× and 0.964×. We chose the shared copy path. The later `edges-only` trial separately measures the effect of always looking for edges.
4. **Advance inaudible noise** (`noise-jump`). Groups of 14 shifts, lookup tables for 112, 224 and 448 shifts and eight unrolled groups of 14 measured 1.349×, 2.095×, 2.229×, 1.949× and 1.239× at idle. At 96,000 Hz the 224 table gave 2.386× and 448 gave 1.754×. At 48,000 Hz 448 narrowly led 224 at 2.034× vs 2.009×. We chose 224 for consistency across rates. These ratios also include changes to edge processing and caching the idle decision since the common baseline.
5. **Sixteen runs** (`ssg-history`). Separate two- and sixteen-run paths with a fixed limit of 16 on the latter measured 0.695× on the rapid trio at 96,000 Hz. Bounding the run count by `min(16, taps / 8)` gave 0.878×. A dedicated one-edge formula brought that to 0.982×. The ordinary trio gave 0.998×, 0.915× and 0.934×. There are still unfavourable cases. At 11,025 Hz the one-edge variant gave 5.713× on a single tone and 2.542× on the trio. To isolate history writes, compare `period-bound` at 5.662× and 2.526× with `always-write` at 5.027× and 1.689×. Keep the initial filter window and the final full ring, skipping intermediate writes whose results would be discarded.

The `short-history` single tones use periods 284, 125 and 62 at volume 11. Given starting period `p`, a trio uses `max(16, floor(p × (14 − 3c) / 14))` and volume `11 + c` on channel `c`. `fast-trio` uses `p=24`. `trio-16` uses `p=149` and 16-frame calls. `changing-trio` updates `p=16 + (73 × block number) mod 250` every 256 frames.

`ssg-history` uses volume 14. The single tone uses period 125, `trio` uses 125/198/148, `rapid` uses 14/18/12 and `noise` uses noise period 12. `ssg64` uses 64-frame calls and the other cases 256. These two experiments used dedicated tone programs. See the scene definitions below for the current `--time` tests.

## Change one condition in the current implementation

To revisit past choices, [five variants](../../Tests/YMFMFix/variants.py) each change one condition in a temporary copy. Compare PCM and state from the current and modified binaries against the reference before timing. The driver stops if the text naming the condition disappears or occurs more than once. After source changes, review the new location and whether it still represents the same experiment.

```sh
Scripts/test-ymfm --variants --show-samples > "$results/variants.tsv"
```

The cases cover YM2608 at 11,025, 44,100 and 96,000 Hz, YM3438 at 44,100 Hz and YMF262 at 50,000 Hz. Shuffle the current and five modified builds for each of seven trials of 16 seconds of audio. The longer duration can capture a higher peak than the eight-second `--breakdown`. Compare peaks within a given duration. The [245 rows for 49 cases and five variants](../ymfm-controlled-m4-max.tsv) include the peak, clip count and all seven runs of each build. The five rows for one case share the same seven baseline timings. Each ratio is **current time divided by variant time**. Values below one favour the current implementation.

| Variant | Change in the temporary copy | Scope |
| --- | --- | --- |
| `edges-only` | In `mix_ssg` call `send(runs)` regardless of density | Search for edges even for dense noise and envelopes. Fixed-volume tones are unaffected |
| `wide-only` | Bypass `narrow32` in `fm_dot` | Keep general 64-bit NEON accumulation. Only 32-tap FM is affected |
| `no-jump` | Skip the 224-shift table in `advance_counters` | Keep groups of 14. Even silent output must preserve the noise phase for the next note |
| `block-64` / `block-256` | Change `ChannelBlock::span` from 128 to 64 or 256 | Change only the maximum. Keep refresh boundaries, minimum length and envelope tests |

| Hz and scene | Current (ms) | Edges only | Wide only | No jump table | 64 ticks | 256 ticks |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 44,100 `idle` | 0.009448 | 0.988× | 0.985× | 0.589× | 1.003× | 0.989× |
| 44,100 `single` | 0.152594 | 1.014× | 0.866× | 0.970× | 0.929× | 0.996× |
| 44,100 `six` | 0.969375 | 1.002× | 0.974× | 0.997× | 0.946× | 0.978× |
| 44,100 `mixed` | 1.094172 | 0.986× | 0.969× | 0.991× | 0.948× | 0.963× |
| 44,100 `phrase` | 1.801276 | 0.999× | 0.953× | 0.999× | 0.956× | 1.015× |
| 44,100 `dense` | 0.817648 | 0.712× | 1.004× | 0.991× | 0.999× | 1.004× |
| 50,000 `opl18` | 1.365721 | 1.017× | 1.011× | 1.009× | 0.975× | 1.012× |
| 11,025 `dense` | 1.095411 | 0.852× | 0.998× | 0.998× | 1.008× | 1.001× |
| 96,000 `idle` | 0.011146 | 0.996× | 0.989× | 0.738× | 1.006× | 1.003× |

At 44,100 Hz always looking for edges costs about 40% more time in `dense`. Removing the 224-shift table costs about 70% more at idle, though the baseline is only about 0.009 ms. Always widening sums costs about 15% more on one FM voice. With 256 ticks `phrase` measures 1.015× but `mixed` measures 0.963×. We kept 128. The median relative deviation defined above was 0.62% across 294 sets of trials.

A different compiler or surrounding implementation can change the outcome. After an upstream update, run `--candidate "$next" --variants` in the same conditions and investigate large changes with `--breakdown`. Adding branches for a small gain on one scene can cost more on another chip or at another rate.

## What the checks caught

### Issues observed during integration

- **Chip changes can affect tests.** Switching YM2608 SSG-EG mode from 08h to 0Ch left the decay direction unchanged on ymfm `81aec25` and reversed it on ymfm-fix `f20308e`. Switching 0Ch to 08h reversed it the other way, while the 08h to 08h control kept its direction. With 100 attacks in mode 0Dh, the number of silent holds went from 0 to 22. See [upstream measurements](https://github.com/madscient/ymfm-fix/blob/f20308e15af506bfc3f6f30e14484b330acee89b/doc/fork/upstream-review.md#L320-L356) and [`ssg_eg`](../../Tests/YMFMFix/check.cpp). The count depends on write timing. Treating this as a faulty silence check could undo a chip fix.
- **Leakage between separate outputs.** An SSG-only signal on fmgen peaked at 6,490 on the side that should be silent on Little Orchestra L (22h) and Multimedia Orchestra (83h). Both machines reproduced it before and after a save and load. [0029](../../Patches/NP2kai/0029-little-orchestra.patch) and [0031](../../Patches/NP2kai/0031-fmgen-split.patch) corrected initialisation and routing. [`splitOutputs`](../../Tests/NP2KitTests/YMFMTests.swift) checks each side independently. A mono sum can conceal a routing error.
- **Volume changes missed the second OPNA.** With only the second chip playing on Libretro's 86 + Speak Board, the sequence master mute → play → FM mute → master mute → play gave a peak of 9,708 in every interval. The [Libretro change](../../Patches/NP2kai/build/ymfm-fix.patch) uses the shared `fmboard_updatevolume` path. The [mixer test](../../Tests/CoreBench/libretro.c) checks zero when muted and recovery within 1%. See also [0035](../../Patches/NP2kai/0035-opna-mixer.patch) for master gain at reset and WaveStar on restore.

### Testing the checks themselves

These twelve changes were **deliberate faults applied one at a time to temporary copies**. They test our assumptions. Find the checks in [check.cpp](../../Tests/YMFMFix/check.cpp) and [tables.cpp](../../Tests/YMFMFix/tables.cpp).

```sh
Scripts/test-ymfm --guards
```

The [reproduction script](../../Tests/YMFMFix/guards.py) records the expressions to replace, occurrence counts and expected assertions. After the two unmodified builds agree, `--guards` builds twelve more binaries. For example, it changes both stereo checks together, in the single-frame and batch paths. A build error, crash, different assertion or undetected fault fails the experiment. The last line should read `All 12 deliberate faults detected`.

Use `--candidate "$next" --guards` for an upstream candidate. If a substitution or an assertion no longer matches, check whether the same mistake is still possible. Identify the equivalent condition in the new code and make sure the test detects the specific difference.

| Temporary change | Current detection | Property protected |
| --- | --- | --- |
| Discard ten low bits of `phase_step × ticks` when silent | `check_operator_tables` | Phase when the volume comes back up |
| Compare sustain with `>=` instead of `==` | `check_sustain` | Decay when a step skips the target range |
| Let `fixed_span` run one tick too far | `check_operator_tables` at rate 1, counter 0 | First possible envelope change |
| Pass two extra counter bits to an FM channel | State comparison in `envelopes` | Slow decays in blocks and single frames |
| Share output after one matching stereo input pair | `filter_batches` | Different tails after a pan change |
| Omit `min(count, period - 1)` when shortening a period | `tone_edges` | First toggle and remaining counter |
| Always halve the DC coefficient before multiplying | `ssg_dc` | Rounding with odd coefficients and either sign |
| Discard bit zero of the YM3438 DAC | `opn2_dac` | All 512 nine-bit values and pan routing |
| Change the preparation threshold from 4096 to 4097 | `channel_blocks` | Refresh and saved position |
| Mark every channel dirty during a save | `csm_clock` | CSM key-off time after Timer A |
| Reorder OPL3 channels in rhythm mode | `opl_parity` | Percussion sharing phases of channels 6–8 |
| Reuse `resting` from before a load | `resume_idle` | Loading a playing voice into an idle chip |

Initially, individual checks caught nine faults. `cmp` first detected the DC error at byte 39,897,969 of 53,020,972 (one-based). The public `generate()` test uses 41,600 Hz, whose coefficient of 148 can safely be halved first. At 48,000 Hz the coefficient is 129. For `ac = -3`, `(-3 × 129) / 2 = -193` while `-3 × (129 / 2) = -192`. We added `ssg_dc` to compute both sides independently over a 250-frame SSG level-15 step followed by 250 frames at zero. On the second run individual checks caught all ten faults. Keep the full byte comparison too.

In a temporary copy we skipped the call to `ssg_dc` and reintroduced the rounding error. `--locate 39897969` identified `parity` just after restoring a YM2203 state saved at 8,000 Hz into a 48,000 Hz device. Record 275, frame 34, left measured −191 (first byte `41h`) in the reference and −190 (`42h`) with the fault. Both current builds give −191. The original failure involved a rate change, but the coefficient of 129 was enough to reproduce it on a single device. This smaller case can check rounding even if resampling or state layout changes later.

### What to record next time

1. Record both revisions, changed functions, chip, prescaler, register sequence and write times. Link the evidence for intentional chip changes.
2. Identify the first differing sample, side and internal state. Include the next note. If both renderers changed together, check the public API and the guest tests.
3. Describe what was tried, when the shortcut is safe and why any alternative was dropped. Interleave builds with the same workload. Keep the duration, individual trials, median, peak and clip count.
4. Preserve revision and methodology with each historical measurement. When upstream implements the same behaviour, rerun the checks with the local version removed and see whether the duplicate can be retired.
