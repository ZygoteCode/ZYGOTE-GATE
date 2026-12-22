# ZYGOTE GATE

**Original adaptive noise gate, downward expander and true-peak limiter — one coordinated dynamics-control processor.**
C++20 · JUCE 9 · CMake · VST3 + Standalone (Windows x64) · AGPL-3.0 · **v0.3.0**

![ZYGOTE GATE user interface](docs/images/zygote_gate_ui_v0.3.png)

ZYGOTE GATE controls the boundary between wanted and unwanted signal: it removes noise in the pauses, keeps word
endings, weak consonants, breaths and natural decays, controls low-level noise with downward expansion and protects
the output with a ceiling-safe peak / true-peak limiter. The three processors can be used alone, in any pair, or all
together, and they are coordinated by one documented architecture instead of fighting each other.

The DSP is fully deterministic and runs locally in real time: no cloud processing, no AI service, no neural network.
Primary target: spoken word and vocals (podcast, streaming, voice-over, audiobooks, dialogue, singing); the design is
also useful for instruments and general audio.

## Why another gate?

Independent gates, expanders and limiters interact badly: gates cut word endings, expanders exaggerate or pump the
noise floor, breaths disappear, limiters distort or overshoot, stereo images move, and two modules apply
contradictory gain changes. ZYGOTE GATE is built around the **ZYGOTE Signal Control Architecture (ZSCA)**:

| ZSCA component | What it does |
|---|---|
| Signal Analysis Engine | Peak (fast/slow) and RMS detectors on the AES17 scale, short-term level, onsets, decay slope, syllabic modulation, three band levels, high-frequency onsets, spectral tilt, harmonicity — no FFT |
| Signal State Memory | Noise-floor estimate (modulated and tonal activity evidence, long-term stationarity), per-band floors, activity with hangover, program level, tail and floor confidence |
| Gate Engine | Hysteresis state machine with S-shaped opening, dB-linear closing, **Vocal Tail Preservation**, **Voice Focus** (the threshold follows voicing), breath and consonant cues, adaptive threshold, duck mode, chatter detection |
| Expander Engine | Downward expansion with soft knee and range, Gentle/Moderate/Aggressive/Adaptive characters, **Dynamic Floor Management**; separate upward expansion |
| Limiter Engine | Provably ceiling-safe lookahead limiting, release hold and release styles, two-stage release, **Transient-Aware Limiting**, true-peak detection with a band guard designed for the audio band at every sample rate, true-peak verification, anti-aliased oversampled soft clipper |
| Gain Coordination | "Deepest attenuation wins" (or classic serial), Mid/Side, ceiling-safe output gain, Standard / Compact / Compact TP / Zero / fixed latency, click-free module switches, exact neutrality when a module is off |
| Output verification | True-peak and sample-peak metering, ITU-R BS.1770 loudness, loudness-matched bypass, delta listen, ceiling-violation counter, latency read-out |

### Signature features

- **Vocal Tail Preservation** (gate): while the level keeps decaying coherently above the noise floor the gate
  stays open (a plateau — noise or room tone — ends the tail); the hold adapts to the speaker's typical inter-word
  gaps; weak final consonants can re-open the gate for a short window. 0 % gives a classic gate.
- **Dynamic Floor Management** (expander): windowed-minimum noise-floor tracking with a minimum-statistics bias
  correction, frozen only by signal that is both clearly above the floor *and* modulated like speech or music (so a
  new steady noise source is still acquired), with confidence and Auto / Hold / Manual modes. The Adaptive character
  places the threshold above the tracked floor and attenuates the floor itself by the full range.
- **Transient-Aware Limiting** (limiter): two lookahead paths — each one provably never lets a sample exceed the
  ceiling — are blended by a transientness measure, so short high-crest peaks get a shorter pre-dip and a faster
  release while sustained limiting releases slowly. A release hold removes gain ripple on low-frequency waveforms.
- **Voice Focus** (gate, new in 0.3): a deterministic voice detector — the periodicity of the voice band, above the
  periodicity the pauses have, with voice-band energy above its floor. Voiced syllables below the threshold still
  open the gate; noises away from any voicing (key clicks, desk bumps, clothing rustle) need up to 18 dB more and no
  longer stretch the tail after a phrase. No neural network, no added latency.
- **True-peak band guard**: content near Nyquist cannot be interpolated accurately by any short filter, so a
  Chebyshev-II low-pass (flat to 20.45 kHz at every sample rate) sits in front of the true-peak detection. Since 0.3
  the whole true-peak chain is designed for the audio band instead of a fixed fraction of the sample rate: shorter
  filters, lower latency at 48 kHz and above, equal or better accuracy.

