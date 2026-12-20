# ZYGOTE GATE

**Original adaptive noise gate, downward expander and true-peak limiter — one coordinated dynamics-control processor.**
C++20 · JUCE 9 · CMake · VST3 (Windows x64) · AGPL-3.0

> **Status: in development.** The project foundation (milestone M2) is in place: buildable VST3 and Standalone,
> 46 automatable parameters, sidechain bus, state handling and automated tests including real VST3 hosting.
> The signal-processing engines are being implemented milestone by milestone (see
> [`docs/DEVELOPMENT_ROADMAP.md`](docs/DEVELOPMENT_ROADMAP.md)). No release has been published yet.

## What ZYGOTE GATE is

Traditional gates, expanders and limiters usually run as independent processors, and their interaction causes familiar
problems: word endings cut by the gate, background noise exaggerated by the expander, breaths disappearing, unstable
noise floors, transients flattened, limiter distortion, stereo images shifting, contradictory gain changes.

ZYGOTE GATE is built around the **ZYGOTE Signal Control Architecture (ZSCA)**: a shared signal-analysis engine and a
multi-timescale signal-state memory feed three independently switchable processors — **Gate**, **Expander** and
**Limiter** — whose gains are combined by a mathematically documented **gain-coordination engine**. Every module can be
used alone, in any pair, or all together; a disabled module is exactly neutral.

Planned signature features (each one is documented, measured and tested before it is claimed):

- **Vocal Tail Preservation** (gate): adaptive hold and decay tracking so that word endings, weak consonants and natural
  decays are not cut, with a user-adjustable amount.
- **Dynamic Floor Management** (expander): deterministic noise-floor tracking with freeze during signal activity,
  confidence estimation and manual override.
- **Transient-Aware Limiting** (limiter): a gain trajectory that adapts to peak duration and crest factor while always
  respecting the ceiling, with sample-peak and true-peak modes and oversampling.

Primary target: spoken word and vocals (podcast, streaming, voice-over, audiobooks, dialogue, singing); the architecture
is also meant for instruments and general audio.

The DSP is fully deterministic and runs locally in real time: no cloud processing, no AI service, no neural network.

## Building from source (Windows)

Requirements: Visual Studio 2026 (or 2022) with the C++ workload (the bundled CMake and Ninja are used), Git, PowerShell.

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 3.16.1 into External/
.\scripts\build.ps1                # Release build + all tests
```

Artefacts: `build\release\Source\ZygoteGate_artefacts\Release\VST3\ZYGOTE GATE.vst3` and
`...\Standalone\ZYGOTE GATE.exe`.

## Repository layout

| Path | Content |
|---|---|
| `Source/DSP` | JUCE-independent C++20 DSP library (all signal processing) |
| `Source/PluginProcessor`, `Source/Parameters` | JUCE plugin adapter, parameter layout, state |
| `Tests` | Catch2 unit, integration and VST3-hosting tests |
| `docs` | Research, architecture, mathematics, measurement protocol, roadmap, development log |

## Licence

ZYGOTE GATE is free software under the **GNU Affero General Public License v3.0** (see [`LICENSE`](LICENSE)). It uses
JUCE under JUCE's AGPLv3 licence option; third-party components are listed in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

Product names mentioned in the documentation (for example Drawmer DS201, Valley People Dyna-mite, dbx 160) are used only
as engineering references; ZYGOTE GATE is not affiliated with, endorsed by or an emulation of any of them.
