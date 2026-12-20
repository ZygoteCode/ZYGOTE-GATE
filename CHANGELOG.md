# Changelog

All notable changes to ZYGOTE GATE are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses [Semantic Versioning](https://semver.org/).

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
