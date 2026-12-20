#pragma once

#include "DSP/ZSCA/ZscaParameters.h"

namespace zygote::dsp
{
/** Internal per-mode constants (docs/DSP_MATHEMATICS.md section 10). Each value has a documented
    purpose; modes differ in how they analyse, preserve, track and limit, not only in knob values. */
struct ZscaStrategy
{
    // Detectors (section 4.1)
    double peakFastReleaseMs;   // opening detector (Peak, Hybrid open)
    double peakSlowReleaseMs;   // Hybrid close detector: holds through waveform valleys
    double rmsMs;               // RMS window (AES17 scale)

    // Dynamic Floor Management (section 6.3)
    double floorWindowS;        // windowed-minimum length
    double floorRiseDbPerS;     // maximum rise of the estimate
    double floorFallDbPerS;     // maximum fall of the estimate
    double floorBelowActiveDb;  // the floor never comes closer than this to the active level

    // Vocal Tail Preservation (section 5.3)
    double tailMarginDb;        // tails are followed down to floor + margin (at full preservation)
    double decayMinDbPerS;      // slower than this the level is a plateau (noise), not a decay
    double tailMaxS;            // upper bound of a followed tail
    double reopenWindowMs;      // after closing starts, weak consonants may re-open the gate
    double reopenDropDb;        // ... with a threshold lowered by this much (x preservation)
    double gapHoldFactor;       // adaptive hold = factor x typical inter-word gap (x preservation)

    // Expander (section 6.2)
    double adaptiveReleaseMax;  // release multiplier on coherent tails at full Adaptive Release

    // Limiter (section 7)
    double releaseSlowFactor;   // sustained-GR release = release x factor (at full transient awareness)
    double releaseFastFactor;   // short-peak release = release x factor (at full transient awareness)
    double shortWindowFraction; // short attack window / lookahead
    double truePeakMarginDb;    // internal margin below the ceiling in true-peak mode
    double releaseHoldMs;       // GR hold before the release: >= half the lowest fundamental period

    // Coordination (section 8)
    double tailRelief;          // 0..1, how much a preserved gate tail relieves the expander
};

ZscaStrategy strategyFor (ZscaMode mode) noexcept;

/** Overrides the limiter release constants of a strategy with a release style (Mode keeps them).
    Heuristic values chosen by listening intent and checked by measurement (DSP_MATHEMATICS 7.5):
      Clean  - hold 15 ms, slow x4,   fast x0.6  (low distortion, moderate recovery)
      Smooth - hold 20 ms, slow x8,   fast x0.8  (slow, no audible pumping)
      Punchy - hold 6 ms,  slow x2.5, fast x0.2  (fast recovery after short peaks)
      Dense  - hold 3 ms,  slow x1.5, fast x0.15 (loud, dense; more distortion on bass) */
void applyReleaseStyle (ZscaStrategy& strategy, ReleaseStyle style) noexcept;

/** Suggested user-parameter values when a mode is selected in the user interface. */
ZscaParameters modeDefaults (ZscaMode mode) noexcept;

} // namespace zygote::dsp
