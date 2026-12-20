#include "UI/Views.h"

#include "DSP/Expander/ExpanderEngine.h"

namespace zygote::ui
{
namespace
{
    constexpr float kLufsMin = -40.0f, kLufsMax = 0.0f;

    juce::String lufsText (float v)
    {
        return v > -100.0f ? juce::String (v, 1) : juce::String ("--");
    }
} // namespace

//==================================================================================================
LoudnessView::LoudnessView()
{
    setTitle ("Loudness meter");
    setInterceptsMouseClicks (false, false);
}

void LoudnessView::setValues (float m, float s, float i)
{
    momentary = m;
    shortTerm = s;
    integrated = i;
    const float aim = s > -100.0f ? s : kLufsMin - 10.0f;
    shortDisplay = aim > shortDisplay ? aim : juce::jmax (aim, shortDisplay - 0.5f); // 25 LU/s fall at 50 Hz
    setDescription ("Integrated " + lufsText (i) + " LUFS, short-term " + lufsText (s) + " LUFS, momentary " + lufsText (m) + " LUFS");
    repaint();
}

void LoudnessView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::textSecondary);
    g.setFont (font (12.0f, true));
    g.drawText ("LUFS", r.removeFromTop (18.0f), juce::Justification::centred);

    auto readouts = r.removeFromBottom (58.0f);
    auto scale = r.removeFromLeft (22.0f);
    auto bar = r.reduced (2.0f, 4.0f);
    drawPanel (g, bar.expanded (2.0f, 4.0f), 4.0f);
    auto yOf = [&] (float v) { return juce::jmap (juce::jlimit (kLufsMin, kLufsMax, v), kLufsMin, kLufsMax, bar.getBottom(), bar.getY()); };

    g.setFont (font (10.0f));
    for (float t : { 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -30.0f, -36.0f })
    {
        const float y = yOf (t);
        g.setColour (colours::panelEdge);
        g.drawHorizontalLine ((int) y, bar.getX(), bar.getRight());
        g.setColour (colours::textMuted);
        g.drawText (juce::String ((int) t), scale.withY (y - 6.0f).withHeight (12.0f), juce::Justification::centredRight);
    }

    // short-term bar, coloured by its distance from the target
    if (shortDisplay > kLufsMin)
    {
        const float dev = shortDisplay - target;
        const auto c = std::abs (dev) <= 1.0f ? colours::meterLow : (dev > 1.0f ? colours::meterHigh : colours::meterMid);
        g.setColour (c.withAlpha (0.85f));
        g.fillRect (bar.withTop (yOf (shortDisplay)));
    }
    // momentary marker
    if (momentary > kLufsMin)
    {
        g.setColour (colours::textPrimary);
        g.fillRect (bar.withY (yOf (momentary) - 1.0f).withHeight (2.0f));
    }
    // target
    const float yt = yOf (target);
    const float pattern[] = { 4.0f, 3.0f };
    g.setColour (colours::floorTrack);
    g.drawDashedLine (juce::Line<float> (bar.getX() - 4.0f, yt, bar.getRight() + 2.0f, yt), pattern, 2, 1.5f);

    // read-outs
    g.setFont (font (11.0f, true));
    auto line = [&] (const juce::String& k, const juce::String& v, juce::Colour c) {
        auto row = readouts.removeFromTop (14.0f);
        g.setColour (colours::textMuted);
        g.drawText (k, row.removeFromLeft (16.0f), juce::Justification::centredLeft);
        g.setColour (c);
        g.drawText (v, row, juce::Justification::centredRight);
    };
    line ("I", lufsText (integrated), colours::textPrimary);
    line ("S", lufsText (shortTerm), colours::textSecondary);
    line ("M", lufsText (momentary), colours::textSecondary);
    const juce::String dev = integrated > -100.0f ? ((integrated - target >= 0.0f ? "+" : "") + juce::String (integrated - target, 1) + " LU")
                                                  : juce::String ("--");
    line (juce::String (juce::CharPointer_UTF8 ("\xce\x94")), dev, colours::floorTrack);
}

//==================================================================================================
TransferCurves::TransferCurves()
{
    setTitle ("Transfer curves");
    setDescription ("Static input-to-output curves of the gate, the expander and the limiter, with the current levels");
    setInterceptsMouseClicks (false, false);
}

