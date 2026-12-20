#include "PluginEditor/PluginEditor.h"

#include "DSP/ZSCA/ZscaStrategy.h"
#include "Parameters/ParameterLayout.h"
#include "PluginProcessor/PluginProcessor.h"

namespace zygote
{
namespace
{
    namespace c = ui::colours;
    namespace pid = params::id;
} // namespace

ZygoteGateEditor::ZygoteGateEditor (ZygoteGateProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      modeSelector (p.getValueTreeState(), pid::mode,
                    [this] (int m) { params::applyModeDefaults (processor.getValueTreeState(), (dsp::ZscaMode) m); }),
      presetBar (p.getPresetManager(), p.getValueTreeState(), [this] { processor.resetToDefaults(); }),
      gatePanel (p.getValueTreeState(), pid::gateOn, "Gate", c::gate,
                 "Switch the gate on or off (click-free). When off it is exactly neutral."),
      expanderPanel (p.getValueTreeState(), pid::expOn, "Expander", c::expander,
                     "Switch the downward expander on or off (click-free). When off it is exactly neutral."),
      limiterPanel (p.getValueTreeState(), pid::limOn, "Limiter", c::limiter,
                    "Switch the peak limiter on or off (click-free). Latency stays constant."),
      gateThreshold (p.getValueTreeState(), pid::gateThreshold, "Threshold", c::gate, "Level above which the gate opens (dBFS on the detector)."),
      gateRange (p.getValueTreeState(), pid::gateRange, "Range", c::gate, "Attenuation while closed. Maximum = full mute."),
      gateAttack (p.getValueTreeState(), pid::gateAttack, "Attack", c::gate, "Time of the opening ramp (linear amplitude). Lookahead lets fast attacks stay click-free."),
      gateHold (p.getValueTreeState(), pid::gateHold, "Hold", c::gate, "Minimum time the gate stays open after the level falls below the close threshold."),
      gateRelease (p.getValueTreeState(), pid::gateRelease, "Release", c::gate, "Time of the closing ramp over the whole range (linear in dB)."),
      gateHysteresis (p.getValueTreeState(), pid::gateHysteresis, "Hysteresis", c::gate, "Close threshold = threshold - hysteresis. Prevents chatter."),
      gatePreserve (p.getValueTreeState(), pid::gatePreserve, "Preserve", c::tail,
                    "Vocal Tail Preservation: follows coherent decays down towards the noise floor, bridges the speaker's "
                    "typical inter-word gaps and lets weak final consonants re-open the gate. 0 % = classic gate."),
      gateBreath (p.getValueTreeState(), pid::gateBreath, "Breath", c::tail,
                  "Keeps low-level content that sits clearly above the noise floor (breaths, soft tails) at a reduced depth "
                  "instead of the full range."),
      expThreshold (p.getValueTreeState(), pid::expThreshold, "Threshold", c::expander, "Below this level the expander attenuates (Custom/Gentle/Moderate/Aggressive)."),
      expRatio (p.getValueTreeState(), pid::expRatio, "Ratio", c::expander, "Downward expansion ratio (Custom character)."),
      expKnee (p.getValueTreeState(), pid::expKnee, "Knee", c::expander, "Width of the soft knee around the threshold (Custom character)."),
      expRange (p.getValueTreeState(), pid::expRange, "Range", c::expander, "Maximum attenuation of the expander."),
      expAttack (p.getValueTreeState(), pid::expAttack, "Attack", c::expander, "Gain recovery time when the level rises."),
      expRelease (p.getValueTreeState(), pid::expRelease, "Release", c::expander, "Gain decrease time when the level falls (lengthened on tails by Adaptive Release)."),
      expFloorOffset (p.getValueTreeState(), pid::expFloorOffset, "Floor", c::floorTrack,
                      "Dynamic Floor Management (Adaptive character): threshold placed this far above the tracked noise floor."),
      expCharacter (p.getValueTreeState(), pid::expCharacter, "Character",
                    "Custom: ratio/knee as set. Gentle 1.5:1, Moderate 2.5:1, Aggressive 5:1. Adaptive: threshold and ratio follow the tracked noise floor."),
      limCeiling (p.getValueTreeState(), pid::limCeiling, "Ceiling", c::limiter, "Maximum output peak (sample peak, or true peak when True Peak is on)."),
      limInput (p.getValueTreeState(), pid::limInput, "Input", c::limiter, "Drive into the limiter."),
      limLookahead (p.getValueTreeState(), pid::limLookahead, "Lookahead", c::limiter, "Attack window of the limiter (adds latency)."),
      limRelease (p.getValueTreeState(), pid::limRelease, "Release", c::limiter, "Base release time; Transient awareness speeds it up for short peaks and slows it for sustained limiting."),
      limLink (p.getValueTreeState(), pid::limLink, "Link", c::limiter, "Stereo link of the limiter. Partial link never raises a channel above its own safe gain."),
      limThreshold (p.getValueTreeState(), pid::limThreshold, "Threshold", c::limiter, "Start of soft limiting below the ceiling (equal to the ceiling = hard limiting)."),
      limSoftClip (p.getValueTreeState(), pid::limSoftClip, "Soft Clip", c::limiter, "Pre-limiter soft clipper (oversampled). The ceiling is always enforced by the limiter after it."),
      limTransient (p.getValueTreeState(), pid::limTransient, "Transient", c::limiter,
                    "Transient-Aware Limiting: shorter attack window and faster release for short high-crest peaks, slower release "
                    "for sustained limiting. The ceiling guarantee is unaffected."),
      limTruePeak (p.getValueTreeState(), pid::limTruePeak, "TRUE PEAK", "Limit inter-sample (true) peaks, estimated by oversampling."),
      limOversampling (p.getValueTreeState(), pid::limOversampling, "Oversampling", "True-peak detection and soft-clip oversampling factor (changes latency)."),
      inputGain (p.getValueTreeState(), pid::inputGain, "Input", c::metalLight, "Gain before all processing (moves the signal relative to every threshold)."),
      outputGain (p.getValueTreeState(), pid::outputGain, "Output", c::metalLight, "Final gain after the limiter. Keep it at or below 0 dB to honour the ceiling."),
      stereoLink (p.getValueTreeState(), pid::stereoLink, "Stereo Link", c::metalLight, "Link of the gate and expander detectors (100 % = identical gains, stable image)."),
      scHpf (p.getValueTreeState(), pid::scHpf, "SC HPF", c::metalLight, "High-pass filter of the detection signal (keeps rumble from opening the gate)."),
      scLpf (p.getValueTreeState(), pid::scLpf, "SC LPF", c::metalLight, "Low-pass filter of the detection signal."),
      lookahead (p.getValueTreeState(), pid::lookahead, "Lookahead", c::gate, "Gate and expander lookahead (adds latency; opening happens before the onset)."),
      floorValue (p.getValueTreeState(), pid::floorValue, "Manual Floor", c::floorTrack, "Noise floor used when Floor Mode is Manual."),
      gateFloor (p.getValueTreeState(), pid::gateFloor, "Gate Floor", c::gate,
                 "Residual-noise target: the gate attenuates noise only down to this level (Off = full range)."),
      expAdaptiveRelease (p.getValueTreeState(), pid::expAdaptiveRelease, "Adapt Rel", c::expander, "Lengthens the expander release on coherent tails."),
      scSource (p.getValueTreeState(), pid::scSource, "SC Source", "Internal input or external sidechain bus (when the host provides one)."),
      coordination (p.getValueTreeState(), pid::coordination, "Coordination",
                    "Coordinated: the deeper of gate and expander attenuation applies and tails relieve both. Serial: attenuations add."),
      floorMode (p.getValueTreeState(), pid::floorMode, "Floor Mode", "Auto: tracked (frozen during signal). Hold: frozen. Manual: the Manual Floor value."),
      gateDetector (p.getValueTreeState(), pid::gateDetector, "Gate Detector", "Peak, RMS, or Hybrid (opens on peak, closes on a slow peak that rides through waveform valleys)."),
      expDetector (p.getValueTreeState(), pid::expDetector, "Exp Detector", "Peak, RMS, or Hybrid (max of RMS and peak - 6 dB)."),
      scListen (p.getValueTreeState(), pid::scListen, "SC LISTEN", "Listen to the filtered detection signal."),
      bypass (p.getValueTreeState(), pid::bypass, "BYPASS", "Click-free bypass (20 ms crossfade, latency kept).")
{
    gatePanel.setColumns (4);
    for (juce::Component* k : std::initializer_list<juce::Component*> { &gateThreshold, &gateRange, &gateAttack, &gateHold,
                                                                         &gateRelease, &gateHysteresis, &gatePreserve, &gateBreath })
        gatePanel.addCell (*k);
    expanderPanel.setColumns (4);
    for (juce::Component* k : std::initializer_list<juce::Component*> { &expThreshold, &expRatio, &expKnee, &expRange,
                                                                         &expAttack, &expRelease, &expFloorOffset, &expCharacter })
        expanderPanel.addCell (*k);
    limiterPanel.setColumns (5);
    for (juce::Component* k : std::initializer_list<juce::Component*> { &limCeiling, &limInput, &limLookahead, &limRelease, &limLink,
                                                                         &limThreshold, &limSoftClip, &limTransient, &limTruePeak, &limOversampling })
        limiterPanel.addCell (*k);

    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &modeSelector, &presetBar, &inputMeter, &outputMeter, &grMeter, &dynamicsView, &measurementPanel, &engineStatus,
             &gatePanel, &expanderPanel, &limiterPanel, &inputGain, &outputGain, &stereoLink, &scHpf, &scLpf, &lookahead,
             &floorValue, &gateFloor, &expAdaptiveRelease, &scSource, &coordination, &floorMode, &gateDetector, &expDetector,
             &scListen, &bypass, &autoAmountSlider, &autoAmountLabel, &undoButton, &redoButton, &compareButton, &autoButton,
             &recommendButton, &advancedButton, &engineeringButton })
        addAndMakeVisible (comp);
    measurementPanel.setVisible (false);

