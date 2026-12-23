#include "UI/ZygoteLookAndFeel.h"

namespace zygote::ui
{
ZygoteLookAndFeel::ZygoteLookAndFeel()
{
    refreshColours();
}

void ZygoteLookAndFeel::refreshColours()
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::background);
    setColour (juce::Slider::textBoxTextColourId, colours::textPrimary);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, colours::accent.withAlpha (0.35f));
    setColour (juce::Slider::rotarySliderFillColourId, colours::accent);
    setColour (juce::Label::textColourId, colours::textSecondary);
    setColour (juce::TextButton::buttonColourId, colours::panelRaised);
    setColour (juce::TextButton::buttonOnColourId, colours::accent);
    setColour (juce::TextButton::textColourOffId, colours::textSecondary);
    setColour (juce::TextButton::textColourOnId, colours::background);
    setColour (juce::ToggleButton::textColourId, colours::textSecondary);
    setColour (juce::ToggleButton::tickColourId, colours::accent);
    setColour (juce::PopupMenu::backgroundColourId, colours::panelRaised);
    setColour (juce::PopupMenu::textColourId, colours::textPrimary);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent.withAlpha (0.25f));
    setColour (juce::PopupMenu::highlightedTextColourId, colours::textPrimary);
    setColour (juce::TooltipWindow::backgroundColourId, colours::panelRaised);
    setColour (juce::TooltipWindow::textColourId, colours::textPrimary);
    setColour (juce::TextEditor::backgroundColourId, colours::panel);
    setColour (juce::TextEditor::textColourId, colours::textPrimary);
    setColour (juce::TextEditor::outlineColourId, colours::panelEdge);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::accent);
    setColour (juce::ComboBox::backgroundColourId, colours::panelRaised);
    setColour (juce::ComboBox::textColourId, colours::textPrimary);
    setColour (juce::ComboBox::outlineColourId, colours::panelEdge);
    setColour (juce::ComboBox::arrowColourId, colours::textSecondary);
    setColour (juce::ListBox::backgroundColourId, colours::panel);
    setColour (juce::ListBox::textColourId, colours::textPrimary);
    setColour (juce::ScrollBar::thumbColourId, colours::metalDark);
}

void ZygoteLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                          float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (2.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();
    const float radius = size * 0.5f;
    const float arcRadius = radius - 2.0f;
    const float knobRadius = radius * 0.72f;
    const float angle = startAngle + pos * (endAngle - startAngle);
    const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
    const bool enabled = slider.isEnabled();

    // Track and value arc.
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::panelEdge);
    g.strokePath (track, juce::PathStrokeType (size * 0.045f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float zeroPos = bipolar ? (float) slider.valueToProportionOfLength (0.0) : 0.0f;
    const float zeroAngle = startAngle + zeroPos * (endAngle - startAngle);
    juce::Path value;
    value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, juce::jmin (zeroAngle, angle), juce::jmax (zeroAngle, angle), true);
    g.setColour (enabled ? accent : colours::textMuted);
    g.strokePath (value, juce::PathStrokeType (size * 0.045f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Drop shadow.
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre.translated (0.0f, size * 0.03f)));

    // Machined body: radial gradient plus a faint rim.
    const auto body = juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre);
    juce::ColourGradient metal (colours::metalLight.withAlpha (0.95f), body.getX(), body.getY(),
                                colours::metalDark, body.getRight(), body.getBottom(), true);
    metal.addColour (0.55, juce::Colour (0xff7c838d));
    g.setGradientFill (metal);
    g.fillEllipse (body);
    const auto face = body.reduced (knobRadius * 0.12f);
    juce::ColourGradient faceGrad (juce::Colour (0xff3a3f47), face.getCentreX(), face.getY(),
                                   juce::Colour (0xff22262c), face.getCentreX(), face.getBottom(), false);
    g.setGradientFill (faceGrad);
    g.fillEllipse (face);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawEllipse (face, 1.0f);

    // Pointer.
    const float pr0 = knobRadius * 0.25f, pr1 = knobRadius * 0.78f;
    const juce::Point<float> p0 (centre.x + pr0 * std::sin (angle), centre.y - pr0 * std::cos (angle));
    const juce::Point<float> p1 (centre.x + pr1 * std::sin (angle), centre.y - pr1 * std::cos (angle));
    g.setColour (enabled ? colours::textPrimary : colours::textMuted);
    g.drawLine ({ p0, p1 }, juce::jmax (1.5f, size * 0.035f));

    if (slider.hasKeyboardFocus (true))
    {
        g.setColour (accent.withAlpha (0.6f));
        g.drawEllipse (body.expanded (3.0f), 1.0f);
    }
}

void ZygoteLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float pos, float, float,
                                          juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, pos, 0.0f, 0.0f, style, slider);
        return;
    }
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
    const float cy = bounds.getCentreY();
    if (slider.getProperties().contains ("slim"))
    {
        const float x0 = bounds.getX() + 6.0f, x1 = bounds.getRight() - 6.0f, at = juce::jlimit (x0, x1, pos);
        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float zero = bipolar ? x0 + (x1 - x0) * (float) slider.valueToProportionOfLength (0.0) : x0;
        g.setColour (colours::panelRaised.brighter (0.1f));
        g.fillRoundedRectangle ({ x0, cy - 2.0f, x1 - x0, 4.0f }, 2.0f);
        const auto accent = slider.findColour (juce::Slider::trackColourId);
        g.setColour (accent.withAlpha (slider.isEnabled() ? 0.9f : 0.3f));
        g.fillRoundedRectangle ({ juce::jmin (zero, at), cy - 2.0f, std::abs (at - zero), 4.0f }, 2.0f);
        const auto knob = juce::Rectangle<float> (11.0f, 11.0f).withCentre ({ at, cy });
        g.setColour (slider.isEnabled() ? colours::textPrimary : colours::textMuted);
        g.fillEllipse (knob);
        if (slider.hasKeyboardFocus (true))
        {
            g.setColour (accent.withAlpha (0.7f));
            g.drawEllipse (knob.expanded (3.0f), 1.0f);
        }
        return;
    }
    const float trackX0 = bounds.getX() + 7.0f, trackX1 = bounds.getRight() - 7.0f;
    auto track = juce::Rectangle<float> (trackX0, cy - 2.0f, trackX1 - trackX0, 4.0f);
    g.setColour (colours::panelRaised.brighter (0.1f));
    g.fillRoundedRectangle (track, 2.0f);
    g.setColour (colours::accent.withAlpha (slider.isEnabled() ? 0.9f : 0.3f));
    g.fillRoundedRectangle (track.withRight (juce::jlimit (trackX0, trackX1, pos)), 2.0f);
    const auto thumb = juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ juce::jlimit (trackX0, trackX1, pos), cy });
    g.setColour (colours::textPrimary);
    g.fillEllipse (thumb);
    g.setColour (colours::panelEdge);
    g.drawEllipse (thumb, 1.0f);
    if (slider.hasKeyboardFocus (true))
    {
        g.setColour (colours::accent.withAlpha (0.7f));
        g.drawEllipse (thumb.expanded (3.0f), 1.0f);
    }
    // end labels in the margins left by getSliderLayout
    g.setFont (font (10.5f, true));
    g.setColour (colours::textSecondary);
    const auto full = slider.getLocalBounds().toFloat();
    g.drawText ("A", juce::Rectangle<float> (full.getX(), cy - 7.0f, 12.0f, 14.0f), juce::Justification::centred);
    g.drawText ("B", juce::Rectangle<float> (full.getRight() - 12.0f, cy - 7.0f, 12.0f, 14.0f), juce::Justification::centred);
}

void ZygoteLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    const auto accent = b.findColour (juce::TextButton::buttonOnColourId);
    auto fill = on ? accent : colours::panelRaised;
    if (over && ! on)
        fill = fill.brighter (0.08f);
    if (down)
        fill = fill.darker (0.15f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (on ? accent.brighter (0.3f) : colours::panelEdge);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    if (b.hasKeyboardFocus (true))
    {
        g.setColour (colours::accent.withAlpha (0.7f));
        g.drawRoundedRectangle (r.expanded (1.0f), 6.0f, 1.0f);
    }
}

void ZygoteLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    // Tall buttons may wrap a long label onto two lines (e.g. "TRANSIENT CONTROL") at a smaller size.
    const auto text = b.getButtonText();
    auto f = getTextButtonFont (b, b.getHeight());
    const float avail = (float) b.getWidth() - 8.0f;
    const bool tooWide = juce::GlyphArrangement::getStringWidth (f, text) > avail;
    const bool tall = b.getHeight() >= 30 && text.containsChar (' ') && tooWide;
    if (tall)
        f = font (juce::jlimit (9.5f, 13.0f, (float) b.getHeight() * 0.36f), true);
    else if (tooWide) // one long word: shrink the font until it fits (down to 9.5 px)
        f = font (juce::jmax (9.5f, f.getHeight() * avail / juce::GlyphArrangement::getStringWidth (f, text)), true);
    g.setFont (f);
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.drawFittedText (text, b.getLocalBounds().reduced (4, 2), juce::Justification::centred, tall ? 2 : 1, 0.8f);
}

void ZygoteLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (box.hasKeyboardFocus (true) ? colours::accent.withAlpha (0.8f) : box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    const float arrowW = juce::jmin (18.0f, (float) height * 0.75f);
    const auto zone = juce::Rectangle<float> ((float) width - arrowW - 3.0f, 0.0f, arrowW, (float) height);
    juce::Path arrow;
    const float cx = zone.getCentreX(), cy = zone.getCentreY(), a = juce::jmin (4.5f, (float) height * 0.16f);
    arrow.startNewSubPath (cx - a, cy - a * 0.5f);
    arrow.lineTo (cx, cy + a * 0.5f);
    arrow.lineTo (cx + a, cy - a * 0.5f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 0.9f : 0.3f));
    g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void ZygoteLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    const int arrowW = juce::jmin (18, juce::roundToInt ((float) box.getHeight() * 0.75f));
    label.setBounds (2, 1, box.getWidth() - arrowW - 5, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
    label.setMinimumHorizontalScale (0.6f);
}

juce::Font ZygoteLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return font (juce::jlimit (10.5f, 14.0f, (float) box.getHeight() * 0.54f));
}

void ZygoteLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat();
    const float h = juce::jmin (r.getHeight(), 18.0f);
    const auto box = juce::Rectangle<float> (h * 1.8f, h).withCentre ({ r.getX() + h * 0.9f + 2.0f, r.getCentreY() });
    const bool on = b.getToggleState();
    g.setColour (on ? colours::accent.withAlpha (0.85f) : colours::panelRaised.brighter (over ? 0.08f : 0.0f));
    g.fillRoundedRectangle (box, h * 0.5f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (box, h * 0.5f, 1.0f);
    const float d = h - 4.0f;
    const float cx = on ? box.getRight() - d * 0.5f - 2.0f : box.getX() + d * 0.5f + 2.0f;
    g.setColour (colours::textPrimary);
    g.fillEllipse (juce::Rectangle<float> (d, d).withCentre ({ cx, box.getCentreY() }));
    g.setColour (colours::textSecondary);
    g.setFont (font (juce::jmin (14.0f, r.getHeight() * 0.8f)));
    g.drawFittedText (b.getButtonText(), r.withTrimmedLeft (box.getRight() + 6.0f - r.getX()).toNearestInt(),
                      juce::Justification::centredLeft, 1, 0.6f);
    if (b.hasKeyboardFocus (true))
    {
        g.setColour (colours::accent.withAlpha (0.7f));
        g.drawRoundedRectangle (box.expanded (2.0f), h * 0.5f + 2.0f, 1.0f);
    }
}

juce::Font ZygoteLookAndFeel::getLabelFont (juce::Label& l)
{
    return font (juce::jlimit (10.0f, 16.0f, (float) l.getHeight() * 0.75f));
}

juce::Font ZygoteLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return font (juce::jlimit (10.0f, 15.0f, (float) h * 0.48f), true);
}

juce::Font ZygoteLookAndFeel::getPopupMenuFont()
{
    return font (15.0f);
}

juce::Slider::SliderLayout ZygoteLookAndFeel::getSliderLayout (juce::Slider& s)
{
    juce::Slider::SliderLayout layout;
    auto r = s.getLocalBounds();
    if (s.getSliderStyle() == juce::Slider::LinearHorizontal)
    {
        layout.sliderBounds = s.getProperties().contains ("slim") ? r : r.reduced (12, 0); // room for the "A" / "B" end labels
        return layout;
    }
    const int textH = juce::jlimit (14, 20, r.getHeight() / 6);
    layout.textBoxBounds = r.removeFromBottom (textH);
    layout.sliderBounds = r;
    return layout;
}

juce::Label* ZygoteLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setJustificationType (juce::Justification::centred);
    l->setColour (juce::Label::textColourId, colours::textPrimary);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setFont (font (13.0f));
    return l;
}

void ZygoteLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    const auto r = juce::Rectangle<float> ((float) w, (float) h);
    g.setColour (colours::panelRaised);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (colours::textPrimary);
    g.setFont (font (14.0f));
    g.drawFittedText (text, r.reduced (8.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, 6);
}

} // namespace zygote::ui
