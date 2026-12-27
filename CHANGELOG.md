# Changelog

All notable changes to ZYGOTE GATE are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses [Semantic Versioning](https://semver.org/).

## [0.4.0] - 2026-12-27

Fourth release: an optional neural gate, trained for this plug-in from the ground up. With the network off every sample
is that of 0.3.0.

### Added
- **Neural gate** (optional, off by default), a stage in front of the gate, the expander and the limiter. A small
  recurrent network, running on the processor of the computer, sets the thresholds, slopes and release times of many
  narrow gates; the gain itself is still that of a soft-knee gate.
  - **LIVE**: 32 gates over the hearing range with 0, 1.3, 2.7, 5.3 or 10.7 ms of look-ahead. The gain curve is applied
    by a filter whose magnitude is exact at every setting; more look-ahead buys less phase shift.
  - **STUDIO**: a gate for every spectral line, with 43 or 85 ms of latency reported to the host.
  - **Range**, **Sensitivity**, **Under voice** (how much noise is reduced while somebody speaks) and **Breaths**.
  - Off costs nothing and leaves every sample untouched.
  - The network (230,045 weights, 0.9 MB, part of the plug-in) was trained for 90 minutes on one graphics card. Measured
    on 124 scenes with people, noises and rooms it had never heard, at the largest range: STUDIO takes 32 dB of noise out
    of the pauses, 40 dB with the classic gate behind it, and cuts 1.8 % of the clear voice; LIVE with 2.7 ms takes 28 dB
    and cuts 2.8 %. The classic gate alone: 8 dB and 3.3 %.
  - Known weakness: very high, nearly pure voices (screams, whistle register, roughly above 1 kHz) can be taken for a beep
    and lose level.
- **Twelve presets in a new category, Neural** (164 presets in total): tracking, zero latency, stage, streaming, studio
  vocal, podcast, audiobook, noisy location, room tone, whisper and ASMR, screams and high notes, pauses only. They are
  the only presets that turn the network on and set its latency. The next preset without it puts the switch and the
  latency back where they were, unless you have moved them yourself. The other 152 presets are unchanged.
- User presets saved while the network runs carry its switch and the latency mode.
- The whole training kit is part of the repository (`ML/`), with the origin and the licence of every recording
  (`docs/NEURAL_DATA.md`). No recording is redistributed.

### Fixed
- **Stopping and starting the host** no longer plays what was left in the delay lines: the plug-in empties them when
  the host resets it.
- **Changing a latency mode** no longer clicks: the output stays silent until the new delay lines are filled. Before,
  the fade could end earlier than that.
- **The latency of a mode chosen while the host stands still** is now reported before playback starts.

## [0.3.0] - 2026-12-22

Third release: the owner's v0.3 list (voice-aware gate, true peak in the low-latency mode, lower latency,
multiband limiter only if measured useful, AVX with automatic CPU dispatch, measured comparison with other
plug-ins). Every change was checked against v0.2.0 itself: its renderer is built from the git tag and every
factory preset and latency mode is rendered by both at 44.1, 48 and 96 kHz (`Analysis/Python/run_regression_vs_v020.py`,
468 renders): no sample peak above the ceiling or above v0.2, and the largest true peak over the ceiling (32x
reference) went from 0.017 to 0.013 dB.

### Added
- **Voice Focus** (gate, 0-100 %, default 0 % = the v0.2 gate): the gate listens for voicing (the periodicity of
  the voice band, above the periodicity the pauses have). Voiced syllables below the threshold still open it
  (threshold up to 12 dB lower); noises away from any voicing - key clicks, desk bumps, clothing rustle - need up
  to 18 dB more, and no longer extend the tail or the hold after a phrase. Measured on real speech (PTDB-TUG
  speakers held out from the tuning) with clicks, thumps and rustle in the pauses, Podcast Complete at 100 %:
  those noises -0.40 -> -5.10 dB, pause noise -4.27 -> -9.54 dB, gate openings 0.72 -> 0.35 per second; voiced
  speech unchanged, soft voiced -0.04 -> -0.10 dB, word-initial consonants -0.07 -> -0.33 dB; reverberant tails
  kept better (-1.28 -> -0.95 dB). Whispered speech has no voicing: keep Voice Focus low for it.
- **Compact TP latency mode**: the shared-lookahead topology of Compact with true-peak detection and a
  verification of the final signal (after the gate and expander gains): 144 samples at 48 kHz with the Podcast
  preset (3.0 ms) instead of 216 in Standard, true peak held as in Standard. Added as a fourth choice, so stored
  sessions keep their mode.
