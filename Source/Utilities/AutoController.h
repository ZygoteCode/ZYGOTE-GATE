#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <map>
#include <set>

namespace zygote
{
class ZygoteGateProcessor;

/** AUTO mode (docs/DSP_MATHEMATICS.md section 11), message thread only, updated at 2 Hz.

    Measures, from the published DSP state: noise floor and its confidence (Dynamic Floor
    Management), program level (median active level), distribution of active input peaks
    (95th percentile), transient density, active time. Recommends:
      gate threshold   T = F + clamp(0.4 (A - F), 8, A - F - 6)
      gate range       clamp(A - F - 10, 12, 40),  hysteresis 6 dB (8 dB if the floor is unsure)
      expander         floor offset clamp(0.3 (A - F), 6, 18), range clamp(0.5 (A - F), 6, 24)
      limiter          input drive clamp(ceiling - 2 - P95, -12, +12), transient awareness from density
    Applied only with confidence >= 0.5 (floor confidence x active time), blended from the mode's
    suggested values by the Auto Amount, with per-parameter hysteresis. A parameter the user moves
    is never touched again until "Apply recommended". The analysis never claims to separate voice
    from noise perfectly: it only places thresholds relative to measured statistics. */
class AutoController
{
public:
    struct Recommendation
    {
        double gateThresholdDb = -50.0, gateRangeDb = 30.0, gateHysteresisDb = 6.0;
        double expFloorOffsetDb = 10.0, expRangeDb = 15.0;
        double limInputDb = 0.0, limTransient = 0.5;
        double confidence = 0.0;
        double floorDb = -120.0, programDb = -120.0, peak95Db = -120.0;
    };

    explicit AutoController (ZygoteGateProcessor& processor);

    void setEnabled (bool shouldBeEnabled);
    [[nodiscard]] bool isEnabled() const;
    void setAmount (float amount01);
    [[nodiscard]] float getAmount() const;

    /** Call periodically (about every 500 ms). */
    void update();
    /** Applies the full recommendation now and clears every manual override. */
    void resetToRecommended();
    /** Forgets the statistics gathered so far (e.g. when the source changes). */
    void restartAnalysis();

    [[nodiscard]] const Recommendation& getLastRecommendation() const noexcept { return last; }
    [[nodiscard]] juce::String getStatusText() const;
    [[nodiscard]] bool isOverridden (const juce::String& parameterId) const { return overridden.count (parameterId) > 0; }

private:
    void gather();
    void computeRecommendation();
    void apply (bool force);
    void writeParameter (const char* id, double target, double hysteresis, bool force);

    ZygoteGateProcessor& processor;
    Recommendation last;
    std::array<int, 121> peakHistogram {}; // active input block peaks, 1 dB bins from -120 to 0 dBFS
    int histogramCount = 0;
    double activeSeconds = 0.0;
    std::map<juce::String, float> lastWritten;
    std::set<juce::String> overridden;
};

} // namespace zygote
