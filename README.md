# ZYGOTE GATE

**Original adaptive noise gate, downward expander and true-peak limiter — one coordinated dynamics-control processor.**
C++20 · JUCE 9 · CMake · VST3 + Standalone (Windows x64) · AGPL-3.0 · **v0.2.0**

![ZYGOTE GATE user interface](docs/images/zygote_gate_ui_v0.2.png)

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
| Gate Engine | Hysteresis state machine with S-shaped opening, dB-linear closing, **Vocal Tail Preservation**, breath and consonant cues, adaptive threshold, duck mode, chatter detection |
| Expander Engine | Downward expansion with soft knee and range, Gentle/Moderate/Aggressive/Adaptive characters, **Dynamic Floor Management**; separate upward expansion |
| Limiter Engine | Provably ceiling-safe lookahead limiting, release hold and release styles, two-stage release, **Transient-Aware Limiting**, true-peak detection with a band guard, true-peak verification, anti-aliased oversampled soft clipper |
| Gain Coordination | "Deepest attenuation wins" (or classic serial), Mid/Side, ceiling-safe output gain, Standard / Compact / Zero / fixed latency, click-free module switches, exact neutrality when a module is off |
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
- **True-peak band guard** (new in 0.2): content between 0.475 fs and Nyquist cannot be interpolated accurately by
  any short filter, so a 14th-order Chebyshev-II low-pass (passband to 20.4 kHz at 44.1 kHz) sits in front of the
  true-peak detection: broadband noise now stays within +0.03 dB of the ceiling at 4x and +0.002 dB at 8x.

## Measured results (v0.2.0)

All numbers come from `Analysis/Python/run_v020_measurements.py` (full report:
[`Analysis/Reports/V020_REPORT.md`](Analysis/Reports/V020_REPORT.md)) and from the studies it collects, on
deterministic synthetic signals and on real recordings (PTDB-TUG speech and VocalSet singing with added noise),
compared with textbook baseline processors implemented in the same code base under matched settings.

| Measurement | ZYGOTE GATE | Baseline / before |
|---|---|---|
| Gate open / close threshold (set −50 / −56 dBFS, peak detector) | −50.00 / −55.65 dBFS | — |
| Gate attack / hold / release (set 1 / 50 / 100 ms) | 0.98 / 50.00 / 99.81 ms | — |
| HF splatter when opening on a 1 kHz tone, 1 ms / 3 ms attack | −102.0 / −120.2 dB | −82.8 / −92.1 dB |
| Speech corpus, late word tails (threshold −38 dBFS, hold 30 ms) | −0.00 dB | −0.57 dB (gate), −2.35 dB (expander) |
| Speech corpus, breaths (Breath 60 %) / noise in pauses | −2.1 dB / −39.9 dB | −7.0 dB / −40.0 dB |
| Speech corpus, gate open/close transitions per second | 0.93 | 2.15 |
| Expander static curve vs theory | ≤ 0.11 dB error | — |
| Noise-floor estimate error (pink noise + speech) | 0.06 dB mean | — |
| Noise-floor over-estimation on continuous singing / continuous music (new test) | none (program untouched, 0.0 dB) | +11 / +27 dB in the first 0.2 build (soft passages −9 dB) |
| Limiter maximum sample peak (ceiling −1 dBFS, +6 dB drive) | −1.000 dBFS | −0.64 dBFS (lookahead), +6.65 dBFS (no lookahead) |
| Limiter true peak, stress signals incl. broadband noise, 4x / 8x | −0.968 / −0.998 dBTP | −0.385 dBTP without the band guard (v0.1: up to +0.71 dB over) |
| THD, 100 Hz tone limited by 6 dB / SMPTE IMD | −163 dB / −68.8 dB | −50.7 dB / −39.5 dB |
| Energy change 3 ms before a drum hit (lookahead pre-dip) | −0.10 dB | −0.54 dB |
| Positive output gain (+6 dB) after a −1 dBFS limiter | −1.00 dBFS (Safe Output) | about +5 dBFS (gain after the limiter) |
| Integrated loudness, EBU Tech 3341 cases | within 0.1 LU | — |
| Soft-clipper aliasing (7.3 kHz, 1x, 6 dB over the clip level) | −57.6 / −67.3 dB | −32.7 / −45.5 dB without ADAA |
| Latency at 48 kHz: Standard / Compact / Zero | 255 / 72 / 0 samples | v0.1: 222 (Standard only) |
| CPU, Podcast defaults, same busy machine back to back | −44 % vs the first 0.2 build | — |