- Two factory presets: **Voice Focus Podcast** and **Keyboard and Click Rejection** (152 in total).
- **AVX kernels** with run-time CPU detection (CPUID + XGETBV): the same lane layout and order of operations as
  the SSE2 kernels, so the output is bit-identical on every CPU (tested); `ZYGOTE_NO_AVX=1` forces SSE2.
- `zygate_host`: a VST3 host for measuring any plug-in on the same files (used for the comparison below);
  `zygate_perf --components`: CPU cost of every building block.

### Changed
- **Lower latency above 44.1 kHz**: the true-peak chain is designed for the audio band (the band guard passes
  20.45 kHz at every rate) instead of a fixed fraction of the sample rate, so its interpolators get wider
  transitions and shorter filters. Podcast preset at 48 kHz: 255 -> 216 samples (5.3 -> 4.5 ms); at 96 kHz
  399 -> 335. Worst true peak equal or better at every rate (96 kHz 4x: -0.968 -> -0.991 dBTP). The guard's
  low-frequency group delay is kept at or below 12.5 us (a steeper design was measured and rejected: 3 samples of
  delay at 96 kHz would have hurt parallel mixing and delta listen). 44.1 kHz latency unchanged.
- **Band guard off above 44.1 kHz**: nothing then removes the content above the audio band, so the true-peak
  chain switches to its full-band interpolators (the v0.2 design) with the v0.2 latency (48 kHz Podcast: 255
  samples) and the v0.2 accuracy. (In development the audio-band interpolators without the guard read bright
  broadband noise at 96 kHz up to 0.46 dB higher than v0.2.) Above 44.1 kHz the GUARD switch therefore changes the
  latency, with the same short fade as the oversampling control; at 44.1 kHz it is unchanged.
- **True-peak verification ignores its own estimation noise** (apparent overs below 0.0004 dB): before, it
  corrected tiny differences between its interpolator and the detection's at every peak of steady tones (v0.2 at
  48 kHz: 3rd harmonic at -149 dB for a 300 Hz tone under limiting). THD under limiting is now below -150 dB at
  100 Hz-3 kHz and 44.1 / 48 / 96 kHz. The tolerance is the smallest that does it (measured sweep): the worst true
  peak on the stress signals is exactly the one without it.
- **CPU**, all bit-identical: cached exp/log conversions in the limiter, no logarithm where the gain computer
  cannot act, the crest-factor logarithms only inside the 6-12 dB range that matters, true-peak refinement skipped
  where it cannot reach the threshold, a fast path in the sliding maximum, one logarithm per detector with a full
  stereo link, floor-tracker window and bias updates only on change, the soft-clip oversampler idle while the soft
  clipper is off, and the output true-peak meter only while the editor is open. Measured with v0.2 and v0.3
  alternated on the same machine: Podcast preset -9 % (about -21 % with the editor closed), limiter with true
  peak 8x -40 %, all modules off -20 %, no configuration slower.

### Fixed
- **Delta listen of the limiter in true-peak mode** held the band guard's phase response (audible high-frequency
  residue even without gain reduction); the reference now goes through the same guard.

### Measured and not adopted
- **Multiband (low band first) limiter**: less voice ducking on plosive pops (2.8 -> 1.2 dB) but at most 0.2 dB
  under a kick and 5-11 dB more intermodulation (60 Hz + 1 kHz), depending on the variant, even with a release hold
  (`Analysis/Python/research/multiband_limiter_study.py`).

## [0.2.0] - 2026-12-21

Second release: the owner's improvement list for 0.2 (everything except validation and distribution).

### Added
- **True-peak band guard**: a 14th-order Chebyshev-II low-pass (stopband from 0.475 fs, -80 dB) in front of
  true-peak detection, switchable and crossfaded. Broadband noise up to Nyquist now stays within +0.032 dB of
  the ceiling at 4x and +0.002 dB at 8x (was +0.71 / +0.51 dB). Passband -0.01 dB at 20.4 kHz (44.1 kHz).
- **Latency modes**: Standard, **Compact** (the sample-peak limiter shares the gate lookahead: latency
  max(lookahead, limiter window) instead of their sum) and **Zero** (no lookahead, sample peak, 0 samples).
- **Fixed latency** option: the largest possible latency is always reported, so changing lookahead,
  oversampling or latency mode never makes the host re-align the session.
- **Ceiling-safe output** (on by default): positive output gain is applied in front of the limiter, so it
  can no longer push the output past the ceiling.