    undoButton.setTooltip ("Undo the last parameter change");
    redoButton.setTooltip ("Redo");
    undoButton.onClick = [this] { processor.getUndoManager().undo(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); };
    compareButton.setClickingTogglesState (false);
    compareButton.setTooltip ("A/B comparison: switches between two complete settings (slot A and slot B)");
    compareButton.onClick = [this] {
        processor.toggleComparison();
        compareButton.setButtonText (processor.isComparingB() ? "B" : "A");
        compareButton.setToggleState (processor.isComparingB(), juce::dontSendNotification);
    };
    compareButton.setButtonText ("A");

    auto& autoCtl = p.getAutoController();
    autoButton.setClickingTogglesState (true);
    autoButton.setToggleState (autoCtl.isEnabled(), juce::dontSendNotification);
    autoButton.setColour (juce::TextButton::buttonOnColourId, c::floorTrack);
    autoButton.setTooltip ("AUTO: measures noise floor, program level, peak distribution and transient density, then places "
                           "the gate threshold/range, expander floor offset/range and limiter drive relative to them, with "
                           "hysteresis. Any control you move yourself is left alone.");
    autoButton.onClick = [this] { processor.getAutoController().setEnabled (autoButton.getToggleState()); };
    recommendButton.setTooltip ("Apply the recommended settings now (also clears manual overrides of AUTO).");
    recommendButton.onClick = [this] { processor.getAutoController().resetToRecommended(); };

