#include "UI/Meters.h"

namespace zygote::ui
{
namespace
{
    constexpr float kLevelMinDb = -60.0f, kLevelMaxDb = 6.0f, kGrMaxDb = 24.0f;
    constexpr float kFallDbPerSecond = 24.0f, kHoldSeconds = 1.5f;
    constexpr float kViewMinDb = -84.0f, kViewMaxDb = 0.0f, kViewGrDb = 60.0f;

    juce::Colour gateStateColour (int s)
    {
        switch (s)
        {
            case 1: return colours::gate.withAlpha (0.7f);  // opening
            case 2: return colours::gate;                    // open
            case 3: return colours::tail.withAlpha (0.85f);  // hold
            case 4: return colours::tail;                    // tail
            case 5: return colours::textSecondary;           // closing
            default: return colours::textMuted;              // closed
        }
    }
} // namespace

const char* gateStateName (int s) noexcept
{
    switch (s)
    {
        case 1: return "OPENING";
        case 2: return "OPEN";
        case 3: return "HOLD";
        case 4: return "TAIL";
        case 5: return "CLOSING";
        default: return "CLOSED";
    }
}

//==================================================================================================
LevelMeter::LevelMeter (const juce::String& t, Kind k) : title (t), kind (k)
{
    setTitle (t);
    setDescription (k == Kind::Level ? "Peak level meter in dBFS" : "Total gain reduction meter in dB");
    setInterceptsMouseClicks (false, false);
}

void LevelMeter::push (float left, float right, int numChannels, float dt)
{
    channels = juce::jlimit (1, 2, numChannels);
    for (int c = 0; c < 2; ++c)
    {
        const float target = (kind == Kind::Level) ? gainToDb (c == 0 ? left : right) : (c == 0 ? left : 0.0f);
        float& d = display[(std::size_t) c];
        d = (target > d) ? target : juce::jmax (target, d - kFallDbPerSecond * dt);
        float& h = hold[(std::size_t) c];
        float& ht = holdTimer[(std::size_t) c];
        if (d >= h)
        {
            h = d;
            ht = kHoldSeconds;
        }
        else if ((ht -= dt) <= 0.0f)
        {
            h = juce::jmax (d, h - kFallDbPerSecond * dt);
        }
    }
    repaint();
}

float LevelMeter::dbToY (float db, juce::Rectangle<float> r) const
{
    if (kind == Kind::Level)
        return juce::jmap (juce::jlimit (kLevelMinDb, kLevelMaxDb, db), kLevelMinDb, kLevelMaxDb, r.getBottom(), r.getY());
    return juce::jmap (juce::jlimit (0.0f, kGrMaxDb, db), 0.0f, kGrMaxDb, r.getY(), r.getBottom());
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::textSecondary);
    g.setFont (font (12.0f, true));
    g.drawText (title, r.removeFromTop (18.0f), juce::Justification::centred);
    if (readout.isNotEmpty())
    {
        g.setFont (font (10.5f));
        g.setColour (colours::textMuted);
        g.drawText (readout, r.removeFromTop (14.0f), juce::Justification::centred);
    }

    auto scale = r.removeFromLeft (24.0f);
    auto bars = r.reduced (2.0f, 4.0f);
    drawPanel (g, bars.expanded (2.0f, 4.0f), 4.0f);

    g.setFont (font (10.0f));
    const float ticksLevel[] = { 6, 0, -6, -12, -18, -24, -36, -48, -60 };
    const float ticksGr[] = { 0, 3, 6, 9, 12, 18, 24 };
    auto drawTick = [&] (float db) {
        const float y = dbToY (db, bars);
        g.setColour (colours::panelEdge);
        g.drawHorizontalLine ((int) y, bars.getX(), bars.getRight());
        g.setColour (colours::textMuted);
        g.drawText (juce::String ((int) db), scale.withY (y - 6.0f).withHeight (12.0f), juce::Justification::centredRight);
    };
    if (kind == Kind::Level)
        for (float t : ticksLevel) drawTick (t);
    else
        for (float t : ticksGr) drawTick (t);

