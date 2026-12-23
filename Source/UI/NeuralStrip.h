#pragma once

#include "UI/Controls.h"

namespace zygote::ui
{
/** Name, value and a slim horizontal slider bound to a parameter. */
class SlimSlider final : public juce::Component
{
public:
    SlimSlider (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& name, Role role, const juce::String& tooltip);
    void resized() override;
    void refreshAccent() { slider.setColour (juce::Slider::trackColourId, colourOf (role)); }

    juce::Slider slider;

private:
    void showValue();

    Role role;
    juce::RangedAudioParameter* parameter = nullptr;
    juce::Label label, value;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** The neural gate: OFF / LIVE / STUDIO, its latency, what it may take away, and what it does right now (the gains of its 32 bands, voice and
    breath as it hears them). Without an installed model the strip says so and stays inactive. */
class NeuralStrip final : public juce::Component
{
public:
    struct State
    {
        bool installed = false, running = false;
        float voice = 0.0f, breath = 0.0f, rangeDb = 18.0f;
        std::array<float, 32> gainDb {};
    };

    explicit NeuralStrip (juce::AudioProcessorValueTreeState& state);
    ~NeuralStrip() override;

    void setState (const State& s);
    void refreshAccent();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showMode (int mode);

    juce::OwnedArray<juce::TextButton> buttons;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    ChoiceBox look, quality;
    SlimSlider range, sensitivity, underVoice, breaths;
    State now;
    std::array<float, 32> shown {};
    float voiceGlow = 0.0f, breathGlow = 0.0f;
    int mode = 0;
    juce::Rectangle<float> titleArea, bars, lamps;
};

} // namespace zygote::ui