    autoAmountLabel.setText ("AUTO AMOUNT", juce::dontSendNotification);
    autoAmountLabel.setJustificationType (juce::Justification::centred);
    autoAmountSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    autoAmountSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    autoAmountSlider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    autoAmountSlider.setRange (0.0, 100.0, 1.0);
    autoAmountSlider.setTextValueSuffix (" %");
    autoAmountSlider.setValue (autoCtl.getAmount() * 100.0, juce::dontSendNotification);
    autoAmountSlider.setDoubleClickReturnValue (true, 100.0);
    autoAmountSlider.setColour (juce::Slider::rotarySliderFillColourId, c::floorTrack);
    autoAmountSlider.setTooltip ("How far AUTO moves from the mode's suggested values towards its recommendation.");
    autoAmountSlider.setTitle ("Auto amount");
    autoAmountSlider.onValueChange = [this] { processor.getAutoController().setAmount ((float) autoAmountSlider.getValue() / 100.0f); };

    // After the children exist, so that every child (e.g. slider text boxes) is rebuilt with it.
    setLookAndFeel (&lookAndFeel);

    advancedButton.setClickingTogglesState (true);
    advancedButton.setToggleState (true, juce::dontSendNotification);
    advancedButton.setTooltip ("Show or hide the advanced controls.");
    advancedButton.onClick = [this] { setAdvancedVisible (advancedButton.getToggleState()); };
    engineeringButton.setClickingTogglesState (true);
    engineeringButton.setTooltip ("Engineering view: live measurements of the ZSCA engines (floor, confidence, gate state, "
                                  "true peak, ceiling verification, latency).");
    engineeringButton.onClick = [this] { setEngineeringView (engineeringButton.getToggleState()); };