## Measured results (v0.3.0)

All numbers come from `Analysis/Python/run_v030_measurements.py`, which repeats the whole v0.2 campaign on the
v0.3 engine and adds the v0.3 measurements (full report: [`Analysis/Reports/V030_REPORT.md`](Analysis/Reports/V030_REPORT.md)),
and from the studies it collects, on deterministic synthetic signals and on real recordings (PTDB-TUG speech and
VocalSet singing with added noise), compared with textbook baseline processors implemented in the same code base
under matched settings and, where marked, with v0.2.0 built from its tag.

| Measurement | ZYGOTE GATE 0.3 | Baseline / before |
|---|---|---|
| Gate open / close threshold (set −50 / −56 dBFS, peak detector) | −50.00 / −55.65 dBFS | — |
| Gate attack / hold / release (set 1 / 50 / 100 ms) | 0.98 / 50.00 / 99.81 ms | — |
| HF splatter when opening on a 1 kHz tone, 1 ms / 3 ms attack | −102.0 / −120.2 dB | −82.8 / −92.1 dB |
| Speech corpus, late word tails (threshold −38 dBFS, hold 30 ms) | −0.00 dB | −0.57 dB (gate), −2.35 dB (expander) |
| Speech corpus, breaths (Breath 60 %) / noise in pauses | −2.1 dB / −39.9 dB | −7.0 dB / −40.0 dB |
| Speech corpus, gate open/close transitions per second | 0.93 | 2.15 |
| **Voice Focus 100 %** (Podcast Complete, held-out PTDB-TUG speakers): clicks, knocks and rustles between words / pause noise / consonant onsets / gate switching | **−5.10 dB / −9.54 dB** / −0.33 dB / **0.35 per s** | Voice Focus 0 %: −0.40 / −4.27 / −0.07 dB / 0.72 per s |
| Expander static curve vs theory | ≤ 0.09 dB error | v0.2: ≤ 0.11 dB |
| Noise-floor estimate error (pink noise + speech) | 0.06 dB mean | — |
| Noise-floor over-estimation on continuous singing / continuous music | none (program untouched, 0.0 dB) | +11 / +27 dB in the first 0.2 build |
| Limiter maximum sample peak (ceiling −1 dBFS, +6 dB drive) | −1.000 dBFS | −0.64 dBFS (lookahead), +6.65 dBFS (no lookahead) |
| Limiter true peak, stress signals incl. broadband noise, 4x / 8x (worst of 44.1 / 48 / 96 kHz) | −0.968 / −0.998 dBTP | −0.385 dBTP without the band guard (as v0.2); at 96 kHz 4x: −0.991 (v0.2: −0.968) |
| THD, 100 Hz tone limited by 6 dB / SMPTE IMD | −163 dB / −68.8 dB | −50.7 dB / −39.5 dB |
| THD under true-peak limiting, 100 Hz-3 kHz at 44.1 / 48 / 96 kHz (worst) | **−151.9 dB** | v0.2: −148.9 dB (48 kHz, 300 Hz) |
| Frequency response, true peak + band guard, 20 Hz-20 kHz (exact, periodic noise) | flat within 0.00005 dB at every rate | v0.2: same |
| Energy change 3 ms before a drum hit (lookahead pre-dip) | −0.09 dB | −0.54 dB |
| Limiter Delta listen with nothing to limit (true peak + guard, noise at −30 dBFS) | silent (−327 dB) | v0.2: only 1.1 dB below the signal |
| Positive output gain (+6 dB) after a −1 dBFS limiter | −1.00 dBFS (Safe Output) | about +5 dBFS (gain after the limiter) |
| Integrated loudness, EBU Tech 3341 cases 1 / 3 (target −23 LUFS) | −22.99 / −23.01 LUFS | — |
| Soft-clipper aliasing (7.3 kHz, 1x, 6 dB over the clip level) | −57.6 / −67.3 dB | −32.7 / −45.5 dB without ADAA |
| Latency at 48 kHz: Standard / Compact / **Compact TP** / Zero | **216** / 72 / **144** / 0 samples | v0.2: 255 / 72 / — / 0 |
| Latency at 96 kHz: Standard / Compact TP | **335** / **191** samples | v0.2: 399 / — |
| CPU, Podcast defaults (48 kHz stereo, % of one core) / editor closed | 6.84 % / 5.96 % | v0.2: 7.49 % (measured alternately, same machine) |
| CPU, limiter with 8x true peak | **6.74 %** | v0.2: 11.28 % |
| Regression against v0.2.0: every factory preset and latency mode at 44.1 / 48 / 96 kHz (468 renders) | 0 sample peaks above the ceiling or v0.2; true peak over the ceiling at most 0.013 dB (v0.2: 0.017 dB) | 44.1 kHz: within −101 dB of v0.2 |

