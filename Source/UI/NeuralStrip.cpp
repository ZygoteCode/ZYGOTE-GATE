#include "UI/NeuralStrip.h"

#include "Parameters/ParameterLayout.h"

namespace zygote::ui
{
namespace pid = params::id;

SlimSlider::SlimSlider (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& name, Role r, const juce::String& tooltip)
    : role (r), parameter (state.getParameter (parameterId))
{
    for (auto* l : { &label, &value })
    {
        l->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (l);
    }
    label.setText (name.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centredLeft);
    value.setJustificationType (juce::Justification::centredRight);
    value.setColour (juce::Label::textColourId, colours::textPrimary);
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    slider.getProperties().set ("slim", true); // the look and feel draws it without the end marks of the A/B morph
    slider.setTooltip (tooltip);
    slider.setTitle (name);
    slider.setDescription (tooltip);
    slider.setWantsKeyboardFocus (true);
    slider.setVelocityModeParameters (0.8, 1, 0.05, true, juce::ModifierKeys::shiftModifier);
    slider.onValueChange = [this] { showValue(); };
    addAndMakeVisible (slider);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterId, slider);
    if (parameter != nullptr)
        slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
    refreshAccent();
    showValue();
}

void SlimSlider::showValue()
{
    if (parameter != nullptr)
        value.setText (parameter->getText (parameter->convertTo0to1 ((float) slider.getValue()), 16), juce::dontSendNotification);
}

void SlimSlider::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (r.getHeight() / 2);
    value.setBounds (top.removeFromRight (juce::roundToInt ((float) top.getWidth() * 0.42f)));
    label.setBounds (top);
    slider.setBounds (r);
}

//==================================================================================================
NeuralStrip::NeuralStrip (juce::AudioProcessorValueTreeState& state)
    : look (state, pid::neuralLook, "Look-ahead", "LIVE: how far the gates hear ahead. 0 ms adds no latency at all; 1.3 ms already keep the voice much cleaner; 5 or 11 ms let the network reject clicks and open before the first consonant."),
      quality (state, pid::neuralQuality, "Latency", "STUDIO: total latency. 43 ms, or 85 ms for a network that hears more of what follows."),
      range (state, pid::neuralRange, "Range", Role::Neural, "How much a closed gate attenuates. Most listeners prefer 8 to 18 dB: a steady, quiet floor sounds more natural than silence."),
      sensitivity (state, pid::neuralSens, "Sensitivity", Role::Neural, "Moves the threshold of all 32 gates: to the right they open more easily (faint words are safer), to the left they are stricter."),
      underVoice (state, pid::neuralUnder, "Under voice", Role::Neural, "100 %: noise is reduced also while somebody speaks. 0 %: only in the pauses; the voice then passes untouched."),
      breaths (state, pid::neuralBreath, "Breaths", Role::Neural, "100 %: breaths belong to the voice and stay. 0 %: they are attenuated by the range.")
{
    setTitle ("Neural gate");
    auto* parameter = state.getParameter (pid::neuralMode);
    const auto names = dynamic_cast<juce::AudioParameterChoice*> (parameter)->choices;
    const char* tips[] = { "The network does not run: every sample passes untouched and it costs nothing.",
                           "LIVE: the network sets the thresholds of 32 gates, with 0 to 10.7 ms of latency. For recording, monitoring and streaming.",
                           "STUDIO: a gate for every spectral line. For mixing and restoration (43 or 85 ms, compensated by the host)." };
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = buttons.add (new juce::TextButton (names[i].toUpperCase()));
        b->setTooltip (tips[juce::jmin (i, 2)]);
        b->setTitle ("Neural gate " + names[i]);
        b->setWantsKeyboardFocus (true);
        b->onClick = [this, i] { attachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (b);
    }
    for (auto* child : std::initializer_list<juce::Component*> { &look, &quality, &range, &sensitivity, &underVoice, &breaths })
        addAndMakeVisible (child);
    attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float v) { showMode (juce::roundToInt (v)); });
    attachment->sendInitialUpdate();
    refreshAccent();
}

NeuralStrip::~NeuralStrip() = default;

void NeuralStrip::refreshAccent()
{
    for (auto* b : buttons)
        b->setColour (juce::TextButton::buttonOnColourId, b == buttons.getFirst() ? colours::metalDark : colours::neural);
    for (auto* s : { &range, &sensitivity, &underVoice, &breaths })
        s->refreshAccent();
    repaint();
}

void NeuralStrip::showMode (int m)
{
    mode = m;
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState (i == m, juce::dontSendNotification);
    quality.setVisible (m == 2);
    look.setVisible (m != 2);
    const bool on = m > 0 && now.installed;
    look.setEnabled (m == 1 && now.installed);
    quality.setEnabled (on);
    for (auto* s : { &range, &sensitivity, &underVoice, &breaths })
    {
        s->setEnabled (on);
        s->setAlpha (on ? 1.0f : 0.45f);
    }
    look.setAlpha (on ? 1.0f : 0.45f);
    repaint();
}

