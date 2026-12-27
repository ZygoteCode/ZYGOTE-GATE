#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/ZSCA/ZscaParameters.h"

#include <array>

namespace zygote::params
{
/** Stable parameter identifiers. NEVER rename or reuse an ID: hosts store automation and
    sessions by ID. The integer passed to juce::ParameterID is the parameter's version hint. */
namespace id
{
    // Global
    inline constexpr const char* mode         = "mode";
    inline constexpr const char* inputGain    = "inputGain";
    inline constexpr const char* outputGain   = "outputGain";
    inline constexpr const char* stereoLink   = "stereoLink";
    inline constexpr const char* stereoMode   = "stereoMode";
    inline constexpr const char* deltaListen  = "deltaListen";
    inline constexpr const char* loudnessMatch = "loudnessMatch";
    inline constexpr const char* bypass       = "bypass";
    inline constexpr const char* scSource     = "scSource";
    inline constexpr const char* scHpf        = "scHpf";
    inline constexpr const char* scLpf        = "scLpf";
    inline constexpr const char* scListen     = "scListen";
    inline constexpr const char* scBellFreq   = "scBellFreq";
    inline constexpr const char* scBellGain   = "scBellGain";
    inline constexpr const char* scBellQ      = "scBellQ";
    inline constexpr const char* lookahead    = "lookahead";
    inline constexpr const char* coordination = "coordination";
    inline constexpr const char* floorMode    = "floorMode";
    inline constexpr const char* floorValue   = "floorValue";
    inline constexpr const char* latencyMode  = "latencyMode";
    inline constexpr const char* fixedLatency = "fixedLatency";
    inline constexpr const char* outputSafe   = "outputSafe";
    // Gate
    inline constexpr const char* gateOn         = "gateOn";
    inline constexpr const char* gateThreshold  = "gateThreshold";
    inline constexpr const char* gateRange      = "gateRange";
    inline constexpr const char* gateAttack     = "gateAttack";
    inline constexpr const char* gateHold       = "gateHold";
    inline constexpr const char* gateRelease    = "gateRelease";
    inline constexpr const char* gateHysteresis = "gateHysteresis";
    inline constexpr const char* gateFloor      = "gateFloor";
    inline constexpr const char* gateDetector   = "gateDetector";
    inline constexpr const char* gatePreserve   = "gatePreserve";
    inline constexpr const char* gateBreath     = "gateBreath";
    inline constexpr const char* gateFunction   = "gateFunction";
    inline constexpr const char* gateThreshMode = "gateThreshMode";
    inline constexpr const char* gateOffset     = "gateOffset";
    inline constexpr const char* gateVoice      = "gateVoice";
    // Expander
    inline constexpr const char* expOn              = "expOn";
    inline constexpr const char* expThreshold       = "expThreshold";
    inline constexpr const char* expRatio           = "expRatio";
    inline constexpr const char* expKnee            = "expKnee";
    inline constexpr const char* expAttack          = "expAttack";
    inline constexpr const char* expRelease         = "expRelease";
    inline constexpr const char* expRange           = "expRange";
    inline constexpr const char* expDetector        = "expDetector";
    inline constexpr const char* expCharacter       = "expCharacter";
    inline constexpr const char* expFloorOffset     = "expFloorOffset";
    inline constexpr const char* expAdaptiveRelease = "expAdaptiveRelease";
    inline constexpr const char* expMode            = "expMode";
    // Limiter
    inline constexpr const char* limOn           = "limOn";
    inline constexpr const char* limInput        = "limInput";
    inline constexpr const char* limThreshold    = "limThreshold";
    inline constexpr const char* limCeiling      = "limCeiling";
    inline constexpr const char* limRelease      = "limRelease";
    inline constexpr const char* limLookahead    = "limLookahead";
    inline constexpr const char* limTruePeak     = "limTruePeak";
    inline constexpr const char* limOversampling = "limOversampling";
    inline constexpr const char* limSoftClip     = "limSoftClip";
    inline constexpr const char* limTransient    = "limTransient";
    inline constexpr const char* limLink         = "limLink";
    inline constexpr const char* limTpGuard      = "limTpGuard";
    inline constexpr const char* limReleaseStyle = "limReleaseStyle";
    // Neural gate (v0.4)
    inline constexpr const char* neuralMode    = "neuralMode";
    inline constexpr const char* neuralLook    = "neuralLook";
    inline constexpr const char* neuralQuality = "neuralQuality";
    inline constexpr const char* neuralRange   = "neuralRange";
    inline constexpr const char* neuralSens    = "neuralSens";
    inline constexpr const char* neuralUnder   = "neuralUnder";
    inline constexpr const char* neuralBreath  = "neuralBreath";
} // namespace id

/** Index of every parameter in the reader (same order as kAllIds). */
enum class P : int
{
    mode, inputGain, outputGain, stereoLink, bypass, scSource, scHpf, scLpf, scListen, lookahead, coordination,
    floorMode, floorValue, latencyMode, fixedLatency, outputSafe, scBellFreq, scBellGain, scBellQ, stereoMode, deltaListen, loudnessMatch,
    gateOn, gateThreshold, gateRange, gateAttack, gateHold, gateRelease, gateHysteresis, gateFloor, gateDetector,
    gatePreserve, gateBreath, gateFunction, gateThreshMode, gateOffset, gateVoice,
    expOn, expThreshold, expRatio, expKnee, expAttack, expRelease, expRange, expDetector, expCharacter,
    expFloorOffset, expAdaptiveRelease, expMode,
    limOn, limInput, limThreshold, limCeiling, limRelease, limLookahead, limTruePeak, limOversampling, limSoftClip,
    limTransient, limLink, limTpGuard, limReleaseStyle,
    neuralMode, neuralLook, neuralQuality, neuralRange, neuralSens, neuralUnder, neuralBreath,
    count
};

/** Number of automatable parameters (checked by the tests). */
inline constexpr int kNumParameters = static_cast<int> (P::count);

inline constexpr std::array<const char*, kNumParameters> kAllIds {
    id::mode, id::inputGain, id::outputGain, id::stereoLink, id::bypass, id::scSource, id::scHpf, id::scLpf,
    id::scListen, id::lookahead, id::coordination, id::floorMode, id::floorValue, id::latencyMode, id::fixedLatency,
    id::outputSafe, id::scBellFreq, id::scBellGain, id::scBellQ, id::stereoMode, id::deltaListen, id::loudnessMatch,
    id::gateOn, id::gateThreshold, id::gateRange, id::gateAttack, id::gateHold, id::gateRelease, id::gateHysteresis,
    id::gateFloor, id::gateDetector, id::gatePreserve, id::gateBreath, id::gateFunction, id::gateThreshMode, id::gateOffset,
    id::gateVoice,
    id::expOn, id::expThreshold, id::expRatio, id::expKnee, id::expAttack, id::expRelease, id::expRange,
    id::expDetector, id::expCharacter, id::expFloorOffset, id::expAdaptiveRelease, id::expMode,
    id::limOn, id::limInput, id::limThreshold, id::limCeiling, id::limRelease, id::limLookahead, id::limTruePeak,
    id::limOversampling, id::limSoftClip, id::limTransient, id::limLink, id::limTpGuard, id::limReleaseStyle,
    id::neuralMode, id::neuralLook, id::neuralQuality, id::neuralRange, id::neuralSens, id::neuralUnder, id::neuralBreath
};

/** Version of the saved state layout (stored as an attribute; used to migrate old sessions). */
inline constexpr int kStateVersion = 1;

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** Parameters that describe the session, the workflow or monitoring rather than a sound, and are
    therefore never stored in or recalled from presets: bypass, sidechain source (routing), sidechain
    listen, delta listen, loudness-matched bypass and the latency settings (a preset must not change
    the session's latency). The switch of the neural gate is one of them, its other controls are not;
    presets made for the network are the one exception (kNeuralSwitch). */
inline bool isExcludedFromPresets (const juce::String& parameterId)
{
    return parameterId == id::bypass || parameterId == id::scSource || parameterId == id::scListen
           || parameterId == id::latencyMode || parameterId == id::fixedLatency || parameterId == id::deltaListen
           || parameterId == id::loudnessMatch || parameterId == id::neuralMode || parameterId == id::neuralLook || parameterId == id::neuralQuality;
}

/** The switch of the neural gate: its mode, the latency of either mode, and the latency mode of the
    modules behind it (without the last one no preset could promise a voice without delay). A preset that
    carries the first turns the network on; leaving it for one that does not turns all back (PresetManager). */
inline constexpr std::array<const char*, 4> kNeuralSwitch { id::neuralMode, id::neuralLook, id::neuralQuality, id::latencyMode };

/** Writes the user-parameter values suggested by a mode (dsp::modeDefaults) into the state, as
    host-visible parameter changes. Global gains, bypass, sidechain routing and listen are kept.
    Message thread only. */
void applyModeDefaults (juce::AudioProcessorValueTreeState& state, dsp::ZscaMode mode);

/** Cached raw-value pointers, read once per audio block into DSP parameters (RT-safe). */
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState& state);
    [[nodiscard]] dsp::ZscaParameters read() const noexcept;

private:
    [[nodiscard]] float v (P p) const noexcept { return values[(std::size_t) p]->load (std::memory_order_relaxed); }
    [[nodiscard]] bool on (P p) const noexcept { return v (p) >= 0.5f; }
    template <typename E>
    [[nodiscard]] E choice (P p, E count) const noexcept
    {
        return static_cast<E> (juce::jlimit (0, static_cast<int> (count) - 1, juce::roundToInt (v (p))));
    }

    std::array<std::atomic<float>*, kNumParameters> values {};
};

} // namespace zygote::params