    const int n = (kind == Kind::Level) ? channels : 1;
    const float gap = 3.0f;
    const float w = (bars.getWidth() - gap * (float) (n - 1)) / (float) n;
    for (int c = 0; c < n; ++c)
    {
        auto bar = juce::Rectangle<float> (bars.getX() + (float) c * (w + gap), bars.getY(), w, bars.getHeight());
        if (kind == Kind::Level)
        {
            const float y = dbToY (display[(std::size_t) c], bar);
            juce::ColourGradient grad (colours::meterHigh, bar.getX(), dbToY (0.0f, bar), colours::meterLow, bar.getX(),
                                       bar.getBottom(), false);
            grad.addColour (0.25, colours::meterMid);
            g.setGradientFill (grad);
            g.fillRect (bar.withTop (y));
            g.setColour (colours::textPrimary.withAlpha (0.8f));
            g.fillRect (bar.withY (dbToY (hold[(std::size_t) c], bar) - 1.0f).withHeight (2.0f));
        }
        else
        {
            const float y = dbToY (display[0], bar);
            g.setColour (colours::limiter.withAlpha (0.9f));
            g.fillRect (bar.withBottom (y));
            g.setColour (colours::textPrimary.withAlpha (0.8f));
            g.fillRect (bar.withY (dbToY (hold[0], bar) - 1.0f).withHeight (2.0f));
        }
    }
}

//==================================================================================================
DynamicsView::DynamicsView()
{
    setTitle ("Dynamics view");
    setDescription ("Scrolling history of input and output level, gate and expander thresholds, noise-floor estimate "
                    "and the gain reduction of gate, expander and limiter. Drag a threshold line to move it.");
}

void DynamicsView::push (const Frame& f)
{
    if (frozen)
        return;
    ring[(std::size_t) writePos] = f;
    writePos = (writePos + 1) % kCapacity;
    count = juce::jmin (count + 1, kCapacity);
}

juce::Rectangle<float> DynamicsView::levelLaneBounds() const
{
    auto r = getLocalBounds().toFloat().reduced (10.0f, 8.0f);
    r.removeFromTop (16.0f);
    return r.removeFromTop (r.getHeight() * 0.60f);
}

float DynamicsView::yToDb (float y) const
{
    const auto lane = levelLaneBounds();
    return juce::jmap (juce::jlimit (lane.getY(), lane.getBottom(), y), lane.getBottom(), lane.getY(), kViewMinDb, kViewMaxDb);
}

DynamicsView::Line DynamicsView::lineAt (float y) const
{
    const auto lane = levelLaneBounds();
    auto yOf = [&] (float db) { return juce::jmap (juce::jlimit (kViewMinDb, kViewMaxDb, db), kViewMinDb, kViewMaxDb, lane.getBottom(), lane.getY()); };
    struct Candidate { Line line; bool on; float db; };
    const Candidate c[] = { { Line::Ceiling, lines.limiterOn, lines.ceilingDb }, { Line::Gate, lines.gateOn, lines.gateOpenDb },
                            { Line::Expander, lines.expanderOn, lines.expanderDb } };
    Line best = Line::None;
    float bestD = 6.0f;
    for (const auto& k : c)
        if (k.on && std::abs (yOf (k.db) - y) < bestD)
        {
            bestD = std::abs (yOf (k.db) - y);
            best = k.line;
        }
    return best;
}

