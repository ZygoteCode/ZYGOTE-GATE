#include "Parameters/ParameterLayout.h"

#include "DSP/ZSCA/ZscaStrategy.h"

namespace zygote::params
{
namespace
{
    using juce::AudioParameterFloatAttributes;
    using juce::NormalisableRange;
    using juce::ParameterID;
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

    juce::String formatDb (float v, int) { return juce::String (v, 1) + " dB"; }
    juce::String formatDbfs (float v, int) { return juce::String (v, 1) + " dBFS"; }
    juce::String formatPercent (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; }
    juce::String formatMs (float v, int)
    {
        if (v >= 1000.0f)
            return juce::String (v / 1000.0f, 2) + " s";
        return v < 10.0f ? juce::String (v, 2) + " ms" : juce::String (v, 1) + " ms";
    }
    juce::String formatRatio (float v, int) { return juce::String (v, v < 10.0f ? 2 : 1) + ":1"; }
    juce::String formatRatioPlain (float v, int) { return juce::String (v, 2); }
    juce::String formatHz (float v, int)
    {
        return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
    }
    juce::String formatHpf (float v, int i) { return v <= 20.5f ? juce::String ("Off") : formatHz (v, i); }
    juce::String formatLpf (float v, int i) { return v >= 19999.0f ? juce::String ("Off") : formatHz (v, i); }
    juce::String formatGateFloor (float v, int i) { return v <= -119.9f ? juce::String ("Off") : formatDbfs (v, i); }
    juce::String formatRange (float v, int i) { return v >= 89.95f ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x9e")) : formatDb (v, i); }

    NormalisableRange<float> skewed (float lo, float hi, float centre, float step = 0.0f)
    {
        NormalisableRange<float> r (lo, hi, step);
        r.setSkewForCentre (centre);
        return r;
    }

    void addFloat (Layout& layout, const char* pid, const char* name, NormalisableRange<float> range, float defaultValue,
                   juce::String (*fmt) (float, int), const char* label)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            ParameterID { pid, 1 }, name, range, defaultValue,
            AudioParameterFloatAttributes().withLabel (label).withStringFromValueFunction (fmt)));
    }

    void addBool (Layout& layout, const char* pid, const char* name, bool defaultValue)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (ParameterID { pid, 1 }, name, defaultValue));
    }

    template <typename E>
    void addChoice (Layout& layout, const char* pid, const char* name, E count, const char* (*nameOf) (E), E defaultValue)
    {
        juce::StringArray names;
        for (int i = 0; i < static_cast<int> (count); ++i)
            names.add (nameOf (static_cast<E> (i)));
        layout.add (std::make_unique<juce::AudioParameterChoice> (ParameterID { pid, 1 }, name, names, static_cast<int> (defaultValue)));
    }
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    Layout layout;
    // Defaults = the suggested settings of the default mode, so the initial state is consistent with
    // the mode shown in the user interface.
    const auto d = dsp::modeDefaults (dsp::ZscaMode::VocalCleanup);
    using namespace dsp;

    // Global (the order here is the host's parameter order)
    addChoice (layout, id::mode, "Mode", ZscaMode::Count, modeName, d.mode);
    addFloat (layout, id::inputGain, "Input Gain", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), (float) d.inputGainDb, formatDb, "dB");
    addFloat (layout, id::outputGain, "Output Gain", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), (float) d.outputGainDb, formatDb, "dB");
    addFloat (layout, id::stereoLink, "Stereo Link", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) d.stereoLink, formatPercent, "");
    addBool (layout, id::bypass, "Bypass", d.bypass);
    addChoice (layout, id::scSource, "Sidechain Source", SidechainSource::Count, sidechainSourceName, d.sidechain);
    addFloat (layout, id::scHpf, "Sidechain HPF", skewed (20.0f, 2000.0f, 150.0f, 1.0f), (float) d.sidechainHpfHz, formatHpf, "Hz");
    addFloat (layout, id::scLpf, "Sidechain LPF", skewed (100.0f, 20000.0f, 3000.0f, 1.0f), (float) d.sidechainLpfHz, formatLpf, "Hz");
    addBool (layout, id::scListen, "Sidechain Listen", d.sidechainListen);
    addFloat (layout, id::lookahead, "Lookahead", NormalisableRange<float> (0.0f, 10.0f, 0.01f), (float) d.lookaheadMs, formatMs, "ms");
    addChoice (layout, id::coordination, "Gain Coordination", Coordination::Count, coordinationName, d.coordination);
    addChoice (layout, id::floorMode, "Floor Mode", FloorMode::Count, floorModeName, d.floorMode);
    addFloat (layout, id::floorValue, "Manual Floor", NormalisableRange<float> (-110.0f, -20.0f, 0.1f), (float) d.floorValueDb, formatDbfs, "dBFS");
    addChoice (layout, id::latencyMode, "Latency Mode", LatencyMode::Count, latencyModeName, d.latencyMode);
    addBool (layout, id::fixedLatency, "Fixed Latency", d.fixedLatency);
    addBool (layout, id::outputSafe, "Ceiling-Safe Output", d.outputSafe);
    addFloat (layout, id::scBellFreq, "Key EQ Frequency", skewed (40.0f, 16000.0f, 1500.0f, 1.0f), (float) d.sidechainBellHz, formatHz, "Hz");
    addFloat (layout, id::scBellGain, "Key EQ Gain", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), (float) d.sidechainBellDb, formatDb, "dB");
    addFloat (layout, id::scBellQ, "Key EQ Q", skewed (0.3f, 10.0f, 1.5f, 0.01f), (float) d.sidechainBellQ, formatRatioPlain, "");
    addChoice (layout, id::stereoMode, "Stereo Mode", StereoMode::Count, stereoModeName, d.stereoMode);
    addChoice (layout, id::deltaListen, "Delta Listen", DeltaListen::Count, deltaListenName, d.deltaListen);
    addBool (layout, id::loudnessMatch, "Loudness-Matched Bypass", d.loudnessMatch);

    // Gate
    const auto& g = d.gate;
    addBool (layout, id::gateOn, "Gate On", g.enabled);
    addFloat (layout, id::gateThreshold, "Gate Threshold", NormalisableRange<float> (-90.0f, 0.0f, 0.1f), (float) g.thresholdDb, formatDbfs, "dBFS");
    addFloat (layout, id::gateRange, "Gate Range", NormalisableRange<float> (0.0f, 90.0f, 0.1f), (float) g.rangeDb, formatRange, "dB");
    addFloat (layout, id::gateAttack, "Gate Attack", skewed (0.05f, 50.0f, 2.0f, 0.01f), (float) g.attackMs, formatMs, "ms");
    addFloat (layout, id::gateHold, "Gate Hold", skewed (0.0f, 1000.0f, 100.0f, 0.1f), (float) g.holdMs, formatMs, "ms");
    addFloat (layout, id::gateRelease, "Gate Release", skewed (5.0f, 4000.0f, 300.0f, 0.1f), (float) g.releaseMs, formatMs, "ms");
    addFloat (layout, id::gateHysteresis, "Gate Hysteresis", NormalisableRange<float> (0.0f, 24.0f, 0.1f), (float) g.hysteresisDb, formatDb, "dB");
    addFloat (layout, id::gateFloor, "Gate Floor", NormalisableRange<float> (-120.0f, -30.0f, 0.1f), (float) g.floorDb, formatGateFloor, "dBFS");
    addChoice (layout, id::gateDetector, "Gate Detector", DetectorMode::Count, detectorName, g.detector);
    addFloat (layout, id::gatePreserve, "Tail Preservation", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) g.preservation, formatPercent, "");
    addFloat (layout, id::gateBreath, "Breath Preservation", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) g.breath, formatPercent, "");
    addChoice (layout, id::gateFunction, "Gate Function", GateFunction::Count, gateFunctionName, g.function);
    addChoice (layout, id::gateThreshMode, "Gate Threshold Mode", ThresholdMode::Count, thresholdModeName, g.thresholdMode);
    addFloat (layout, id::gateOffset, "Gate Floor Offset", NormalisableRange<float> (6.0f, 40.0f, 0.1f), (float) g.floorOffsetDb, formatDb, "dB");
    addFloat (layout, id::gateVoice, "Voice Focus", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) g.voiceFocus, formatPercent, "");

    // Expander
    const auto& e = d.expander;
    addBool (layout, id::expOn, "Expander On", e.enabled);
    addFloat (layout, id::expThreshold, "Expander Threshold", NormalisableRange<float> (-90.0f, 0.0f, 0.1f), (float) e.thresholdDb, formatDbfs, "dBFS");
    addFloat (layout, id::expRatio, "Expander Ratio", skewed (1.0f, 10.0f, 2.5f, 0.01f), (float) e.ratio, formatRatio, "");
    addFloat (layout, id::expKnee, "Expander Knee", NormalisableRange<float> (0.0f, 24.0f, 0.1f), (float) e.kneeDb, formatDb, "dB");
    addFloat (layout, id::expAttack, "Expander Attack", skewed (0.1f, 100.0f, 5.0f, 0.01f), (float) e.attackMs, formatMs, "ms");
    addFloat (layout, id::expRelease, "Expander Release", skewed (5.0f, 4000.0f, 300.0f, 0.1f), (float) e.releaseMs, formatMs, "ms");
    addFloat (layout, id::expRange, "Expander Range", NormalisableRange<float> (0.0f, 60.0f, 0.1f), (float) e.rangeDb, formatDb, "dB");
    addChoice (layout, id::expDetector, "Expander Detector", DetectorMode::Count, detectorName, e.detector);
    addChoice (layout, id::expCharacter, "Expander Character", ExpanderCharacter::Count, expanderCharacterName, e.character);
    addFloat (layout, id::expFloorOffset, "Floor Offset", NormalisableRange<float> (3.0f, 30.0f, 0.1f), (float) e.floorOffsetDb, formatDb, "dB");
    addFloat (layout, id::expAdaptiveRelease, "Adaptive Release", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) e.adaptiveRelease, formatPercent, "");
    addChoice (layout, id::expMode, "Expander Mode", ExpanderMode::Count, expanderModeName, e.direction);

    // Limiter
    const auto& l = d.limiter;
    addBool (layout, id::limOn, "Limiter On", l.enabled);
    addFloat (layout, id::limInput, "Limiter Input", NormalisableRange<float> (-12.0f, 24.0f, 0.01f), (float) l.inputDb, formatDb, "dB");
    addFloat (layout, id::limThreshold, "Limiter Threshold", NormalisableRange<float> (-36.0f, 0.0f, 0.01f), (float) l.thresholdDb, formatDbfs, "dBFS");
    addFloat (layout, id::limCeiling, "Limiter Ceiling", NormalisableRange<float> (-24.0f, 0.0f, 0.01f), (float) l.ceilingDb, formatDbfs, "dBFS");
    addFloat (layout, id::limRelease, "Limiter Release", skewed (1.0f, 1000.0f, 60.0f, 0.1f), (float) l.releaseMs, formatMs, "ms");
    addFloat (layout, id::limLookahead, "Limiter Lookahead", skewed (0.1f, 10.0f, 2.0f, 0.01f), (float) l.lookaheadMs, formatMs, "ms");
    addBool (layout, id::limTruePeak, "True Peak", l.truePeak);
    addChoice (layout, id::limOversampling, "Oversampling", Oversampling::Count, oversamplingName, l.oversampling);
    addFloat (layout, id::limSoftClip, "Soft Clip", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) l.softClip, formatPercent, "");
    addFloat (layout, id::limTransient, "Transient Awareness", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) l.transient, formatPercent, "");
    addFloat (layout, id::limLink, "Limiter Link", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) l.link, formatPercent, "");
    addBool (layout, id::limTpGuard, "True-Peak Band Guard", l.tpGuard);
    addChoice (layout, id::limReleaseStyle, "Release Style", ReleaseStyle::Count, releaseStyleName, l.releaseStyle);

    // Neural gate: off by default, so that sessions and presets of earlier versions sound as they did
    const auto& n = d.neural;
    addChoice (layout, id::neuralMode, "Neural Gate", NeuralMode::Count, neuralModeName, n.mode);
    layout.add (std::make_unique<juce::AudioParameterChoice> (ParameterID { id::neuralLook, 1 }, "Neural Look-ahead", juce::StringArray { "0 ms", "1.3 ms", "2.7 ms", "5.3 ms", "10.7 ms" }, n.lookahead));
    layout.add (std::make_unique<juce::AudioParameterChoice> (ParameterID { id::neuralQuality, 1 }, "Neural Studio Latency", juce::StringArray { "43 ms", "85 ms" }, n.quality));
    addFloat (layout, id::neuralRange, "Neural Range", NormalisableRange<float> (0.0f, 60.0f, 0.1f), (float) n.rangeDb, formatDb, "dB");
    addFloat (layout, id::neuralSens, "Neural Sensitivity", NormalisableRange<float> (-12.0f, 12.0f, 0.1f), (float) n.sensitivityDb, formatDb, "dB");
    addFloat (layout, id::neuralUnder, "Neural Under Voice", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) n.underVoice, formatPercent, "");
    addFloat (layout, id::neuralBreath, "Neural Breaths", NormalisableRange<float> (0.0f, 1.0f, 0.001f), (float) n.breath, formatPercent, "");
    return layout;
}