Multiband expansion was prototyped and **not** adopted: with realizable low-latency crossovers it removed only
0.05-0.2 dB more noise during real speech than the wideband expander (see the report).

What these numbers do **not** show yet: blind listening tests and behaviour in every host. The band guard removes
content above 0.475 fs in true-peak mode and adds 0.27 samples of group delay at low frequencies.

## Features at a glance

- Gate (or **duck**), Expander (downward or **upward**) and Limiter, each with a click-free enable switch; every one of
  the 8 combinations is tested.
- Gate: absolute or **adaptive threshold** (follows the noise floor), Vocal Tail Preservation, breath and consonant
  cues, chatter indicator, key EQ (bell) besides HPF/LPF on the detector, internal or external key.
- 8 operating modes that change the processing strategy: Vocal Cleanup, Podcast, Broadcast, Singing, Streaming,
  Instrumental, Transient Control, Transparent. AUTO mode with confidence, hysteresis and manual override.
- Limiter: sample peak or true peak with band guard, 1×/2×/4×/8× oversampling (halfband cascades), anti-aliased soft
  clipper, release styles (Mode, Clean, Smooth, Punchy, Dense), **ceiling-safe output gain**.
- Latency modes: **Standard**, **Compact** (the sample-peak limiter shares the gate lookahead), **Zero** (0 samples),
  plus **fixed latency** (always reports the maximum, so the host never re-aligns).
- **Loudness meter** (ITU-R BS.1770 / EBU R128: momentary, short-term, integrated; targets −23 / −16 / −14 LUFS),
  **loudness-matched bypass**, **delta listen** (hear what the gate/expander or the limiter removes).
- Mono, stereo (link, **Mid/Side**) and surround up to **7.1**; 44.1-192 kHz, any buffer size; no allocation or
  locking in the audio thread.
- 150 factory presets in 11 categories (description, intended source, expected behaviour, limitations), evaluated on
  real recordings; user presets, favourites, search, **bundle export/import**, A/B with **morph**, undo/redo.
- Interface: history view with draggable thresholds, zoom and freeze; transfer curves; engineering view;
  colour-blind-safe palette; keyboard navigation; resizable, checked at 1x and 2x pixel density.

![Transfer curves view](docs/images/zygote_gate_curves_v0.2.png)

## Installation (Windows 10/11 x64)

Download `ZYGOTE-GATE-v0.2.0-windows-x64-VST3.zip` from the [Releases](https://github.com/ZygoteCode/ZYGOTE-GATE/releases)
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
`.venv\Scripts\python.exe Analysis\Python\run_v020_measurements.py` (the real-recording studies read PTDB-TUG and
VocalSet from a local copy; see the measurement protocol).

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
| `Tools` | Offline renderer, CPU meter, UI snapshot tool |
| `Analysis` | Python measurement harness and generated reports |
| `docs` | Research, architecture, mathematics, measurement protocol, manual, roadmap, log |

## Licence

ZYGOTE GATE is free software under the **GNU Affero General Public License v3.0** (see [`LICENSE`](LICENSE)). It uses
JUCE under JUCE's AGPLv3 licence option; third-party components are listed in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

Product names mentioned in the documentation (for example Drawmer DS201, Valley People Dyna-mite, dbx 160, SSL) are
used only as engineering references; ZYGOTE GATE is not affiliated with, endorsed by or an emulation of any of them.