void DynamicsView::mouseMove (const juce::MouseEvent& e)
{
    const auto l = levelLaneBounds().contains (e.position) ? lineAt (e.position.y) : Line::None;
    if (l != hover)
    {
        hover = l;
        setMouseCursor (l != Line::None ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void DynamicsView::mouseExit (const juce::MouseEvent&)
{
    if (hover != Line::None && dragging == Line::None)
    {
        hover = Line::None;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void DynamicsView::mouseDown (const juce::MouseEvent& e)
{
    dragging = levelLaneBounds().contains (e.position) ? lineAt (e.position.y) : Line::None;
    if (dragging != Line::None && onLineDragged)
        onLineDragged (dragging, yToDb (e.position.y), 0);
}

void DynamicsView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging != Line::None && onLineDragged)
        onLineDragged (dragging, yToDb (e.position.y), 1);
}

void DynamicsView::mouseUp (const juce::MouseEvent& e)
{
    if (dragging != Line::None && onLineDragged)
        onLineDragged (dragging, yToDb (e.position.y), 2);
    dragging = Line::None;
}

void DynamicsView::paint (juce::Graphics& g)
{
    auto full = getLocalBounds().toFloat();
    drawPanel (g, full, 8.0f);
    auto r = full.reduced (10.0f, 8.0f);
    auto legend = r.removeFromTop (16.0f);
    auto levelLane = r.removeFromTop (r.getHeight() * 0.60f);
    r.removeFromTop (6.0f);
    auto grLane = r;

    struct Item { const char* text; juce::Colour c; };
    const Item items[] = { { "IN", colours::textMuted }, { "OUT", colours::textPrimary }, { "GATE", colours::gate },
                           { "EXPANDER", colours::expander }, { "LIMITER", colours::limiter }, { "FLOOR", colours::floorTrack },
                           { "HOLD / TAIL", colours::tail } };
    g.setFont (font (11.0f, true));
    float lx = legend.getX();
    for (const auto& it : items)
    {
        g.setColour (it.c);
        g.fillRoundedRectangle (lx, legend.getCentreY() - 4.0f, 8.0f, 8.0f, 2.0f);
        g.setColour (colours::textSecondary);
        const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), it.text);
        g.drawText (it.text, juce::Rectangle<float> (lx + 12.0f, legend.getY(), tw + 4.0f, legend.getHeight()), juce::Justification::centredLeft);
        lx += 12.0f + tw + 14.0f;
    }

    auto yLevel = [&] (float db) { return juce::jmap (juce::jlimit (kViewMinDb, kViewMaxDb, db), kViewMinDb, kViewMaxDb, levelLane.getBottom(), levelLane.getY()); };
    auto yGr = [&] (float db) { return juce::jmap (juce::jlimit (0.0f, kViewGrDb, db), 0.0f, kViewGrDb, grLane.getY(), grLane.getBottom()); };

    g.setFont (font (10.0f));
    for (float db : { 0.0f, -12.0f, -24.0f, -36.0f, -48.0f, -60.0f, -72.0f })
    {
        const float y = yLevel (db);
        g.setColour (colours::panelEdge.withAlpha (0.7f));
        g.drawHorizontalLine ((int) y, levelLane.getX(), levelLane.getRight());
        g.setColour (colours::textMuted);
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (levelLane.getRight() - 28.0f, y - 12.0f, 28.0f, 11.0f), juce::Justification::centredRight);
    }
    for (float db : { 12.0f, 24.0f, 36.0f, 48.0f })
    {
        const float y = yGr (db);
        g.setColour (colours::panelEdge.withAlpha (0.7f));
        g.drawHorizontalLine ((int) y, grLane.getX(), grLane.getRight());
        g.setColour (colours::textMuted);
        g.drawText ("-" + juce::String ((int) db), juce::Rectangle<float> (grLane.getRight() - 28.0f, y - 12.0f, 28.0f, 11.0f), juce::Justification::centredRight);
    }
    g.setColour (colours::textMuted);
    g.drawHorizontalLine ((int) grLane.getY(), grLane.getX(), grLane.getRight());

    // Threshold lines.
    auto dashed = [&] (float db, juce::Colour c, float dash) {
        const float y = yLevel (db);
        const float pattern[] = { dash, dash * 0.7f };
        g.setColour (c);
        g.drawDashedLine (juce::Line<float> (levelLane.getX(), y, levelLane.getRight() - 32.0f, y), pattern, 2, 1.2f);
    };
    const auto active = dragging != Line::None ? dragging : hover;
    auto emphasis = [&] (Line l) { return active == l ? 1.0f : 0.0f; };
    if (lines.gateOn)
    {
        dashed (lines.gateOpenDb, colours::gate.withAlpha (0.8f + 0.2f * emphasis (Line::Gate)), 7.0f);
        dashed (lines.gateCloseDb, colours::gate.withAlpha (0.45f), 3.0f);
    }
    if (lines.expanderOn)
        dashed (lines.expanderDb, colours::expander.withAlpha (0.75f + 0.25f * emphasis (Line::Expander)), 7.0f);
    if (lines.limiterOn)
        dashed (lines.ceilingDb, colours::limiter.withAlpha (0.6f + 0.4f * emphasis (Line::Ceiling)), 4.0f);
    if (active != Line::None)
    {
        const float db = active == Line::Gate ? lines.gateOpenDb : (active == Line::Expander ? lines.expanderDb : lines.ceilingDb);
        const auto c = active == Line::Gate ? colours::gate : (active == Line::Expander ? colours::expander : colours::limiter);
        g.setColour (c);
        g.setFont (font (11.0f, true));
        g.drawText (juce::String (db, 1) + " dB", juce::Rectangle<float> (levelLane.getX() + 4.0f, yLevel (db) - 15.0f, 80.0f, 13.0f),
                    juce::Justification::centredLeft);
    }
    if (frozen)
    {
        g.setColour (colours::textSecondary);
        g.setFont (font (11.0f, true));
        g.drawText ("FROZEN", levelLane.withHeight (14.0f).withTrimmedRight (34.0f), juce::Justification::centredRight);
    }

    if (count < 2)
        return;

    const int frames = juce::jmax (2, juce::roundToInt (spanSeconds * kFramesPerSecond));
    const float colW = levelLane.getWidth() / (float) frames;
    const int visible = juce::jmin (count, frames);
    auto frameAt = [this] (int back) -> const Frame& { return ring[(std::size_t) ((writePos - 1 - back + kCapacity) % kCapacity)]; };

    // Hold / tail shading behind the level lane.
    for (int i = 0; i < visible; ++i)
    {
        const auto& f = frameAt (i);
        if (f.gateState == 3 || f.gateState == 4)
        {
            const float x = levelLane.getRight() - (float) (i + 1) * colW;
            g.setColour (colours::tail.withAlpha (f.gateState == 4 ? 0.10f : 0.05f));
            g.fillRect (juce::Rectangle<float> (x, levelLane.getY(), colW, levelLane.getHeight()));
        }
    }

    juce::Path inArea, outLine, floorLine;
    inArea.startNewSubPath (levelLane.getRight(), levelLane.getBottom());
    for (int i = 0; i < visible; ++i)
    {
        const float x = levelLane.getRight() - (float) i * colW;
        const auto& f = frameAt (i);
        inArea.lineTo (x, yLevel (f.inDb));
        if (i == 0)
        {
            outLine.startNewSubPath (x, yLevel (f.outDb));
            floorLine.startNewSubPath (x, yLevel (f.floorDb));
        }
        else
        {
            outLine.lineTo (x, yLevel (f.outDb));
            floorLine.lineTo (x, yLevel (f.floorDb));
        }
    }
    inArea.lineTo (levelLane.getRight() - (float) (visible - 1) * colW, levelLane.getBottom());
    inArea.closeSubPath();
    g.setColour (colours::textMuted.withAlpha (0.35f));
    g.fillPath (inArea);
    g.setColour (colours::floorTrack.withAlpha (0.8f));
    g.strokePath (floorLine, juce::PathStrokeType (1.2f));
    g.setColour (colours::textPrimary.withAlpha (0.9f));
    g.strokePath (outLine, juce::PathStrokeType (1.4f));

    for (int i = 0; i < visible; ++i)
    {
        const float x = levelLane.getRight() - (float) (i + 1) * colW;
        const auto& f = frameAt (i);
        float acc = 0.0f;
        auto stack = [&] (float v, juce::Colour c) {
            if (v <= 0.01f)
                return;
            g.setColour (c.withAlpha (0.85f));
            g.fillRect (juce::Rectangle<float> (x, yGr (acc), colW, yGr (acc + v) - yGr (acc)));
            acc += v;
        };
        // The coordinated downward gain is drawn in the colour of the module that sets it.
        stack (f.downwardGr, f.gateGr >= f.expanderGr ? colours::gate : colours::expander);
        stack (f.limiterGr, colours::limiter);
    }
}

