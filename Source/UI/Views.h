#pragma once

#include "UI/Theme.h"

#include "DSP/ZSCA/ZscaParameters.h"

#include <functional>

namespace zygote::ui
{
/** Loudness meter (ITU-R BS.1770 / EBU R128): short-term bar (3 s), momentary marker (400 ms),
    integrated read-out (gated), and the delivery target (-23 / -16 / -14 LUFS) as a dashed line,
    with the deviation of the integrated loudness from it. */
class LoudnessView final : public juce::Component
{
public:
    LoudnessView();

    void setValues (float momentary, float shortTerm, float integrated);
    void setTarget (float lufs) { target = lufs; repaint(); }
    void paint (juce::Graphics&) override;

private:
    float momentary = -200.0f, shortTerm = -200.0f, integrated = -200.0f, target = -16.0f;
    float shortDisplay = -60.0f;
};

/** Static transfer curves (input level -> output level) of the gate (with the hysteresis loop and
    the duck variant), the expander (downward or upward, live adaptive threshold) and the limiter
    (drive, soft knee, ceiling), each with a dot at the current detector level. */
class TransferCurves final : public juce::Component
{
public:
    struct Settings
    {
        bool gateOn = true, expanderOn = false, limiterOn = true, duck = false;
        float gateOpenDb = -50.0f, gateCloseDb = -56.0f, gateRangeDb = 40.0f;
        float expThresholdDb = -45.0f, expRatio = 2.0f, expKneeDb = 6.0f, expRangeDb = 20.0f;
        dsp::ExpanderCharacter expCharacter = dsp::ExpanderCharacter::Custom;
        bool expUpward = false;
        float expFloorOffsetDb = 10.0f, floorDb = -80.0f, programDb = -30.0f;
        float limInputDb = 0.0f, limThresholdDb = -1.0f, limCeilingDb = -1.0f;
        // live levels (dBFS) for the dots
        float gateLevelDb = -120.0f, expanderLevelDb = -120.0f, limiterInDb = -120.0f;
    };

    TransferCurves();
    void setSettings (const Settings& s) { settings = s; }
    void paint (juce::Graphics&) override;

private:
    void drawPane (juce::Graphics&, juce::Rectangle<float> r, const juce::String& title, juce::Colour c, bool on,
                   float minDb, float maxDb, float minOut, float maxOut, const std::function<float (float)>& curve,
                   const std::function<float (float)>* second, float dotX);

    Settings settings;
};

} // namespace zygote::ui