void TransferCurves::drawPane (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour c, bool on,
                               float minDb, float maxDb, float minOut, float maxOut, const std::function<float (float)>& curve,
                               const std::function<float (float)>* second, float dotX)
{
    drawPanel (g, r, 6.0f);
    r = r.reduced (8.0f, 6.0f);
    g.setFont (font (11.5f, true));
    g.setColour (on ? c : colours::textMuted);
    g.drawText (title + (on ? "" : "  (OFF)"), r.removeFromTop (16.0f), juce::Justification::centredLeft);
    auto plot = r.withTrimmedLeft (26.0f).withTrimmedBottom (14.0f);
    const float side = juce::jmin (plot.getWidth(), plot.getHeight());
    plot = plot.withSizeKeepingCentre (side, side);
    auto xOf = [&] (float db) { return juce::jmap (juce::jlimit (minDb, maxDb, db), minDb, maxDb, plot.getX(), plot.getRight()); };
    auto yOf = [&] (float db) { return juce::jmap (juce::jlimit (minOut, maxOut, db), minOut, maxOut, plot.getBottom(), plot.getY()); };

    g.setFont (font (9.5f));
    const float step = (maxDb - minDb) > 40.0f ? 12.0f : 6.0f;
    for (float v = std::ceil (minDb / step) * step; v <= maxDb + 0.01f; v += step)
    {
        g.setColour (colours::panelEdge.withAlpha (0.6f));
        g.drawVerticalLine ((int) xOf (v), plot.getY(), plot.getBottom());
        g.setColour (colours::textMuted);
        g.drawText (juce::String ((int) v), juce::Rectangle<float> (xOf (v) - 14.0f, plot.getBottom() + 1.0f, 28.0f, 12.0f), juce::Justification::centred);
    }
    for (float v = std::ceil (minOut / step) * step; v <= maxOut + 0.01f; v += step)
    {
        g.setColour (colours::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine ((int) yOf (v), plot.getX(), plot.getRight());
        g.setColour (colours::textMuted);
        g.drawText (juce::String ((int) v), juce::Rectangle<float> (plot.getX() - 26.0f, yOf (v) - 6.0f, 24.0f, 12.0f), juce::Justification::centredRight);
    }
    // unity line
    g.setColour (colours::textMuted.withAlpha (0.35f));
    g.drawLine (xOf (juce::jmax (minDb, minOut)), yOf (juce::jmax (minDb, minOut)), xOf (juce::jmin (maxDb, maxOut)), yOf (juce::jmin (maxDb, maxOut)), 1.0f);

    auto trace = [&] (const std::function<float (float)>& fn) {
        juce::Path p;
        const int n = 160;
        for (int i = 0; i <= n; ++i)
        {
            const float x = minDb + (maxDb - minDb) * (float) i / (float) n;
            const float y = fn (x);
            if (i == 0)
                p.startNewSubPath (xOf (x), yOf (y));
            else
                p.lineTo (xOf (x), yOf (y));
        }
        return p;
    };
    const auto col = on ? c : colours::textMuted;
    if (second != nullptr)
    {
        const float pattern[] = { 4.0f, 3.0f };
        juce::Path dashed;
        juce::PathStrokeType (1.4f).createDashedStroke (dashed, trace (*second), pattern, 2);
        g.setColour (col.withAlpha (0.6f));
        g.fillPath (dashed);
    }
    g.setColour (col);
    g.strokePath (trace (curve), juce::PathStrokeType (2.0f));
    if (on && dotX > minDb - 30.0f)
    {
        const float x = juce::jlimit (minDb, maxDb, dotX);
        const auto d = juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ xOf (x), yOf (curve (x)) });
        g.setColour (colours::textPrimary);
        g.fillEllipse (d);
        g.setColour (col);
        g.drawEllipse (d.expanded (2.0f), 1.5f);
    }
}

void TransferCurves::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float w = r.getWidth() / 3.0f;
    const auto& s = settings;

    // Gate: opening path (solid) and closing path (dashed), or the duck variant.
    const float range = s.gateRangeDb >= 89.9f ? 200.0f : s.gateRangeDb;
    std::function<float (float)> gateOpen = [&] (float x) {
        const bool open = x >= s.gateOpenDb;
        return s.duck ? (open ? x - range : x) : (open ? x : x - range);
    };
    std::function<float (float)> gateClose = [&] (float x) {
        const bool open = x >= s.gateCloseDb;
        return s.duck ? (open ? x - range : x) : (open ? x : x - range);
    };
    drawPane (g, r.removeFromLeft (w).reduced (3.0f), s.duck ? "DUCK" : "GATE", colours::gate, s.gateOn, -90.0f, 0.0f, -90.0f, 0.0f,
              gateOpen, &gateClose, s.gateLevelDb);

    // Expander: the engine's own static curve.
    dsp::ExpanderEngine::Config ec;
    ec.thresholdDb = s.expThresholdDb;
    ec.ratio = s.expRatio;
    ec.kneeDb = s.expKneeDb;
    ec.rangeDb = s.expRangeDb;
    ec.character = s.expCharacter;
    ec.floorOffsetDb = s.expFloorOffsetDb;
    ec.upward = s.expUpward;
    const auto curve = dsp::ExpanderEngine::curveFor (ec, s.floorDb, s.programDb);
    std::function<float (float)> expander = [&] (float x) {
        const double gdb = s.expUpward ? dsp::ExpanderEngine::upwardGainDb (x, curve, ec.rangeDb)
                                       : dsp::ExpanderEngine::staticGainDb (x, curve, ec.rangeDb);
        return x + (float) gdb;
    };
    drawPane (g, r.removeFromLeft (w).reduced (3.0f), s.expUpward ? "EXPANDER (UPWARD)" : "EXPANDER", colours::expander, s.expanderOn,
              -90.0f, 0.0f, -90.0f, s.expUpward ? 12.0f : 0.0f, expander, nullptr, s.expanderLevelDb);

    // Limiter: drive, soft knee towards the ceiling (the engine's gain computer).
    std::function<float (float)> limiter = [&] (float x) {
        const float l = x + s.limInputDb;
        const float c = s.limCeilingDb, t = juce::jmin (s.limThresholdDb, c);
        if (l <= t)
            return l;
        if (c - t < 1.0e-3f)
            return c;
        return t + (c - t) * std::tanh ((l - t) / (c - t));
    };
    drawPane (g, r.reduced (3.0f), "LIMITER", colours::limiter, s.limiterOn, -24.0f, 12.0f, -24.0f, 6.0f, limiter, nullptr, s.limiterInDb);
}

} // namespace zygote::ui