//==================================================================================================
void applyModeDefaults (juce::AudioProcessorValueTreeState& state, dsp::ZscaMode mode)
{
    const auto d = dsp::modeDefaults (mode);
    auto set = [&state] (const char* pid, double value) {
        if (auto* p = state.getParameter (pid))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 ((float) value));
            p->endChangeGesture();
        }
    };
    auto setBool = [&set] (const char* pid, bool v) { set (pid, v ? 1.0 : 0.0); };
    auto setChoice = [&set] (const char* pid, int index) { set (pid, (double) index); };

    set (id::scHpf, d.sidechainHpfHz);
    set (id::scLpf, d.sidechainLpfHz);
    set (id::scBellFreq, d.sidechainBellHz);
    set (id::scBellGain, d.sidechainBellDb);
    set (id::scBellQ, d.sidechainBellQ);
    set (id::lookahead, d.lookaheadMs);
    set (id::stereoLink, d.stereoLink);
    setChoice (id::coordination, (int) d.coordination);

    const auto& g = d.gate;
    setBool (id::gateOn, g.enabled);
    set (id::gateThreshold, g.thresholdDb);
    set (id::gateRange, g.rangeDb);
    set (id::gateAttack, g.attackMs);
    set (id::gateHold, g.holdMs);
    set (id::gateRelease, g.releaseMs);
    set (id::gateHysteresis, g.hysteresisDb);
    set (id::gateFloor, g.floorDb);
    setChoice (id::gateDetector, (int) g.detector);
    set (id::gatePreserve, g.preservation);
    set (id::gateBreath, g.breath);
    setChoice (id::gateFunction, (int) g.function);
    setChoice (id::gateThreshMode, (int) g.thresholdMode);
    set (id::gateOffset, g.floorOffsetDb);
    set (id::gateVoice, g.voiceFocus);

    const auto& e = d.expander;
    setBool (id::expOn, e.enabled);
    set (id::expThreshold, e.thresholdDb);
    set (id::expRatio, e.ratio);
    set (id::expKnee, e.kneeDb);
    set (id::expAttack, e.attackMs);
    set (id::expRelease, e.releaseMs);
    set (id::expRange, e.rangeDb);
    setChoice (id::expDetector, (int) e.detector);
    setChoice (id::expCharacter, (int) e.character);
    set (id::expFloorOffset, e.floorOffsetDb);
    set (id::expAdaptiveRelease, e.adaptiveRelease);
    setChoice (id::expMode, (int) e.direction);

    const auto& l = d.limiter;
    setBool (id::limOn, l.enabled);
    set (id::limInput, l.inputDb);
    set (id::limThreshold, l.thresholdDb);
    set (id::limCeiling, l.ceilingDb);
    set (id::limRelease, l.releaseMs);
    set (id::limLookahead, l.lookaheadMs);
    setBool (id::limTruePeak, l.truePeak);
    setChoice (id::limOversampling, (int) l.oversampling);
    set (id::limSoftClip, l.softClip);
    set (id::limTransient, l.transient);
    set (id::limLink, l.link);
    setBool (id::limTpGuard, l.tpGuard);
    setChoice (id::limReleaseStyle, (int) l.releaseStyle);
}

