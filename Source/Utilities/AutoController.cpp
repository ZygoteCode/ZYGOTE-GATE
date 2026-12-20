#include "Utilities/AutoController.h"

#include "DSP/ZSCA/ZscaStrategy.h"
#include "Parameters/ParameterLayout.h"
#include "PluginProcessor/PluginProcessor.h"

namespace zygote
{
namespace
{
    const juce::Identifier kAutoEnabled { "autoEnabled" };
    const juce::Identifier kAutoAmount { "autoAmount" };

    double smooth01 (double x, double lo, double hi)
    {
        const double t = juce::jlimit (0.0, 1.0, (x - lo) / (hi - lo));
        return t * t * (3.0 - 2.0 * t);
    }
} // namespace

AutoController::AutoController (ZygoteGateProcessor& p) : processor (p) {}

void AutoController::setEnabled (bool shouldBeEnabled)
{
    processor.getValueTreeState().state.setProperty (kAutoEnabled, shouldBeEnabled, nullptr);
    if (shouldBeEnabled)
        lastWritten.clear(); // current values become the reference for override detection
}

bool AutoController::isEnabled() const
{
    return (bool) processor.getValueTreeState().state.getProperty (kAutoEnabled, false);
}

void AutoController::setAmount (float amount01)
{
    processor.getValueTreeState().state.setProperty (kAutoAmount, juce::jlimit (0.0f, 1.0f, amount01), nullptr);
}

float AutoController::getAmount() const
{
    return (float) (double) processor.getValueTreeState().state.getProperty (kAutoAmount, 1.0);
}

void AutoController::restartAnalysis()
{
    peakHistogram.fill (0);
    histogramCount = 0;
    activeSeconds = 0.0;
    last = {};
}

void AutoController::gather()
{
    auto& m = const_cast<MeterState&> (processor.getMeters());
    const float peak = MeterState::take (m.autoInputPeak);
    const bool active = m.autoActiveSeen.exchange (false, std::memory_order_relaxed);
    if (active && peak > 1.0e-6f)
    {
        activeSeconds += 0.5;
        const int bin = juce::jlimit (0, 120, juce::roundToInt (20.0f * std::log10 (peak)) + 120);
        ++peakHistogram[(std::size_t) bin];
        ++histogramCount;
    }
}

void AutoController::computeRecommendation()
{
    auto& m = processor.getMeters();
    Recommendation r;
    r.floorDb = m.floorDb.load (std::memory_order_relaxed);
    r.programDb = m.programLevelDb.load (std::memory_order_relaxed);
    const double floorConfidence = m.floorConfidence.load (std::memory_order_relaxed);

    // 95th percentile of the active input peaks.
    r.peak95Db = -120.0;
    if (histogramCount > 0)
    {
        int acc = 0;
        for (int b = 0; b <= 120; ++b)
        {
            acc += peakHistogram[(std::size_t) b];
            if (acc >= (int) std::ceil (0.95 * histogramCount))
            {
                r.peak95Db = b - 120.0;
                break;
            }
        }
    }

    const double span = std::max (0.0, r.programDb - r.floorDb);
    r.gateThresholdDb = r.floorDb + juce::jlimit (8.0, std::max (8.0, span - 6.0), 0.4 * span);
    r.gateRangeDb = juce::jlimit (12.0, 40.0, span - 10.0);
    r.gateHysteresisDb = floorConfidence < 0.6 ? 8.0 : 6.0;
    r.expFloorOffsetDb = juce::jlimit (6.0, 18.0, 0.3 * span);
    r.expRangeDb = juce::jlimit (6.0, 24.0, 0.5 * span);

    auto* ceiling = processor.getValueTreeState().getRawParameterValue (params::id::limCeiling);
    const double ceil = ceiling != nullptr ? (double) ceiling->load() : -1.0;
    r.limInputDb = r.peak95Db > -119.0 ? juce::jlimit (-12.0, 12.0, ceil - 2.0 - r.peak95Db) : 0.0;
    const double density = m.onsetRate.load (std::memory_order_relaxed);
    r.limTransient = juce::jlimit (0.3, 0.9, 0.3 + 0.1 * density);

    r.confidence = (span > 10.0 ? 1.0 : 0.0) * floorConfidence * smooth01 (activeSeconds, 2.0, 8.0);
    last = r;
}

void AutoController::update()
{
    gather();
    computeRecommendation();
    if (isEnabled() && last.confidence >= 0.5)
        apply (false);
}

void AutoController::resetToRecommended()
{
    computeRecommendation();
    overridden.clear();
    lastWritten.clear();
    if (last.confidence > 0.0)
        apply (true);
}

void AutoController::apply (bool force)
{
    auto* modeParam = processor.getValueTreeState().getParameter (params::id::mode);
    const auto base = dsp::modeDefaults ((dsp::ZscaMode) juce::roundToInt (modeParam->convertFrom0to1 (modeParam->getValue())));
    const auto& r = last;
    const double a = force ? 1.0 : (double) getAmount();
    auto blend = [a] (double from, double to) { return from + a * (to - from); };

    writeParameter (params::id::gateThreshold, blend (base.gate.thresholdDb, r.gateThresholdDb), 1.5, force);
    writeParameter (params::id::gateRange, blend (base.gate.rangeDb, r.gateRangeDb), 3.0, force);
    writeParameter (params::id::gateHysteresis, blend (base.gate.hysteresisDb, r.gateHysteresisDb), 1.0, force);
    writeParameter (params::id::expFloorOffset, blend (base.expander.floorOffsetDb, r.expFloorOffsetDb), 1.5, force);
    writeParameter (params::id::expRange, blend (base.expander.rangeDb, r.expRangeDb), 2.0, force);
    writeParameter (params::id::limInput, blend (base.limiter.inputDb, r.limInputDb), 1.5, force);
    writeParameter (params::id::limTransient, blend (base.limiter.transient, r.limTransient), 0.1, force);
}

void AutoController::writeParameter (const char* id, double target, double hysteresis, bool force)
{
    auto* p = processor.getValueTreeState().getParameter (id);
    if (p == nullptr)
        return;
    const juce::String key (id);
    const float current = p->convertFrom0to1 (p->getValue());

    if (! force)
    {
        if (overridden.count (key))
            return;
        if (auto it = lastWritten.find (key); it != lastWritten.end() && std::abs (it->second - current) > 1.0e-3f * (1.0f + std::abs (current)))
        {
            overridden.insert (key); // the user moved it: hands off
            return;
        }
        if (std::abs ((double) current - target) < hysteresis)
        {
            lastWritten[key] = current;
            return;
        }
    }
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 ((float) target));
    p->endChangeGesture();
    lastWritten[key] = p->convertFrom0to1 (p->getValue());
}

juce::String AutoController::getStatusText() const
{
    if (! isEnabled())
        return {};
    if (last.confidence < 0.5)
        return "AUTO listening " + juce::String (juce::roundToInt (juce::jmin (1.0, last.confidence * 2.0) * 100.0)) + " %";
    return "AUTO active" + juce::String (overridden.empty() ? "" : " (" + juce::String ((int) overridden.size()) + " manual)");
}

} // namespace zygote