void NeuralStrip::setState (const State& s)
{
    const bool changed = s.installed != now.installed;
    const bool moving = s.running || now.running || voiceGlow > 0.01f || breathGlow > 0.01f;
    now = s;
    if (changed)
    {
        for (int i = 1; i < buttons.size(); ++i)
            buttons[i]->setEnabled (s.installed);
        showMode (mode);
    }
    if (! moving)
        return;
    voiceGlow += 0.35f * ((s.running ? s.voice : 0.0f) - voiceGlow);
    breathGlow += 0.35f * ((s.running ? s.breath : 0.0f) - breathGlow);
    for (std::size_t i = 0; i < shown.size(); ++i)
        shown[i] += 0.5f * ((s.running ? s.gainDb[i] : 0.0f) - shown[i]);
    repaint (bars.getUnion (lamps).toNearestInt().expanded (4));
}

void NeuralStrip::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat(), 8.0f);
    const bool on = mode > 0 && now.installed;
    auto t = titleArea;
    g.setColour ((on ? colours::neural : colours::textMuted).withAlpha (on ? 0.85f : 0.4f));
    g.fillRoundedRectangle (t.removeFromLeft (4.0f).reduced (0.0f, t.getHeight() * 0.18f), 2.0f);
    t.removeFromLeft (10.0f);
    g.setColour (on ? colours::textPrimary : colours::textSecondary);
    g.setFont (font (juce::jlimit (11.0f, 17.0f, t.getHeight() * 0.30f), true));
    g.drawText ("NEURAL GATE", t.removeFromTop (t.getHeight() * 0.55f), juce::Justification::bottomLeft);
    g.setColour (colours::textMuted);
    g.setFont (font (juce::jlimit (9.0f, 13.0f, titleArea.getHeight() * 0.21f)));
    g.drawText (now.installed ? "optional" : "no model installed", t, juce::Justification::topLeft);

    // the gates: from the top (open) down to the range
    const float depth = juce::jmax (6.0f, now.rangeDb), step = bars.getWidth() / (float) shown.size();
    g.setColour (colours::background.withAlpha (0.55f));
    g.fillRoundedRectangle (bars.expanded (3.0f, 2.0f), 4.0f);
    for (std::size_t i = 0; i < shown.size(); ++i)
    {
        const float closed = juce::jlimit (0.0f, 1.0f, -shown[i] / depth);
        const auto column = juce::Rectangle<float> (bars.getX() + step * (float) i, bars.getY(), juce::jmax (1.0f, step - 1.0f), bars.getHeight());
        g.setColour (colours::panelEdge.withAlpha (on ? 0.9f : 0.5f));
        g.fillRect (column);
        if (on)
        {
            g.setColour (colours::neural.withAlpha (0.9f));
            g.fillRect (column.withTrimmedTop (closed * column.getHeight()));
        }
    }
    auto l = lamps;
    const auto lamp = [&g, on] (juce::Rectangle<float> r, const char* name, float glow, juce::Colour colour)
    {
        const float d = juce::jmin (10.0f, r.getHeight() * 0.5f);
        const auto dot = juce::Rectangle<float> (d, d).withCentre ({ r.getX() + d * 0.5f + 2.0f, r.getCentreY() });
        g.setColour (colour.withAlpha (on ? 0.18f + 0.82f * glow : 0.15f));
        g.fillEllipse (dot);
        g.setColour (on && glow > 0.5f ? colours::textPrimary : colours::textMuted);
        g.setFont (font (juce::jlimit (9.5f, 14.0f, r.getHeight() * 0.52f), true));
        g.drawText (name, r.withTrimmedLeft (d + 8.0f), juce::Justification::centredLeft);
    };
    lamp (l.removeFromTop (l.getHeight() * 0.5f), "VOICE", voiceGlow, colours::neural);
    lamp (l, "BREATH", breathGlow, colours::tail);
}

void NeuralStrip::resized()
{
    auto r = getLocalBounds().reduced (12, 7);
    const float unit = (float) r.getWidth() / 1228.0f;
    const auto take = [&r, unit] (float w, float gap) { auto a = r.removeFromLeft (juce::roundToInt (w * unit)); r.removeFromLeft (juce::roundToInt (gap * unit)); return a; };
    titleArea = take (118.0f, 8.0f).toFloat();
    auto b = take (204.0f, 10.0f).withSizeKeepingCentre (juce::roundToInt (204.0f * unit), juce::jmin (34, r.getHeight() - 6));
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setBounds (b.removeFromLeft (b.getWidth() / (buttons.size() - i)).reduced (2, 0));
    const auto choice = take (100.0f, 14.0f);
    look.setBounds (choice);
    quality.setBounds (choice);
    for (auto* s : { &range, &sensitivity, &underVoice, &breaths })
        s->setBounds (take (128.0f, 12.0f));
    lamps = r.removeFromRight (juce::roundToInt (74.0f * unit)).toFloat().reduced (0.0f, 3.0f);
    r.removeFromRight (juce::roundToInt (10.0f * unit));
    bars = r.toFloat().reduced (3.0f, 5.0f);
}

} // namespace zygote::ui
