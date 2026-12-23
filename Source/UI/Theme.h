#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace zygote::ui
{
/** Visual identity shared with ZYGOTE COMP: dark graphite, restrained metal, one accent colour per
    ZSCA module (gate cyan, expander violet, limiter amber, floor green, tail yellow, neural gate pink).
    Text colours keep at least ~7:1 contrast against the panels (WCAG AAA for body text).
    The module and meter colours can be switched to a colour-blind-safe palette (Okabe & Ito,
    "Color Universal Design", 2002, lightened for the dark background): applyPalette(). The values
    are process-wide (shared by every open editor), like the preference that stores them. */
namespace colours
{
    inline juce::Colour background   { 0xff15171b };
    inline juce::Colour panel        { 0xff1d2026 };
    inline juce::Colour panelRaised  { 0xff252930 };
    inline juce::Colour panelEdge    { 0xff32373f };
    inline juce::Colour metalLight   { 0xffc9ced6 };
    inline juce::Colour metalDark    { 0xff4a5059 };
    inline juce::Colour textPrimary  { 0xffe8eaee };
    inline juce::Colour textSecondary{ 0xffa3aab5 };
    inline juce::Colour textMuted    { 0xff6f7782 };
    inline juce::Colour accent       { 0xff62c6e4 }; // main accent (gate)
    inline juce::Colour gate         { 0xff62c6e4 };
    inline juce::Colour expander     { 0xffad86f5 };
    inline juce::Colour limiter      { 0xfff0aa3c };
    inline juce::Colour floorTrack   { 0xff5fd394 };
    inline juce::Colour tail         { 0xfff2d65e };
    inline juce::Colour neural       { 0xfff086b0 };
    inline juce::Colour warning      { 0xffe8615a };
    inline juce::Colour meterLow     { 0xff4fbf8a };
    inline juce::Colour meterMid     { 0xffe2c24f };
    inline juce::Colour meterHigh    { 0xffe8615a };
} // namespace colours

/** Colour role of a control (resolved at paint time, so a palette switch recolours everything). */
enum class Role
{
    Gate,
    Expander,
    Limiter,
    Floor,
    Tail,
    Neural,
    Neutral
};

inline juce::Colour colourOf (Role r)
{
    switch (r)
    {
        case Role::Gate:     return colours::gate;
        case Role::Expander: return colours::expander;
        case Role::Limiter:  return colours::limiter;
        case Role::Floor:    return colours::floorTrack;
        case Role::Tail:     return colours::tail;
        case Role::Neural:   return colours::neural;
        case Role::Neutral:  break;
    }
    return colours::metalLight;
}

inline bool& colourBlindPaletteFlag()
{
    static bool flag = false;
    return flag;
}

inline bool isColourBlindPalette() { return colourBlindPaletteFlag(); }

/** Standard palette, or the colour-blind-safe one (sky blue, reddish purple, orange, bluish green,
    yellow; meters blue / yellow / vermilion). */
inline void applyPalette (bool colourBlind)
{
    colourBlindPaletteFlag() = colourBlind;
    using namespace colours;
    if (colourBlind)
    {
        gate = juce::Colour (0xff56b4e9);
        expander = juce::Colour (0xffd88ab6);
        limiter = juce::Colour (0xffe69f00);
        floorTrack = juce::Colour (0xff2ab38a);
        tail = juce::Colour (0xfff0e442);
        neural = juce::Colour (0xff8f9cf2); // a light blue-violet: next to sky blue and reddish purple it differs in lightness and hue
        warning = juce::Colour (0xffe0702a);
        meterLow = juce::Colour (0xff4a9ad8);
        meterMid = juce::Colour (0xfff0e442);
        meterHigh = juce::Colour (0xffe0702a);
    }
    else
    {
        gate = juce::Colour (0xff62c6e4);
        expander = juce::Colour (0xffad86f5);
        limiter = juce::Colour (0xfff0aa3c);
        floorTrack = juce::Colour (0xff5fd394);
        tail = juce::Colour (0xfff2d65e);
        neural = juce::Colour (0xfff086b0);
        warning = juce::Colour (0xffe8615a);
        meterLow = juce::Colour (0xff4fbf8a);
        meterMid = juce::Colour (0xffe2c24f);
        meterHigh = juce::Colour (0xffe8615a);
    }
    accent = gate;
}

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions ("Segoe UI", height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font displayFont (float height)
{
    return juce::Font (juce::FontOptions ("Segoe UI Semibold", height, juce::Font::plain)).withExtraKerningFactor (0.06f);
}

/** Draws a recessed panel with a soft top highlight. */
inline void drawPanel (juce::Graphics& g, juce::Rectangle<float> r, float corner = 8.0f)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, corner);
    juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.035f), r.getX(), r.getY(),
                                juce::Colours::transparentWhite, r.getX(), r.getY() + r.getHeight() * 0.35f, false);
    g.setGradientFill (sheen);
    g.fillRoundedRectangle (r, corner);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

inline float gainToDb (float g) { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; }

} // namespace zygote::ui