    setResizable (true, true);
    setResizeLimits (960, 640, 2400, 1600);
    setSize (1200, 800);
    startTimerHz (50);
}

ZygoteGateEditor::~ZygoteGateEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

float ZygoteGateEditor::param (const char* id) const
{
    auto* v = processor.getValueTreeState().getRawParameterValue (id);
    return v != nullptr ? v->load() : 0.0f;
}

void ZygoteGateEditor::setAdvancedVisible (bool visible)
{
    advancedVisible = visible;
    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &stereoLink, &scSource, &scHpf, &scLpf, &scListen, &lookahead, &coordination, &floorMode, &floorValue,
             &gateDetector, &gateFloor, &expDetector, &expAdaptiveRelease, &autoAmountSlider, &autoAmountLabel })
        comp->setVisible (visible);
    resized();
}

void ZygoteGateEditor::setEngineeringView (bool on)
{
    engineering = on;
    engineeringButton.setToggleState (on, juce::dontSendNotification);
    dynamicsView.setVisible (! on);
    measurementPanel.setVisible (on);
}

void ZygoteGateEditor::paint (juce::Graphics& g)
{
    g.fillAll (c::background);
    juce::ColourGradient vignette (juce::Colour (0xff1b1e23), (float) getWidth() * 0.5f, 0.0f,
                                   c::background, (float) getWidth() * 0.5f, (float) getHeight(), false);
    g.setGradientFill (vignette);
    g.fillRect (getLocalBounds());

    auto h = headerArea.toFloat();
    g.setColour (c::textPrimary);
    g.setFont (ui::displayFont (h.getHeight() * 0.46f));
    g.drawText ("ZYGOTE GATE", h.withTrimmedLeft (18.0f), juce::Justification::centredLeft);
    const float titleW = juce::GlyphArrangement::getStringWidth (ui::displayFont (h.getHeight() * 0.46f), "ZYGOTE GATE");
    g.setColour (c::textMuted);
    g.setFont (ui::font (h.getHeight() * 0.20f, true));
    g.drawFittedText (juce::String (juce::CharPointer_UTF8 ("GATE  \xc2\xb7  EXPANDER  \xc2\xb7  LIMITER  \xc2\xb7  ZSCA")),
                      h.withTrimmedLeft (30.0f + titleW).withWidth (230.0f).toNearestInt(), juce::Justification::centredLeft, 1);
    g.setColour (c::panelEdge);
    g.drawHorizontalLine (headerArea.getBottom(), 0.0f, (float) getWidth());
}

