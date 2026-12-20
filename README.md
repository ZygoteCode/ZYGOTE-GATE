# ZYGOTE GATE

**Original adaptive noise gate, downward expander and true-peak limiter — one coordinated dynamics-control processor.**
C++20 · JUCE 9 · CMake · VST3 + Standalone (Windows x64) · AGPL-3.0

![ZYGOTE GATE user interface](docs/images/zygote_gate_ui_v0.1.png)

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
| Signal Analysis Engine | Peak (fast/slow) and RMS detectors on the AES17 scale, short-term level, onsets, decay slope, syllabic modulation, three band levels — no FFT |
| Signal State Memory | Noise-floor estimate, per-band floors, activity with hangover, program level, tail and floor confidence |
| Gate Engine | Hysteresis state machine with S-shaped opening, dB-linear closing and **Vocal Tail Preservation** |
| Expander Engine | Downward expansion with soft knee and range, Gentle/Moderate/Aggressive/Adaptive characters, **Dynamic Floor Management** |
| Limiter Engine | Provably ceiling-safe lookahead limiting, release hold, two-stage release, **Transient-Aware Limiting**, true-peak detection and verification, oversampled soft clipper |
| Gain Coordination | "Deepest attenuation wins" (or classic serial), click-free module switches, exact neutrality when a module is off |
| Output verification | True-peak and sample-peak metering, ceiling-violation counter, latency read-out |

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

## Measured results (v0.1.0)

All numbers below come from `Analysis/Python/run_m12_measurements.py` (full report:
[`Analysis/Reports/M12_REPORT.md`](Analysis/Reports/M12_REPORT.md)), on deterministic synthetic signals, compared
with textbook baseline processors implemented in the same code base under matched settings.

| Measurement | ZYGOTE GATE | Baseline |
|---|---|---|
| Gate open / close threshold (set −50 / −56 dBFS, peak detector) | −50.00 / −55.65 dBFS | — |
| Gate attack / hold / release (set 1 / 50 / 100 ms) | 0.98 / 50.00 / 99.81 ms | — |
| HF splatter when opening on a 1 kHz tone, 1 ms / 3 ms attack | −102.0 / −120.2 dB | −82.8 / −92.1 dB |
| Speech corpus, late word tails (threshold −38 dBFS, hold 30 ms) | −0.00 dB | −0.57 dB (gate), −2.35 dB (expander) |
| Speech corpus, breaths | −3.4 dB (−2.1 dB with Breath 60 %) | −7.0 dB |
| Speech corpus, noise in pauses | −39.9 dB | −40.0 dB |
| Speech corpus, gate open/close transitions per second | 0.93 | 2.15 |
| Expander static curve vs theory (2:1 hard, 4:1 knee 12 dB) | ≤ 0.09 dB error | — |
| Noise-floor estimate error (pink noise + speech) | 0.06 dB mean | — |
| Limiter maximum sample peak (ceiling −1 dBFS, +6 dB drive, stress signals) | −1.000 dBFS | −0.64 dBFS (lookahead), +6.65 dBFS (no lookahead) |
| Limiter true peak, true-peak mode (HF tones, speech, impulses) | ≤ +0.03 dB over the ceiling | +1.86 dB (lookahead, sample peak only) |
| THD, 100 Hz tone limited by 6 dB | −163 dB (numerical floor) | −50.7 dB (lookahead) |
| SMPTE IMD (60 Hz + 7 kHz) limited by 6 dB | −68.8 dB | −39.5 dB |
| Energy change 3 ms before a drum hit (lookahead pre-dip) | −0.09 dB (transient awareness 100 %) | −0.54 dB |
| Inter-channel gain difference, 100 % stereo link | 0.00 dB | — |
| CPU, stereo 48 kHz, Podcast defaults (Ryzen 5 3600, one core) | 4.4 % | — |

What these numbers do **not** show yet: listening tests on real recordings (planned, see the measurement protocol)
and behaviour in every host. With white noise extending up to Nyquist the true-peak mode can exceed the ceiling by up
to 0.71 dB at 4x and 0.51 dB at 8x, because the true-peak estimator — like the ITU-R BS.1770 meter — is band-limited
(0.45 · fs, 0.475 · fs at 8x). Sample peaks are always at or below the ceiling.

## Features at a glance

- Gate, Expander and Limiter, each with a click-free enable switch; every one of the 8 combinations is tested.
- 8 operating modes that change the processing strategy (detector times, tail preservation, floor tracking, limiter
  release profile): Vocal Cleanup, Podcast, Broadcast, Singing, Streaming, Instrumental, Transient Control, Transparent.
- AUTO mode: measures noise floor, program level, peak distribution and transient density, recommends and applies
  gate/expander/limiter settings with confidence, hysteresis and manual override.
- 144 factory presets in 11 categories, each with description, intended source, expected behaviour and known
  limitations; user presets, favourites, search, A/B comparison, undo/redo, reset to default.
- Sidechain: internal or external key, HPF/LPF, listen. Stereo: adjustable link for gate/expander and for the limiter.
- Sample-peak and true-peak limiting, 1×/2×/4×/8× oversampling of the soft clipper and true-peak detection.
- Latency reported to the host (about 4.6 ms at 48 kHz by default); unchanged by module, true-peak or soft-clip
  switches. Mono and stereo, 44.1-192 kHz, any buffer size; no allocation or locking in the audio thread.
- Engineering view with live measurements (floor, confidence, gate state, true peak, ceiling verification, latency).

## Installation (Windows 10/11 x64)

Download `ZYGOTE-GATE-v0.1.0-windows-x64-VST3.zip` from the [Releases](https://github.com/ZygoteCode/ZYGOTE-GATE/releases)
page, copy the `ZYGOTE GATE.vst3` folder to `C:\Program Files\Common Files\VST3\` (administrator rights needed) and
rescan plug-ins in your host. A standalone build is also provided. The binaries are not code-signed.

## Building from source

Requirements: Visual Studio 2026 (or 2022) with the C++ workload (its bundled CMake and Ninja are used), Git, PowerShell.

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 3.16.1 into External/
.\scripts\build.ps1                # Release build + all tests (33 test cases incl. real VST3 hosting)
.\scripts\package_release.ps1      # release archives in dist/
```

Measurement harness (optional): create `.venv` with NumPy 2.4.6, SciPy 1.17.1 and Matplotlib 3.11.2, then run
`.venv\Scripts\python.exe Analysis\Python\run_m12_measurements.py`.

## Documentation

| Document | Content |
|---|---|
| [`docs/DSP_MATHEMATICS.md`](docs/DSP_MATHEMATICS.md) | Every equation of ZSCA, with the measured values behind each claim |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | Components, threads, real-time contract, state, tests, licensing |
| [`docs/MEASUREMENT_PROTOCOL.md`](docs/MEASUREMENT_PROTOCOL.md) | How every number is measured, tolerances, listening-test plan |
| [`docs/USER_MANUAL.md`](docs/USER_MANUAL.md) | Controls, modes, AUTO, latency, known limitations |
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