Multiband expansion (v0.2) and **multiband limiting (v0.3)** were prototyped, measured and **not** adopted. Two-band
limiting halved the voice ducking under plosive pops (−2.79 → −1.18 dB) but barely helped under a kick drum
(−2.34 → −2.12 dB) and raised intermodulation by 5.4 dB; multiband expansion removed only 0.05-0.2 dB more noise
during real speech than the wideband expander (see the reports).

What these numbers do **not** show yet: blind listening tests and behaviour in every host. In true-peak mode the band
guard passes 20 Hz-20.45 kHz within 0.011 dB and removes the content near Nyquist (above 0.475 fs at 44.1 kHz,
21.35 kHz at 48 kHz, 39.2 kHz at 96 kHz); its low-frequency group delay is 0.27 samples at 44.1 kHz and at most
12.5 µs at any rate (0.59 samples at 48 kHz). With the guard off, above 44.1 kHz the true-peak chain uses the
full-band interpolators of v0.2 with their latency (48 kHz Podcast: 255 samples), so that switch changes the latency
there. At 48 kHz three of the 156 regression renders read up to 0.008 dB higher
true peak on the test programme than with v0.2 (none above the v0.2 worst case); many read lower (up to
0.23 dB).

## Measured comparison with other plug-ins (v0.3.0)

Every plug-in — ZYGOTE GATE's own VST3 included — was run through the same VST3 host (JUCE's VST3 hosting,
48 kHz, stereo, 512-sample blocks, output aligned with the latency each plug-in reports), on the same files, with
the same analysis (`Analysis/Python/run_competitor_comparison.py`; settings and versions of every run in
[`Analysis/Reports/competitor_comparison.json`](Analysis/Reports/competitor_comparison.json)). Only plug-ins
installed on the development machine with their own licences were used. These are measurements on these tests and
these settings, not a ranking of products; all trademarks belong to their owners, who have no part in this project.

**Limiters** — ceiling −1 dB, +6 dB of drive, true peak on where the plug-in has it, 4x oversampling where that is
the plug-in's true-peak setting (ZYGOTE GATE at 1x: its oversampling only serves the soft clipper; its true-peak
detection is always at least 4x). Other settings at each plug-in's defaults.

| Plug-in (version) | Worst true peak on stress signals | THD, 100 Hz, 6 dB GR | SMPTE IMD | Energy 3 ms before a hit | Speech loudness at the ceiling | Latency (samples) | CPU |
|---|---|---|---|---|---|---|---|
| **ZYGOTE GATE 0.3** (Standard / Compact TP) | **−0.976 dBTP** | **−168 dB** | −99 dB | **−0.74 dB** | −17.94 LUFS | 216 / **144** | 5.9 % |
| FabFilter Pro-L 2 (2.2.5) | −0.22 dBTP | −59 dB | −45 dB | +11.5 dB | −18.80 LUFS | 3138 | 6.2 % |
| iZotope Ozone 12 Maximizer (12.0.2) ¹ | +2.86 dBTP | −23 dB | −17 dB | −1.04 dB | −18.80 LUFS | 810 | **0.9 %** |
| Sonible smart:limit (1.1.6) | −0.55 dBTP | −159 dB | −77 dB | +8.0 dB | **−17.87 LUFS** | 2720 | 8.5 % |
| Sonible pure:limit (1.0.2) | −0.71 dBTP | −124 dB | **−110 dB** | +7.0 dB | −18.10 LUFS | 2720 | 9.2 % |
| IK Multimedia Brickwall Limiter (6.3.0) ² | +0.16 dBTP | −30 dB | −25 dB | +8.7 dB | −18.97 LUFS | **75** | 2.5 % |

¹ Its true-peak option is not exposed to the host as a parameter: measured at its defaults. ² Sample-peak limiter.
True peak: 32x FFT reference (a 4x BS.1770 meter reads ZYGOTE GATE at −1.00 dBTP). "Energy before a hit" is the
change 3 ms before drum-like hits (0 = untouched; negative = lookahead pre-dip; positive = energy added before the
hit, such as filter pre-ringing).
ZYGOTE GATE leads on true-peak accuracy, harmonic distortion, pre-hit transparency and latency among the true-peak
limiters; Sonible pure:limit has lower intermodulation (−110 vs −99 dB, both far below audibility), smart:limit is
0.07 LU louder at the same ceiling, and Ozone and IK cost less CPU. CPU figures come from a shared, busy machine.

