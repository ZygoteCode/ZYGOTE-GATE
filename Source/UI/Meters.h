#pragma once

#include "UI/Theme.h"

#include <array>

namespace zygote::ui
{
/** Vertical level meter (one or two channels, dBFS, peak with hold) or gain-reduction meter
    (bar growing downwards). Ballistics: instantaneous rise, 24 dB/s fall, 1.5 s peak hold. */
class LevelMeter final : public juce::Component
{
public:
    enum class Kind
    {
        Level,
        GainReduction
    };

    LevelMeter (const juce::String& title, Kind kind);

    /** Level: linear peaks per channel. Gain reduction: dB (>= 0) in left, right ignored. */
    void push (float left, float right, int numChannels, float dtSeconds);
    /** Optional numeric read-out under the title (e.g. true peak). */
    void setReadout (const juce::String& text) { readout = text; }
    void paint (juce::Graphics&) override;

private:
    float dbToY (float db, juce::Rectangle<float> r) const;

    juce::String title, readout;
    Kind kind;
    int channels = 2;
    std::array<float, 2> display { -120.0f, -120.0f }, hold { -120.0f, -120.0f }, holdTimer { 0.0f, 0.0f };
};

/** Scrolling history: input level (area), output level (line), the gate thresholds, the expander
    threshold and the noise-floor estimate (lines), and the applied gain reduction split by module
    (downward gain coloured by the module that sets it, limiter stacked below). */
class DynamicsView final : public juce::Component
{
public:
    struct Frame
    {
        float inDb = -120.0f, outDb = -120.0f;
        float gateGr = 0.0f, expanderGr = 0.0f, downwardGr = 0.0f, limiterGr = 0.0f;
        float floorDb = -120.0f;
        int gateState = 0;
    };

    struct Lines
    {
        float gateOpenDb = -50.0f, gateCloseDb = -56.0f, expanderDb = -45.0f, ceilingDb = -1.0f;
        bool gateOn = true, expanderOn = false, limiterOn = true;
    };

    DynamicsView();
    void push (const Frame& f);
    void setLines (const Lines& l) { lines = l; }
    void paint (juce::Graphics&) override;

private:
    static constexpr int kCapacity = 2048;
    std::array<Frame, kCapacity> ring {};
    int writePos = 0, count = 0;
    Lines lines;
};

/** Row of status indicators: gate state (with hold progress), expansion, limiting, floor estimate
    and confidence, output true peak, AUTO status. */
class EngineStatus final : public juce::Component
{
public:
    struct State
    {
        int gateState = 0;          // GateEngine::State
        float holdProgress = 0.0f;
        bool gateOn = true, expanderOn = false, limiterOn = true;
        float expanderGr = 0.0f, limiterGr = 0.0f, tail = 0.0f;
        float floorDb = -120.0f, floorConfidence = 0.0f, truePeakDb = -120.0f;
        juce::String autoText;
    };

    EngineStatus();
    void setState (const State& s);
    void paint (juce::Graphics&) override;

private:
    State state;
    std::array<float, 3> glow {};
};

/** Advanced engineering view: live measurement values of the ZSCA engines. */
class MeasurementPanel final : public juce::Component
{
public:
    struct Values
    {
        float floorDb = -120.0f, floorConfidence = 0.0f, programDb = -120.0f, tail = 0.0f, transientness = 0.0f;
        int gateState = 0, latencySamples = 0;
        double sampleRate = 48000.0;
        float inputRmsDb = -120.0f, outputRmsDb = -120.0f, outputPeakDb = -120.0f, outputTruePeakDb = -120.0f;
        float gateGr = 0.0f, expanderGr = 0.0f, limiterGr = 0.0f;
        long safetyClamps = 0, ceilingOvers = 0;
        float gateOpenDb = -120.0f, expanderLevelDb = -120.0f;
    };

    MeasurementPanel();
    void setValues (const Values& v);
    void paint (juce::Graphics&) override;

private:
    Values values;
    float holdTruePeak = -120.0f;
};

const char* gateStateName (int state) noexcept;

} // namespace zygote::ui