//==================================================================================================
EngineStatus::EngineStatus()
{
    setTitle ("Engine status");
    setInterceptsMouseClicks (false, false);
}

void EngineStatus::setState (const State& s)
{
    state = s;
    const float targets[] = { s.expanderOn && s.expanderGr > 0.5f ? 1.0f : 0.0f, s.limiterOn && s.limiterGr > 0.1f ? 1.0f : 0.0f,
                              s.tail, s.gateOn && s.chatter >= 3.0f ? 1.0f : 0.0f };
    for (std::size_t i = 0; i < glow.size(); ++i)
        glow[i] = juce::jmax (targets[i], glow[i] * 0.85f);
    setDescription (juce::String ("Gate ") + gateStateName (s.gateState) + ", floor " + juce::String (s.floorDb, 1) + " dBFS"
                    + (s.chatter >= 3.0f ? ", chattering: raise the hysteresis or the hold" : ""));
    repaint();
}

void EngineStatus::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawPanel (g, r, 6.0f);
    r = r.reduced (10.0f, 4.0f);
    g.setFont (font (11.5f, true));

    // Gate state with hold progress.
    auto gateSlot = r.removeFromLeft (juce::jmin (210.0f, r.getWidth() * 0.26f));
    const auto gc = state.gateOn ? gateStateColour (state.gateState) : colours::textMuted.withAlpha (0.5f);
    const auto dot = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ gateSlot.getX() + 8.0f, gateSlot.getCentreY() });
    g.setColour (gc);
    g.fillEllipse (dot);
    if (state.gateOn && (state.gateState == 2 || state.gateState == 4))
    {
        g.setColour (gc.withAlpha (0.25f));
        g.fillEllipse (dot.expanded (4.0f));
    }
    g.setColour (state.gateOn ? colours::textPrimary : colours::textMuted);
    g.drawText (juce::String (state.duck ? "DUCK " : "GATE ") + (state.gateOn ? gateStateName (state.gateState) : "OFF"),
                gateSlot.withTrimmedLeft (18.0f).withWidth (110.0f), juce::Justification::centredLeft);
    auto holdBar = gateSlot.withTrimmedLeft (132.0f).withSizeKeepingCentre (gateSlot.getWidth() - 140.0f, 5.0f);
    g.setColour (colours::panelEdge);
    g.fillRoundedRectangle (holdBar, 2.0f);
    if (state.gateState == 3)
    {
        g.setColour (colours::tail);
        g.fillRoundedRectangle (holdBar.withWidth (holdBar.getWidth() * juce::jlimit (0.0f, 1.0f, state.holdProgress)), 2.0f);
    }

    struct Led { const char* name; juce::Colour c; };
    const Led leds[] = { { "EXPANDING", colours::expander }, { "LIMITING", colours::limiter }, { "TAIL", colours::tail },
                         { "CHATTER", colours::warning } };
    const float infoW = juce::jmin (420.0f, r.getWidth() * 0.46f);
    auto info = r.removeFromRight (infoW);
    const float slot = r.getWidth() / 4.0f;
    for (int i = 0; i < 4; ++i)
    {
        auto s = r.withX (r.getX() + slot * (float) i).withWidth (slot);
        const auto d = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ s.getX() + 8.0f, s.getCentreY() });
        const float a = glow[(std::size_t) i];
        g.setColour (leds[i].c.withAlpha (0.15f + 0.85f * a));
        g.fillEllipse (d);
        if (a > 0.3f)
        {
            g.setColour (leds[i].c.withAlpha (0.25f * a));
            g.fillEllipse (d.expanded (4.0f));
        }
        g.setColour (a > 0.3f ? colours::textPrimary : colours::textMuted);
        g.drawText (leds[i].name, s.withTrimmedLeft (18.0f), juce::Justification::centredLeft);
    }

    g.setFont (font (11.5f));
    if (state.warning.isNotEmpty())
    {
        g.setColour (colours::warning);
        g.setFont (font (11.5f, true));
        g.drawFittedText (state.warning, info.toNearestInt(), juce::Justification::centredRight, 1);
        return;
    }
    g.setColour (colours::textSecondary);
    const juce::String confidence = state.floorLearning ? juce::String (juce::CharPointer_UTF8 ("learning\xe2\x80\xa6"))
                                                        : juce::String (juce::roundToInt (state.floorConfidence * 100.0f)) + " %";
    juce::String text = "FLOOR " + (state.floorDb > -109.0f && ! state.floorLearning ? juce::String (state.floorDb, 1) + " dB" : juce::String ("--"))
                        + " (" + confidence + ")"
                        + "   TP " + (state.truePeakDb > -119.0f ? juce::String (state.truePeakDb, 1) : juce::String ("--"));
    if (state.autoText.isNotEmpty())
        text = state.autoText + "   " + text;
    g.drawFittedText (text, info.toNearestInt(), juce::Justification::centredRight, 1);
}

