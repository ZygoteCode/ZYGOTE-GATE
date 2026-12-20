#include "DSP/ZSCA/ZscaStrategy.h"

namespace zygote::dsp
{
ZscaStrategy strategyFor (ZscaMode mode) noexcept
{
    // Baseline: Vocal Cleanup. Values are design choices calibrated by measurement
    // (Analysis/Reports), documented in DSP_MATHEMATICS.md section 10.
    ZscaStrategy s {};
    s.peakFastReleaseMs   = 8.0;
    s.peakSlowReleaseMs   = 50.0;
    s.rmsMs               = 10.0;
    s.floorWindowS        = 3.0;
    s.floorRiseDbPerS     = 10.0;
    s.floorFallDbPerS     = 20.0;
    s.floorBelowActiveDb  = 15.0;
    s.tailMarginDb        = 6.0;
    s.decayMinDbPerS      = 12.0;
    s.tailMaxS            = 1.2;
    s.reopenWindowMs      = 180.0;
    s.reopenDropDb        = 6.0;
    s.gapHoldFactor       = 1.2;
    s.adaptiveReleaseMax  = 3.0;
    s.releaseSlowFactor   = 4.0;
    s.releaseFastFactor   = 0.35;
    s.shortWindowFraction = 0.25;
    s.truePeakMarginDb    = 0.0;
    s.releaseHoldMs       = 10.0;
    s.tailRelief          = 1.0;

    switch (mode)
    {
        case ZscaMode::VocalCleanup:
            break;
        case ZscaMode::Podcast:
            s.tailMarginDb = 5.0;
            s.tailMaxS = 1.5;
            s.reopenWindowMs = 220.0;
            s.gapHoldFactor = 1.4;
            s.adaptiveReleaseMax = 3.5;
            break;
        case ZscaMode::Broadcast:
            s.tailMarginDb = 8.0;
            s.tailMaxS = 0.8;
            s.reopenWindowMs = 150.0;
            s.gapHoldFactor = 1.1;
            s.releaseSlowFactor = 5.0;
            s.shortWindowFraction = 0.3;
            break;
        case ZscaMode::Singing:
            s.peakSlowReleaseMs = 80.0;
            s.tailMarginDb = 4.0;
            s.decayMinDbPerS = 6.0;
            s.tailMaxS = 3.0;
            s.reopenWindowMs = 250.0;
            s.gapHoldFactor = 1.6;
            s.adaptiveReleaseMax = 4.0;
            s.floorWindowS = 5.0;
            s.floorRiseDbPerS = 8.0;
            s.releaseHoldMs = 12.0;
            s.floorBelowActiveDb = 18.0;
            break;
        case ZscaMode::Streaming:
            s.floorWindowS = 2.5;
            s.floorRiseDbPerS = 12.0;
            s.gapHoldFactor = 1.5;
            break;
        case ZscaMode::Instrumental:
            s.peakFastReleaseMs = 5.0;
            s.peakSlowReleaseMs = 40.0;
            s.rmsMs = 5.0;
            s.decayMinDbPerS = 10.0;
            s.tailMaxS = 2.0;
            s.reopenWindowMs = 100.0;
            s.reopenDropDb = 4.0;
            s.gapHoldFactor = 1.0;
            break;
        case ZscaMode::TransientControl:
            s.peakFastReleaseMs = 3.0;
            s.peakSlowReleaseMs = 25.0;
            s.rmsMs = 3.0;
            s.tailMarginDb = 8.0;
            s.decayMinDbPerS = 20.0;
            s.tailMaxS = 0.6;
            s.reopenWindowMs = 60.0;
            s.reopenDropDb = 3.0;
            s.gapHoldFactor = 0.8;
            s.releaseFastFactor = 0.25;
            s.shortWindowFraction = 0.15;
            s.releaseSlowFactor = 3.0;
            s.releaseHoldMs = 5.0;
            break;
        case ZscaMode::Transparent:
            s.gapHoldFactor = 1.3;
            s.adaptiveReleaseMax = 2.0;
            s.releaseSlowFactor = 3.0;
            s.releaseFastFactor = 0.5;
            s.releaseHoldMs = 15.0;
            break;
        case ZscaMode::Count:
            break;
    }
    return s;
}

void applyReleaseStyle (ZscaStrategy& s, ReleaseStyle style) noexcept
{
    switch (style)
    {
        case ReleaseStyle::Mode:   break;
        case ReleaseStyle::Clean:  s.releaseHoldMs = 15.0; s.releaseSlowFactor = 4.0; s.releaseFastFactor = 0.6; break;
        case ReleaseStyle::Smooth: s.releaseHoldMs = 20.0; s.releaseSlowFactor = 8.0; s.releaseFastFactor = 0.8; break;
        case ReleaseStyle::Punchy: s.releaseHoldMs = 6.0;  s.releaseSlowFactor = 2.5; s.releaseFastFactor = 0.2; break;
        case ReleaseStyle::Dense:  s.releaseHoldMs = 3.0;  s.releaseSlowFactor = 1.5; s.releaseFastFactor = 0.15; break;
        case ReleaseStyle::Count:  break;
    }
}

ZscaParameters modeDefaults (ZscaMode mode) noexcept
{
    ZscaParameters p;
    p.mode = mode;
    p.sidechainHpfHz = 80.0;
    p.lookaheadMs = 1.5;
    auto& g = p.gate;
    auto& e = p.expander;
    auto& l = p.limiter;
    switch (mode)
    {
        case ZscaMode::VocalCleanup:
            g = { true, -52.0, 30.0, 1.0, 50.0, 180.0, 6.0, -120.0, DetectorMode::Hybrid, 0.6, 0.3 };
            e = { true, -45.0, 2.0, 6.0, 3.0, 150.0, 15.0, DetectorMode::Rms, ExpanderCharacter::Moderate, 10.0, 0.5 };
            l = { true, 0.0, -1.0, -1.0, 60.0, 1.5, true, Oversampling::X1, 0.0, 0.5, 1.0 };
            break;
        case ZscaMode::Podcast:
            p.sidechainHpfHz = 100.0;
            g = { true, -50.0, 24.0, 1.5, 80.0, 250.0, 8.0, -120.0, DetectorMode::Hybrid, 0.7, 0.5 };
            e = { true, -45.0, 2.0, 6.0, 3.0, 200.0, 12.0, DetectorMode::Rms, ExpanderCharacter::Adaptive, 10.0, 0.6 };
            l = { true, 0.0, -1.0, -1.0, 80.0, 1.5, true, Oversampling::X1, 0.0, 0.5, 1.0 };
            break;
        case ZscaMode::Broadcast:
            p.sidechainHpfHz = 100.0;
            g = { true, -45.0, 40.0, 0.8, 60.0, 150.0, 6.0, -120.0, DetectorMode::Hybrid, 0.5, 0.2 };
            e = { true, -40.0, 2.5, 8.0, 2.0, 120.0, 20.0, DetectorMode::Rms, ExpanderCharacter::Moderate, 10.0, 0.4 };
            l = { true, 2.0, -3.0, -1.0, 50.0, 1.5, true, Oversampling::X1, 0.0, 0.5, 1.0 };
            break;
        case ZscaMode::Singing:
            g = { true, -55.0, 20.0, 2.0, 120.0, 400.0, 8.0, -120.0, DetectorMode::Hybrid, 0.85, 0.6 };
            e = { true, -50.0, 1.5, 12.0, 5.0, 300.0, 10.0, DetectorMode::Rms, ExpanderCharacter::Gentle, 10.0, 0.7 };
            l = { true, 0.0, -1.0, -1.0, 100.0, 2.0, true, Oversampling::X1, 0.0, 0.6, 1.0 };
            break;
        case ZscaMode::Streaming:
            p.sidechainHpfHz = 100.0;
            g = { true, -48.0, 30.0, 1.0, 100.0, 250.0, 8.0, -120.0, DetectorMode::Hybrid, 0.6, 0.3 };
            e = { true, -45.0, 2.0, 6.0, 3.0, 180.0, 18.0, DetectorMode::Rms, ExpanderCharacter::Adaptive, 12.0, 0.5 };
            l = { true, 3.0, -4.0, -1.0, 80.0, 1.5, true, Oversampling::X1, 0.0, 0.5, 1.0 };
            break;
        case ZscaMode::Instrumental:
            p.sidechainHpfHz = 20.0;
            p.lookaheadMs = 1.0;
            g = { true, -50.0, 40.0, 0.5, 40.0, 120.0, 6.0, -120.0, DetectorMode::Hybrid, 0.4, 0.0 };
            e = { false, -45.0, 2.0, 6.0, 2.0, 100.0, 20.0, DetectorMode::Rms, ExpanderCharacter::Custom, 10.0, 0.3 };
            l = { true, 0.0, -1.0, -1.0, 40.0, 1.5, true, Oversampling::X1, 0.0, 0.6, 1.0 };
            break;
        case ZscaMode::TransientControl:
            p.sidechainHpfHz = 20.0;
            p.lookaheadMs = 1.0;
            g = { true, -40.0, 50.0, 0.2, 20.0, 80.0, 6.0, -120.0, DetectorMode::Peak, 0.3, 0.0 };
            e = { false, -40.0, 3.0, 4.0, 1.0, 80.0, 25.0, DetectorMode::Peak, ExpanderCharacter::Custom, 10.0, 0.2 };
            l = { true, 0.0, -1.0, -1.0, 30.0, 1.0, true, Oversampling::X4, 0.3, 0.9, 1.0 };
            break;
        case ZscaMode::Transparent:
            p.sidechainHpfHz = 60.0;
            g = { true, -60.0, 12.0, 2.0, 100.0, 300.0, 8.0, -120.0, DetectorMode::Hybrid, 0.8, 0.6 };
            e = { true, -55.0, 1.5, 12.0, 5.0, 250.0, 8.0, DetectorMode::Rms, ExpanderCharacter::Gentle, 10.0, 0.6 };
            l = { true, 0.0, -0.5, -0.5, 100.0, 2.0, true, Oversampling::X1, 0.0, 0.4, 1.0 };
            break;
        case ZscaMode::Count:
            break;
    }
    return p;
}

} // namespace zygote::dsp