- **Release styles** for the limiter: Mode, Clean, Smooth, Punchy, Dense.
- **ADAA** (first-order antiderivative anti-aliasing) on the soft clipper's distortion residual: aliases about
  22-25 dB lower at 1x, the linear part passes unfiltered.
- **Adaptive gate threshold**: the open threshold follows the tracked noise floor plus an offset.
- **Duck mode**: inverse gate, the signal is attenuated by the range while the key (typically the external
  sidechain) is above the threshold.
- **Key EQ**: peaking filter on the sidechain (frequency, gain, Q) in addition to the HPF/LPF.
- **Breath cue**: breath relief now needs a breath-like spectral balance (high band vs mid band) clearly above
  the floor, so noise peaks in pauses and soft voiced sounds get none (pauses 0.45 dB deeper at breath 60 %,
  breaths preserved as before).
- **Consonant cue**: an onset of high-frequency energy refreshes the hold and re-opens the gate inside the
  re-open window, so weak word-final fricatives and plosive bursts are not cut.
- **Chatter indicator**: short re-open cycles per second (3 or more means the gate is flapping).
- **Upward expander**: a separate upward curve (boost above the threshold, up to min(range, 12 dB)), with Gentle,
  Moderate, Aggressive and Adaptive (threshold at the learned program level) characters; kept ceiling-safe in
  every latency mode.
- **Mid/Side detection**: mid and side are detected and gated separately (linked by Stereo Link); the limiter
  stays on left/right.
- **Surround** up to 7.1 (LCR, quad, 5.0, 5.1, 7.0, 7.1): all channels linked by Stereo Link; a sidechain with
  fewer channels than the bus is used as a mono key.
- **Loudness meter** after ITU-R BS.1770-5 / EBU R128: momentary, short-term and integrated LUFS (gated,
  resettable), K-weighting derived at every sample rate, surround channel weights; verified on the EBU Tech
  3341 reference cases (within 0.1 LU).
- **Loudness-matched bypass**: when enabled, the bypassed signal is played at the processed loudness (gated
  loudness of the last 10 s), so A/B comparisons are not fooled by level.
- **Delta listen**: hear what the gate and expander remove, what the limiter removes, or everything
  (time-aligned; processed output + delta = input).
- **Interface**: centre view with three tabs: *History* (zoom 2-40 s, freeze, gate threshold / expander
  threshold / limiter ceiling draggable on the graph), *Curves* (static transfer curves of gate with hysteresis
  or duck, expander downward or upward, limiter with drive and soft knee, each with the live level) and
  *Engineering*; loudness meter with -23 / -16 / -14 LUFS targets and reset; delta listen and loudness-matched
  bypass in the mode row; chatter indicator; floor confidence shows "learning..." while the floor is acquired;
  a warning when output gain above 0 dB can break the ceiling; a colour-blind-safe palette (Okabe & Ito);
  keyboard navigation (Tab, arrow keys, Ctrl+Z / Ctrl+Y) with visible focus; checked at 1x and 2x pixel
  density at the minimum, default and maximum window sizes. Default window 1280 x 860.
- **Floor tracking on continuous program**: a harmonicity measure (normalised autocorrelation of the mid band,
  80-800 Hz) and a long-term stationarity check now freeze the floor during sustained singing and legato music,
  which have little syllabic modulation. Stress test with continuous VocalSet singing and continuous synthetic
  music plus -60 dBFS noise: the floor was over-estimated by 11 / 27 dB on average (soft passages attenuated by
  up to 9 dB); now never over-estimated and 0.0 dB applied to the program. A steady hum is still acquired as
  the new floor (6.9 s). Speech-with-pauses tracking unchanged.
- **Preset bundles**: export the user presets or all presets into one `.zgbundle` file and import bundles or
  single preset files (names that already exist are imported as "... (imported)"; invalid entries are skipped
  and reported).
- **A/B morph**: a slider between the A/B button and BYPASS interpolates continuous settings between the two
  slots (choices and switches follow the nearer slot); both slots stay intact, and the A/B button jumps from a
  morph to the farther slot.
- **6 new factory presets** for the new features (150 in total): Voice-Over Ducking (External Key), Dynamics
  Restoration (Upward), M/S Room Cleanup, Adaptive Threshold Gate, Plosive-Proof Gate, Dense Loudness Limiter.
- **Measurement tools**: v0.2 measurement campaign (`run_v020_measurements.py`, report `V020_REPORT.md`), floor
  stress test, factory presets on real recordings (PTDB-TUG speech, VocalSet singing, shadow measurement),
  `zygate_render --tel-columns`, `zygate_perf` best-of-N.