//==================================================================================================
ParameterReader::ParameterReader (juce::AudioProcessorValueTreeState& s)
{
    for (int i = 0; i < kNumParameters; ++i)
    {
        values[(std::size_t) i] = s.getRawParameterValue (kAllIds[(std::size_t) i]);
        jassert (values[(std::size_t) i] != nullptr);
    }
}

dsp::ZscaParameters ParameterReader::read() const noexcept
{
    using namespace dsp;
    ZscaParameters p;
    p.mode            = choice (P::mode, ZscaMode::Count);
    p.inputGainDb     = v (P::inputGain);
    p.outputGainDb    = v (P::outputGain);
    p.stereoLink      = v (P::stereoLink);
    p.bypass          = on (P::bypass);
    p.sidechain       = choice (P::scSource, SidechainSource::Count);
    p.sidechainHpfHz  = v (P::scHpf);
    p.sidechainLpfHz  = v (P::scLpf);
    p.sidechainListen = on (P::scListen);
    p.lookaheadMs     = v (P::lookahead);
    p.coordination    = choice (P::coordination, Coordination::Count);
    p.floorMode       = choice (P::floorMode, FloorMode::Count);
    p.floorValueDb    = v (P::floorValue);
    p.latencyMode     = choice (P::latencyMode, LatencyMode::Count);
    p.fixedLatency    = on (P::fixedLatency);
    p.outputSafe      = on (P::outputSafe);
    p.sidechainBellHz = v (P::scBellFreq);
    p.sidechainBellDb = v (P::scBellGain);
    p.sidechainBellQ  = v (P::scBellQ);
    p.stereoMode      = choice (P::stereoMode, StereoMode::Count);
    p.deltaListen     = choice (P::deltaListen, DeltaListen::Count);
    p.loudnessMatch   = on (P::loudnessMatch);

    auto& g = p.gate;
    g.enabled      = on (P::gateOn);
    g.thresholdDb  = v (P::gateThreshold);
    g.rangeDb      = v (P::gateRange);
    g.attackMs     = v (P::gateAttack);
    g.holdMs       = v (P::gateHold);
    g.releaseMs    = v (P::gateRelease);
    g.hysteresisDb = v (P::gateHysteresis);
    g.floorDb      = v (P::gateFloor);
    g.detector     = choice (P::gateDetector, DetectorMode::Count);
    g.preservation = v (P::gatePreserve);
    g.breath       = v (P::gateBreath);
    g.function     = choice (P::gateFunction, GateFunction::Count);
    g.thresholdMode = choice (P::gateThreshMode, ThresholdMode::Count);
    g.floorOffsetDb = v (P::gateOffset);
    g.voiceFocus    = v (P::gateVoice);

    auto& e = p.expander;
    e.enabled         = on (P::expOn);
    e.thresholdDb     = v (P::expThreshold);
    e.ratio           = v (P::expRatio);
    e.kneeDb          = v (P::expKnee);
    e.attackMs        = v (P::expAttack);
    e.releaseMs       = v (P::expRelease);
    e.rangeDb         = v (P::expRange);
    e.detector        = choice (P::expDetector, DetectorMode::Count);
    e.character       = choice (P::expCharacter, ExpanderCharacter::Count);
    e.floorOffsetDb   = v (P::expFloorOffset);
    e.adaptiveRelease = v (P::expAdaptiveRelease);
    e.direction       = choice (P::expMode, ExpanderMode::Count);

    auto& l = p.limiter;
    l.enabled      = on (P::limOn);
    l.inputDb      = v (P::limInput);
    l.thresholdDb  = v (P::limThreshold);
    l.ceilingDb    = v (P::limCeiling);
    l.releaseMs    = v (P::limRelease);
    l.lookaheadMs  = v (P::limLookahead);
    l.truePeak     = on (P::limTruePeak);
    l.oversampling = choice (P::limOversampling, Oversampling::Count);
    l.softClip     = v (P::limSoftClip);
    l.transient    = v (P::limTransient);
    l.link         = v (P::limLink);
    l.tpGuard      = on (P::limTpGuard);
    l.releaseStyle = choice (P::limReleaseStyle, ReleaseStyle::Count);

    auto& n = p.neural;
    n.mode          = choice (P::neuralMode, NeuralMode::Count);
    n.lookahead     = juce::roundToInt (v (P::neuralLook));
    n.quality       = juce::roundToInt (v (P::neuralQuality));
    n.rangeDb       = v (P::neuralRange);
    n.sensitivityDb = v (P::neuralSens);
    n.underVoice    = v (P::neuralUnder);
    n.breath        = v (P::neuralBreath);
    return p;
}

} // namespace zygote::params