**Gates** — real speech (PTDB-TUG speakers not used for tuning) over −60 dBFS room noise with key clicks, desk
bumps and clothing rustle in the pauses; energy change per labelled region (0 dB = untouched). Same intent for
every gate: threshold 18 dB over the floor (also −6 / +6 dB for the level gates), range 24 dB, attack 1.5 ms,
hold 80 ms, release 250 ms, lookahead 1.5 ms where available.

| Plug-in | Noise events in pauses | Noise in pauses | Soft voiced speech | Word-initial consonants | Latency (samples) | CPU |
|---|---|---|---|---|---|---|
| **ZYGOTE GATE 0.3, Voice Focus 100 %** | **−4.35 dB** | −11.4 dB | −0.06 dB | −0.24 dB | 216 | 4.8 % |
| ZYGOTE GATE 0.3, Voice Focus 100 % + expander | −4.39 dB | −15.5 dB | −0.14 dB | −0.33 dB | 216 | 6.8 % |
| ZYGOTE GATE 0.3, Voice Focus 0 % | −0.01 dB | −3.8 dB | 0.00 dB | 0.00 dB | 216 | 3.4 % |
| FabFilter Pro-G 1.4.1 (Classic), threshold −48 / −42 / −36 | 0.00 / −0.01 / −0.03 dB | −0.6 / −4.8 / −5.6 dB | 0.00 / 0.00 / −0.01 dB | 0.00 / 0.00 / −0.01 dB | 480 | 0.8-1.2 % |
| iZotope Nectar 4 Gate 4.1, threshold −48 / −42 / −36 | −0.05 / −0.12 / −0.38 dB | −6.4 / −9.8 / −11.7 dB | −0.01 / −0.03 / −0.10 dB | −0.01 / −0.03 / −0.05 dB | 47 | 0.6 % |
| iZotope Neutron 5 Gate 5.1, threshold −48 / −42 / −36 | −0.07 / −0.10 / −0.17 dB | −3.8 / −5.2 / −5.6 dB | 0.00 / −0.01 / −0.03 dB | −0.01 / −0.05 / −0.07 dB | 0 | 0.6 % |
| Accentize VoiceGate 2.1 (neural network), sensitivity 25 / 50 / 75 | −17.7 / −19.2 / −20.4 dB | −24.2 dB | −0.04 / −0.06 / −0.11 dB | −0.08 / −0.10 / −0.13 dB | 5120 (107 ms) | 22-43 % |

Among the low-latency gates, Voice Focus is the only one that keeps non-voice noises from opening the gate
(about 4 dB less than any level gate at any threshold tried), with pause-noise reduction comparable to the most
aggressive level-gate setting. The neural-network gate removes far more of those noises and of the pause noise, at
107 ms of latency and 5-9 times the CPU — not usable for live or tracking work, where ZYGOTE GATE runs at 4.5 ms.
Waves plug-ins could not be measured: the WaveShell (16.7) looks for `WMIC.exe`, which current Windows 11 no longer
ships, and hangs while it is scanned.

## Features at a glance

- Gate (or **duck**), Expander (downward or **upward**) and Limiter, each with a click-free enable switch; every one of
  the 8 combinations is tested.
- Gate: absolute or **adaptive threshold** (follows the noise floor), **Voice Focus** (the threshold follows
  voicing), Vocal Tail Preservation, breath and consonant cues, chatter indicator, key EQ (bell) besides HPF/LPF on
  the detector, internal or external key.
- 8 operating modes that change the processing strategy: Vocal Cleanup, Podcast, Broadcast, Singing, Streaming,
  Instrumental, Transient Control, Transparent. AUTO mode with confidence, hysteresis and manual override.
- Limiter: sample peak or true peak with band guard, 1×/2×/4×/8× oversampling (halfband cascades), anti-aliased soft
  clipper, release styles (Mode, Clean, Smooth, Punchy, Dense), **ceiling-safe output gain**.
- Latency modes: **Standard**, **Compact** (the sample-peak limiter shares the gate lookahead), **Compact TP** (the
  same with true-peak detection and verification), **Zero** (0 samples), plus **fixed latency** (always reports the
  maximum, so the host never re-aligns).