void ZygoteGateEditor::resized()
{
    auto r = getLocalBounds();
    const float sy = juce::jmin ((float) getHeight() / 800.0f, (float) getWidth() / 1200.0f);
    auto px = [sy] (float v) { return juce::roundToInt (v * sy); };

    headerArea = r.removeFromTop (px (56.0f));
    {
        auto h = headerArea.reduced (px (14.0f), px (12.0f));
        bypass.setBounds (h.removeFromRight (px (106.0f)));
        h.removeFromRight (px (10.0f));
        compareButton.setBounds (h.removeFromRight (px (48.0f)));
        h.removeFromRight (px (8.0f));
        redoButton.setBounds (h.removeFromRight (px (58.0f)));
        h.removeFromRight (px (4.0f));
        undoButton.setBounds (h.removeFromRight (px (58.0f)));
        h.removeFromRight (px (10.0f));
        presetBar.setBounds (h.removeFromRight (juce::jmin (px (440.0f), h.getWidth() - px (420.0f))).reduced (0, px (1.0f)));
    }

    r.reduce (px (14.0f), px (10.0f));
    {
        auto row = r.removeFromTop (px (34.0f));
        recommendButton.setBounds (row.removeFromRight (px (170.0f)));
        row.removeFromRight (px (6.0f));
        autoButton.setBounds (row.removeFromRight (px (78.0f)));
        row.removeFromRight (px (14.0f));
        modeSelector.setBounds (row);
    }
    r.removeFromTop (px (10.0f));

    // Bottom: advanced toggle row, advanced strip, module panels.
    auto toggles = r.removeFromBottom (px (24.0f));
    advancedButton.setBounds (toggles.withSizeKeepingCentre (px (130.0f), toggles.getHeight()));
    engineeringButton.setBounds (toggles.removeFromRight (px (170.0f)));
    if (advancedVisible)
    {
        auto adv = r.removeFromBottom (px (96.0f));
        r.removeFromBottom (px (6.0f));
        juce::Component* cells[] = { &stereoLink, &scSource, &scHpf, &scLpf, &scListen, &lookahead, &coordination, &floorMode,
                                     &floorValue, &gateDetector, &gateFloor, &expDetector, &expAdaptiveRelease, nullptr };
        const int n = (int) std::size (cells);
        // Combo boxes get more width than knobs so that their texts are not truncated.
        auto weight = [this] (const juce::Component* comp) {
            return (comp == &scSource || comp == &coordination || comp == &floorMode || comp == &gateDetector
                    || comp == &expDetector) ? 1.45f : (comp == &scListen ? 1.4f : 1.0f);
        };
        float total = 0.0f;
        for (auto* comp : cells)
            total += weight (comp);
        float x = (float) adv.getX();
        for (int i = 0; i < n; ++i)
        {
            const float w = (float) adv.getWidth() * weight (cells[i]) / total;
            const juce::Rectangle<int> cell (juce::roundToInt (x), adv.getY(), juce::roundToInt (x + w) - juce::roundToInt (x), adv.getHeight());
            x += w;
            if (cells[i] == &scListen)
            {
                cells[i]->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 4, px (24.0f)));
                continue;
            }
            if (cells[i] != nullptr)
            {
                cells[i]->setBounds (cell);
                continue;
            }
            auto c2 = cell;
            autoAmountLabel.setBounds (c2.removeFromTop (juce::jlimit (14, 20, c2.getHeight() / 7)));
            autoAmountSlider.setBounds (c2);
        }
    }
    r.removeFromBottom (px (6.0f));
    {
        auto modules = r.removeFromBottom (px (232.0f));
        const int unit = modules.getWidth() / 13;
        gatePanel.setBounds (modules.removeFromLeft (unit * 4).withTrimmedRight (px (4.0f)));
        expanderPanel.setBounds (modules.removeFromLeft (unit * 4).withTrimmedRight (px (4.0f)).withTrimmedLeft (px (2.0f)));
        limiterPanel.setBounds (modules.withTrimmedLeft (px (2.0f)));
    }
    r.removeFromBottom (px (8.0f));

    // Meters left and right, dynamics view in the centre.
    auto left = r.removeFromLeft (px (82.0f));
    inputGain.setBounds (left.removeFromBottom (px (92.0f)));
    inputMeter.setBounds (left.reduced (0, px (2.0f)));
    r.removeFromLeft (px (10.0f));

    auto right = r.removeFromRight (px (146.0f));
    outputGain.setBounds (right.removeFromBottom (px (92.0f)).withTrimmedLeft (px (40.0f)));
    grMeter.setBounds (right.removeFromLeft (px (60.0f)).reduced (0, px (2.0f)));
    outputMeter.setBounds (right.reduced (0, px (2.0f)));
    r.removeFromRight (px (10.0f));

    engineStatus.setBounds (r.removeFromBottom (px (30.0f)));
    r.removeFromBottom (px (8.0f));
    dynamicsView.setBounds (r);
    measurementPanel.setBounds (r);
}