//==================================================================================================
MeasurementPanel::MeasurementPanel()
{
    setTitle ("Engineering measurements");
    setInterceptsMouseClicks (false, false);
}

void MeasurementPanel::setValues (const Values& v)
{
    values = v;
    holdTruePeak = juce::jmax (holdTruePeak - 0.5f, v.outputTruePeakDb);
    repaint();
}

void MeasurementPanel::paint (juce::Graphics& g)
{
    auto full = getLocalBounds().toFloat();
    drawPanel (g, full, 8.0f);
    auto r = full.reduced (16.0f, 12.0f);
    g.setFont (font (12.0f, true));
    g.setColour (colours::textSecondary);
    g.drawText ("ENGINEERING VIEW  -  live ZSCA measurements", r.removeFromTop (20.0f), juce::Justification::centredLeft);
    r.removeFromTop (6.0f);

    auto db = [] (float v, int dec = 1) { return v > -119.0f ? juce::String (v, dec) : juce::String ("--"); };
    const juce::String confidence = values.floorLearning ? juce::String (juce::CharPointer_UTF8 ("learning\xe2\x80\xa6"))
                                                         : juce::String (juce::roundToInt (values.floorConfidence * 100.0f)) + " %";
    const juce::String rows[][2] = {
        { "Noise floor (DFM)", db (values.floorDb) + " dBFS,  confidence " + confidence },
        { "Program level (median, active)", db (values.programDb) + " dBFS" },
        { "Gate", juce::String (gateStateName (values.gateState)) + ",  threshold " + db (values.gateThresholdDb) + " dBFS,  detector "
                      + db (values.gateOpenDb) + " dBFS,  GR " + juce::String (values.gateGr, 1) + " dB,  chatter "
                      + juce::String (values.chatter, 1) + " /s" },
        { "Expander", "detector " + db (values.expanderLevelDb) + " dBFS,  GR " + juce::String (values.expanderGr, 1) + " dB" },
        { "Tail confidence", juce::String (juce::roundToInt (values.tail * 100.0f)) + " %" },
        { "Limiter", "GR " + juce::String (values.limiterGr, 2) + " dB,  transientness " + juce::String (juce::roundToInt (values.transientness * 100.0f)) + " %" },
        { "Output", "peak " + db (values.outputPeakDb, 2) + " dBFS,  true peak " + db (holdTruePeak, 2) + " dBTP" },
        { "Levels (RMS)", "in " + db (values.inputRmsDb) + " dBFS,  out " + db (values.outputRmsDb) + " dBFS" },
        { "Ceiling verification", juce::String (values.ceilingOvers) + " samples over the ceiling,  " + juce::String (values.safetyClamps) + " safety clamps" },
        { "Loudness (BS.1770)", "integrated " + (values.lufsIntegrated > -100.0f ? juce::String (values.lufsIntegrated, 1) : juce::String ("--"))
                                    + " LUFS,  short-term " + (values.lufsShortTerm > -100.0f ? juce::String (values.lufsShortTerm, 1) : juce::String ("--"))
                                    + " LUFS,  bypass match " + juce::String (values.matchGainDb, 1) + " dB" },
        { "Latency", juce::String (values.latencySamples) + " samples (" + juce::String (1000.0 * values.latencySamples / values.sampleRate, 2)
                         + " ms),  " + values.latencyMode },
    };
    const float rowH = juce::jmin (22.0f, r.getHeight() / (float) std::size (rows));
    for (const auto& row : rows)
    {
        auto line = r.removeFromTop (rowH);
        g.setFont (font (12.5f));
        g.setColour (colours::textMuted);
        g.drawText (row[0], line.removeFromLeft (line.getWidth() * 0.36f), juce::Justification::centredLeft);
        g.setColour (colours::textPrimary);
        g.drawText (row[1], line, juce::Justification::centredLeft);
    }
}

} // namespace zygote::ui