- **Loudness meter** (ITU-R BS.1770 / EBU R128: momentary, short-term, integrated; targets −23 / −16 / −14 LUFS),
  **loudness-matched bypass**, **delta listen** (hear what the gate/expander or the limiter removes).
- Mono, stereo (link, **Mid/Side**) and surround up to **7.1**; 44.1-192 kHz, any buffer size; no allocation or
  locking in the audio thread.
- 152 factory presets in 11 categories (description, intended source, expected behaviour, limitations), evaluated on
  real recordings; user presets, favourites, search, **bundle export/import**, A/B with **morph**, undo/redo.
- SSE2 and **AVX** kernels chosen at run time, bit-identical results on every CPU.
- Interface: history view with draggable thresholds, zoom and freeze; transfer curves; engineering view;
  colour-blind-safe palette; keyboard navigation; resizable, checked at 1x and 2x pixel density.

![Transfer curves view](docs/images/zygote_gate_curves_v0.3.png)

## Installation (Windows 10/11 x64)

Download `ZYGOTE-GATE-v0.3.0-windows-x64-VST3.zip` from the [Releases](https://github.com/ZygoteCode/ZYGOTE-GATE/releases)
page, copy the `ZYGOTE GATE.vst3` folder to `C:\Program Files\Common Files\VST3\` (administrator rights needed) and
rescan plug-ins in your host. A standalone build is also provided. The binaries are not code-signed.

## Building from source

Requirements: Visual Studio 2026 (or 2022) with the C++ workload (its bundled CMake and Ninja are used), Git, PowerShell.

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 3.16.1 into External/
.\scripts\build.ps1                # Release build + all tests (58 test cases incl. real VST3 hosting)
.\scripts\package_release.ps1      # release archives in dist/
```

Measurement harness (optional): create `.venv` with NumPy 2.4.6, SciPy 1.17.1 and Matplotlib 3.11.2, then run
`.venv\Scripts\python.exe Analysis\Python\run_v030_measurements.py` (the real-recording studies read PTDB-TUG and
VocalSet from a local copy; the comparison needs the plug-ins installed; see the measurement protocol).

## Documentation

| Document | Content |
|---|---|
| [`docs/DSP_MATHEMATICS.md`](docs/DSP_MATHEMATICS.md) | Every equation of ZSCA, with the measured values behind each claim |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | Components, threads, real-time contract, state, tests, licensing |
| [`docs/MEASUREMENT_PROTOCOL.md`](docs/MEASUREMENT_PROTOCOL.md) | How every number is measured, tolerances, listening-test plan |
| [`docs/USER_MANUAL.md`](docs/USER_MANUAL.md) | Controls, modes, AUTO, latency modes, loudness, presets, known limitations |
| [`CHANGELOG.md`](CHANGELOG.md) | Changes by version |
| [`docs/RESEARCH.md`](docs/RESEARCH.md) | Research report (analog references, digital limiting and true peak, gates and noise-floor estimation, stereo and psychoacoustics) |
| [`docs/DEVELOPMENT_ROADMAP.md`](docs/DEVELOPMENT_ROADMAP.md), [`docs/DEVELOPMENT_LOG.md`](docs/DEVELOPMENT_LOG.md) | Status and decisions |

The technical documents are written in Italian; README, user interface, presets and release notes are in English.

## Repository layout

| Path | Content |
|---|---|
| `Source/DSP` | JUCE-independent C++20 DSP library (all signal processing) |
| `Source/PluginProcessor`, `Parameters`, `Presets`, `Utilities`, `PluginEditor`, `UI` | JUCE plugin, parameters, presets, AUTO, user interface |
| `Presets/Factory`, `Presets/Authoring` | Factory presets (JSON) and the script that authors them |
| `Tests` | Catch2 unit, integration, preset and VST3-hosting tests |
| `Tools` | Offline renderer, CPU meter, UI snapshot tool, VST3 host for comparisons |
| `Analysis` | Python measurement harness and generated reports |
| `docs` | Research, architecture, mathematics, measurement protocol, manual, roadmap, log |

## Licence

ZYGOTE GATE is free software under the **GNU Affero General Public License v3.0** (see [`LICENSE`](LICENSE)). It uses
JUCE under JUCE's AGPLv3 licence option; third-party components are listed in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

Product names mentioned in the documentation (for example Drawmer DS201, Valley People Dyna-mite, dbx 160, SSL) are
used only as engineering references; ZYGOTE GATE is not affiliated with, endorsed by or an emulation of any of them.