void ZygoteGateEditor::refreshFromProcessor()
{
    auto& m = const_cast<MeterState&> (processor.getMeters());
    constexpr float dt = 1.0f / 50.0f;
    const int chs = m.numChannels.load (std::memory_order_relaxed);

    const float inL = MeterState::take (m.inputPeak[0]), inR = MeterState::take (m.inputPeak[1]);
    const float outL = MeterState::take (m.outputPeak[0]), outR = MeterState::take (m.outputPeak[1]);
    const float tp = MeterState::take (m.outputTruePeak);
    const float tpDb = ui::gainToDb (tp);
    if (tpDb >= truePeakHoldDb || --truePeakHoldTicks <= 0)
    {
        truePeakHoldDb = tpDb;
        truePeakHoldTicks = 75;
    }
    inputMeter.push (inL, inR, chs, dt);
    outputMeter.setReadout ("TP " + (truePeakHoldDb > -119.0f ? juce::String (truePeakHoldDb, 1) : juce::String ("--")));
    outputMeter.push (outL, outR, chs, dt);

    const float gateGr = MeterState::take (m.gateGr), expGr = MeterState::take (m.expanderGr);
    const float downGr = MeterState::take (m.downwardGr), limGr = MeterState::take (m.limiterGr);
    grMeter.push (downGr + limGr, 0.0f, 1, dt);

    const bool gateOn = param (pid::gateOn) >= 0.5f, expOn = param (pid::expOn) >= 0.5f, limOn = param (pid::limOn) >= 0.5f;
    const float floorDb = m.floorDb.load (std::memory_order_relaxed);
    ui::DynamicsView::Frame f;
    f.inDb = ui::gainToDb (juce::jmax (inL, inR));
    f.outDb = ui::gainToDb (juce::jmax (outL, outR));
    f.gateGr = gateGr;
    f.expanderGr = expGr;
    f.downwardGr = downGr;
    f.limiterGr = limGr;
    f.floorDb = floorDb;
    f.gateState = m.gateState.load (std::memory_order_relaxed);
    dynamicsView.push (f);

    ui::DynamicsView::Lines lines;
    lines.gateOpenDb = param (pid::gateThreshold);
    lines.gateCloseDb = lines.gateOpenDb - param (pid::gateHysteresis);
    const auto character = (dsp::ExpanderCharacter) juce::roundToInt (param (pid::expCharacter));
    lines.expanderDb = character == dsp::ExpanderCharacter::Adaptive ? floorDb + param (pid::expFloorOffset) : param (pid::expThreshold);
    lines.ceilingDb = param (pid::limCeiling);
    lines.gateOn = gateOn;
    lines.expanderOn = expOn;
    lines.limiterOn = limOn;
    dynamicsView.setLines (lines);
    if (dynamicsView.isVisible())
        dynamicsView.repaint();

    ui::EngineStatus::State s;
    s.gateState = f.gateState;
    s.holdProgress = m.holdProgress.load (std::memory_order_relaxed);
    s.gateOn = gateOn;
    s.expanderOn = expOn;
    s.limiterOn = limOn;
    s.expanderGr = expGr;
    s.limiterGr = limGr;
    s.tail = m.tail.load (std::memory_order_relaxed);
    s.floorDb = floorDb;
    s.floorConfidence = m.floorConfidence.load (std::memory_order_relaxed);
    s.truePeakDb = truePeakHoldDb;
    auto& autoCtl = processor.getAutoController();
    s.autoText = autoCtl.getStatusText();
    if (autoButton.getToggleState() != autoCtl.isEnabled())
        autoButton.setToggleState (autoCtl.isEnabled(), juce::dontSendNotification);
    engineStatus.setState (s);

    if (engineering)
    {
        ui::MeasurementPanel::Values v;
        v.floorDb = floorDb;
        v.floorConfidence = s.floorConfidence;
        v.programDb = m.programLevelDb.load (std::memory_order_relaxed);
        v.tail = s.tail;
        v.transientness = MeterState::take (m.transientness);
        v.gateState = f.gateState;
        v.latencySamples = processor.getLatencySamples();
        v.sampleRate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
        v.inputRmsDb = m.inputRmsDb.load (std::memory_order_relaxed);
        v.outputRmsDb = m.outputRmsDb.load (std::memory_order_relaxed);
        v.outputPeakDb = f.outDb;
        v.outputTruePeakDb = tpDb;
        v.gateGr = gateGr;
        v.expanderGr = expGr;
        v.limiterGr = limGr;
        v.safetyClamps = m.safetyClamps.load (std::memory_order_relaxed);
        v.ceilingOvers = m.ceilingOvers.load (std::memory_order_relaxed);
        v.gateOpenDb = m.gateOpenDb.load (std::memory_order_relaxed);
        v.expanderLevelDb = m.expanderLevelDb.load (std::memory_order_relaxed);
        measurementPanel.setValues (v);
    }

    const bool adaptive = character == dsp::ExpanderCharacter::Adaptive;
    const bool custom = character == dsp::ExpanderCharacter::Custom;
    expThreshold.setEnabled (! adaptive);
    expRatio.setEnabled (custom);
    expKnee.setEnabled (custom);
    expFloorOffset.setEnabled (adaptive);

    ++refreshCounter;
    if (refreshCounter % 10 == 0)
        presetBar.update();
    if (refreshCounter % 25 == 0)
    {
        auto& um = processor.getUndoManager();
        um.beginNewTransaction(); // groups changes made within ~0.5 s into one undo step
        undoButton.setEnabled (um.canUndo());
        redoButton.setEnabled (um.canRedo());
    }
}

} // namespace zygote
