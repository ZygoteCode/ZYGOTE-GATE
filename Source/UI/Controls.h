#pragma once

#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>

namespace zygote::ui
{
/** Rotary control bound to a parameter: name label, value read-out, tooltip, keyboard focus,
    double-click to reset to the parameter's default. */
class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& name,
          juce::Colour accent, const juce::String& tooltip);

    void resized() override;

    juce::Slider slider;

private:
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** Toggle bound to a boolean parameter. */
class Toggle final : public juce::Component
{
public:
    Toggle (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& text,
            const juce::String& tooltip);
    void resized() override { button.setBounds (getLocalBounds()); }

    juce::ToggleButton button;

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

/** Label + combo box bound to a choice parameter. */
class ChoiceBox final : public juce::Component
{
public:
    ChoiceBox (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& name,
               const juce::String& tooltip);
    void resized() override;

    juce::ComboBox box;

private:
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

/** Titled module panel (GATE / EXPANDER / LIMITER) with its enable switch in the title bar and
    a grid of child controls. Children are dimmed while the module is switched off. */
class ModulePanel final : public juce::Component, private juce::Button::Listener
{
public:
    ModulePanel (juce::AudioProcessorValueTreeState& state, const char* enableParameterId, const juce::String& title,
                 juce::Colour accent, const juce::String& tooltip);
    ~ModulePanel() override;

    /** Adds a child placed in the grid (row-major, `columns` per row). */
    void addCell (juce::Component& c);
    void setColumns (int n) { columns = juce::jmax (1, n); }

    void paint (juce::Graphics&) override;
    void resized() override;

    Toggle enable;

private:
    void buttonClicked (juce::Button*) override { refreshDim(); }
    void buttonStateChanged (juce::Button*) override { refreshDim(); }
    void refreshDim();

    juce::String title;
    juce::Colour accent;
    std::vector<juce::Component*> cells;
    int columns = 4;
};

/** Segmented selector for the operating mode. Click: switch mode and load its recommended
    settings. Ctrl/Cmd-click: switch the DSP strategy only. */
class ModeSelector final : public juce::Component
{
public:
    ModeSelector (juce::AudioProcessorValueTreeState& state, const char* parameterId,
                  std::function<void (int)> onLoadRecommended);
    void resized() override;

private:
    void select (int index, bool loadRecommended);
    void refresh (int index);

    juce::AudioProcessorValueTreeState& state;
    juce::RangedAudioParameter* parameter = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    juce::OwnedArray<juce::TextButton> buttons;
    std::function<void (int)> loadRecommended;
};

} // namespace zygote::ui