### Not added (measured)
- **Multiband expansion** was prototyped and measured on real speech (PTDB-TUG) with added noise: with a
  realizable low-latency crossover a 3-band expander removed only 0.05-0.2 dB more noise during speech than the
  wideband one and attenuated pink noise in pauses less; even ideal (non-causal brickwall) bands gave at most
  1.3-3.4 dB. Not worth the phase, latency and CPU cost (Analysis/Python/research/multiband_expander_study.py).

### Changed
- **CPU**: halfband cascades (single precision, SSE2) for the soft-clipper oversampling, the true-peak
  detection and the output true-peak meter; the verification stage reuses the detection estimate while the
  gain is exactly unity; switched-off modules, key filters and the loudness-match meters are not computed;
  fewer logarithms per sample. Measured back to back on the same (busy) machine: Podcast defaults -44 %,
  true peak 8x -56 %, heaviest configuration -58 %, all modules off -22 %.
- True-peak interpolation uses band edges 0.465/0.535 fs (detection on halfband cascades, verification on a
  direct polyphase design).
- **Factory presets recalibrated on real recordings**: 36 speech presets gated the pauses with -70 dBFS noise but
  stopped closing with -62 dBFS noise (a floor their own descriptions include); their gate threshold now follows
  the tracked noise floor (offset 16-18 dB, the same threshold as before at a -70 dBFS floor). Every preset
  states every sound parameter explicitly.
- Latency in Standard mode at 48 kHz with the defaults: 255 samples (was 222): the true-peak interpolators are
  wider; Compact and Zero modes are available for low latency.
- 62 automatable parameters (was 46); new IDs only, the existing ones are unchanged, so sessions and presets
  from 0.1 load as before (new parameters take their defaults; Safe Output is on).
- Default window 1280 x 860, minimum 1160 x 780.

## [0.1.0] - 2026-12-20

First public release.

### Added
- **ZYGOTE Signal Control Architecture (ZSCA)**: shared signal analysis (AES17-scale peak/RMS detectors,
  short-term level, onsets, decay slope, syllabic modulation, three band levels) and signal state memory
  (noise floor, band floors, activity with hangover, program level, tail and floor confidence).
- **Gate** with hysteresis, S-shaped opening, dB-linear closing, hold, range, residual-noise floor target, breath
  relief and **Vocal Tail Preservation** (coherent-decay tail rule, adaptive hold learned from inter-word gaps,
  consonant re-open window). Peak, RMS and Hybrid detectors.
- **Downward expander** with soft knee and range, Custom/Gentle/Moderate/Aggressive/Adaptive characters, adaptive
  release on coherent tails and **Dynamic Floor Management** (windowed-minimum tracking with minimum-statistics bias
  correction, modulation-aware freeze, confidence, Auto/Hold/Manual modes).
- **Limiter** with provably ceiling-safe lookahead (two attack paths blended by **Transient-Aware Limiting**),
  release hold, two-stage release, sample-peak and true-peak modes (4x/8x detection with parabolic refinement plus
  a true-peak verification stage), soft/hard knee, oversampled pre-limiter soft clipper, stereo link, counted
  safety clamp.
- **Gain coordination**: deepest attenuation wins (tails also protected from the expander) or classic serial
  chaining; click-free module switches; exact neutrality when a module is off; constant latency.
- External sidechain input with HPF/LPF and listen; adjustable stereo link; mono and stereo; 44.1-192 kHz.
- 8 operating modes (Vocal Cleanup, Podcast, Broadcast, Singing, Streaming, Instrumental, Transient Control,
  Transparent), each a processing strategy with suggested settings.
- AUTO mode with confidence, hysteresis, Auto Amount and manual-override detection.
- 144 factory presets in 11 categories with descriptions, intended sources, expected behaviour and limitations;
  user presets, favourites, search, A/B comparison, undo/redo, reset to default.
- User interface in the ZYGOTE visual language: meters with true-peak read-out, dynamics view with per-module gain
  reduction, thresholds and floor estimate, engine status, engineering view, resizable window.
- Offline renderer, CPU meter, UI snapshot tool, Python measurement harness and the M12 measurement report.
- 33 automated test cases: DSP guarantees, all module combinations, presets, plugin state and real VST3 hosting.

### Known limitations
- True-peak mode can exceed the ceiling on white noise that extends up to Nyquist (measured worst case +0.71 dB at 4x,
  +0.51 dB at 8x; band-limited estimator, as in ITU-R BS.1770 meters); sample peaks never exceed the ceiling.
- Validation so far uses deterministic synthetic signals; listening tests on licensed real recordings are planned.
- Windows x64 only; binaries are not code-signed; no installer yet.
