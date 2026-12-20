#include "UI/Controls.h"

namespace zygote::ui
{
Knob::Knob (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& name,
            Role r, const juce::String& tooltip)
    : role (r)
{
    label.setText (name.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);

    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setColour (juce::Slider::rotarySliderFillColourId, colourOf (role));
    slider.setTooltip (tooltip);
    slider.setTitle (name);
    slider.setDescription (tooltip);
    slider.setWantsKeyboardFocus (true);
    slider.setMouseDragSensitivity (220);
    slider.setVelocityModeParameters (0.8, 1, 0.05, true, juce::ModifierKeys::shiftModifier);
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterId, slider);
    if (auto* p = state.getParameter (parameterId))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (juce::jlimit (14, 20, r.getHeight() / 7)));
    slider.setBounds (r);
}

//==================================================================================================
Toggle::Toggle (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& text,
                const juce::String& tooltip)
{
    button.setButtonText (text);
    button.setTooltip (tooltip);
    button.setTitle (text);
    button.setDescription (tooltip);
    addAndMakeVisible (button);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, parameterId, button);
}

//==================================================================================================
ChoiceBox::ChoiceBox (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& name,
                      const juce::String& tooltip)
{
    label.setText (name.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (parameterId)))
        box.addItemList (choice->choices, 1);
    box.setTooltip (tooltip);
    box.setTitle (name);
    box.setDescription (tooltip);
    addAndMakeVisible (box);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (state, parameterId, box);
}

void ChoiceBox::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (juce::jlimit (14, 20, r.getHeight() / 4)));
    box.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth() - 4, 130), juce::jmin (r.getHeight(), 26)));
}

//==================================================================================================
ModulePanel::ModulePanel (juce::AudioProcessorValueTreeState& state, const char* enableParameterId, const juce::String& t,
                          Role r, const juce::String& tooltip)
    : enable (state, enableParameterId, t.toUpperCase(), tooltip), title (t), role (r)
{
    setTitle (t + " module");
    addAndMakeVisible (enable);
    enable.button.addListener (this);
}

ModulePanel::~ModulePanel()
{
    enable.button.removeListener (this);
}

void ModulePanel::addCell (juce::Component& c)
{
    cells.push_back (&c);
    addAndMakeVisible (c);
    refreshDim();
}

void ModulePanel::refreshDim()
{
    const bool on = enable.button.getToggleState();
    for (auto* c : cells)
        c->setAlpha (on ? 1.0f : 0.45f);
    repaint();
}

void ModulePanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawPanel (g, r, 8.0f);
    const bool on = enable.button.getToggleState();
    auto bar = r.removeFromTop (30.0f).reduced (1.0f, 1.0f);
    g.setColour ((on ? colourOf (role) : colours::textMuted).withAlpha (on ? 0.85f : 0.4f));
    g.fillRoundedRectangle (bar.removeFromLeft (4.0f).withTrimmedTop (6.0f).withTrimmedBottom (6.0f).translated (6.0f, 0.0f), 2.0f);
}

void ModulePanel::resized()
{
    auto r = getLocalBounds().reduced (8, 4);
    auto bar = r.removeFromTop (26);
    enable.setBounds (bar.withTrimmedLeft (12).withWidth (juce::jmin (180, bar.getWidth() - 12)));
    r.removeFromTop (4);
    const int n = (int) cells.size();
    if (n == 0)
        return;
    const int rows = (n + columns - 1) / columns;
    const int cw = r.getWidth() / columns;
    const int rh = r.getHeight() / juce::jmax (1, rows);
    for (int i = 0; i < n; ++i)
        cells[(std::size_t) i]->setBounds (r.getX() + (i % columns) * cw, r.getY() + (i / columns) * rh, cw, rh);
}

//==================================================================================================
ModeSelector::ModeSelector (juce::AudioProcessorValueTreeState& s, const char* parameterId,
                            std::function<void (int)> onLoadRecommended)
    : state (s), loadRecommended (std::move (onLoadRecommended))
{
    parameter = state.getParameter (parameterId);
    jassert (parameter != nullptr);
    setTitle ("Operating mode");

    const auto names = dynamic_cast<juce::AudioParameterChoice*> (parameter)->choices;
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = buttons.add (new juce::TextButton (names[i].toUpperCase()));
        b->setClickingTogglesState (false);
        b->setTooltip ("Click: switch to " + names[i] + " and load its recommended settings.\n"
                       "Ctrl+click: switch the processing strategy only, keeping your settings.");
        b->setTitle (names[i] + " mode");
        b->setWantsKeyboardFocus (true);
        b->onClick = [this, i] {
            const auto mods = juce::ModifierKeys::getCurrentModifiers();
            select (i, ! (mods.isCommandDown() || mods.isCtrlDown()));
        };
        addAndMakeVisible (b);
    }

    attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float v) { refresh (juce::roundToInt (v)); });
    attachment->sendInitialUpdate();
}

void ModeSelector::select (int index, bool load)
{
    attachment->setValueAsCompleteGesture ((float) index);
    if (load && loadRecommended)
        loadRecommended (index);
}

void ModeSelector::refresh (int index)
{
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState (i == index, juce::dontSendNotification);
}

void ModeSelector::resized()
{
    auto r = getLocalBounds();
    const int n = buttons.size();
    const int gap = 6;
    const int w = (r.getWidth() - gap * (n - 1)) / juce::jmax (1, n);
    for (int i = 0; i < n; ++i)
        buttons[i]->setBounds (r.getX() + i * (w + gap), r.getY(), i == n - 1 ? r.getRight() - (r.getX() + i * (w + gap)) : w, r.getHeight());
}

} // namespace zygote::ui
