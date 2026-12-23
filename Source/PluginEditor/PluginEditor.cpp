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
    using ui::Role;

    /** User preferences shared by every instance (Documents/ZYGOTE GATE/settings.xml). */
    std::unique_ptr<juce::PropertiesFile> openSettings()
    {
        juce::PropertiesFile::Options o;
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        const auto file = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ZYGOTE GATE").getChildFile ("settings.xml");
        return std::make_unique<juce::PropertiesFile> (file, o);
    }

    constexpr float kBaseW = 1280.0f, kBaseH = 930.0f; // 860 up to v0.3; the strip of the neural gate takes the difference
    constexpr float kTargets[] = { -23.0f, -16.0f, -14.0f };
    constexpr float kSpans[] = { 2.0f, 5.0f, 10.0f, 20.0f, 40.0f };
} // namespace

ZygoteGateEditor::ZygoteGateEditor (ZygoteGateProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      modeSelector (p.getValueTreeState(), pid::mode,
                    [this] (int m) { params::applyModeDefaults (processor.getValueTreeState(), (dsp::ZscaMode) m); }),
      presetBar (p.getPresetManager(), p.getValueTreeState(), [this] { processor.resetToDefaults(); }),
      neuralStrip (p.getValueTreeState()),
      gatePanel (p.getValueTreeState(), pid::gateOn, "Gate", Role::Gate,
                 "Switch the gate on or off (click-free). When off it is exactly neutral."),
      expanderPanel (p.getValueTreeState(), pid::expOn, "Expander", Role::Expander,
                     "Switch the expander on or off (click-free). When off it is exactly neutral."),
      limiterPanel (p.getValueTreeState(), pid::limOn, "Limiter", Role::Limiter,
                    "Switch the peak limiter on or off (click-free). Latency stays constant."),
      gateThreshold (p.getValueTreeState(), pid::gateThreshold, "Threshold", Role::Gate, "Level above which the gate opens (dBFS on the detector). Drag the cyan line in the history view to move it."),
      gateRange (p.getValueTreeState(), pid::gateRange, "Range", Role::Gate, "Attenuation while closed (Duck: attenuation while the key is above the threshold). Maximum = full mute."),
      gateAttack (p.getValueTreeState(), pid::gateAttack, "Attack", Role::Gate, "Time of the opening ramp (S-shaped). Lookahead lets fast attacks stay click-free."),
      gateHold (p.getValueTreeState(), pid::gateHold, "Hold", Role::Gate, "Minimum time the gate stays open after the level falls below the close threshold."),
      gateRelease (p.getValueTreeState(), pid::gateRelease, "Release", Role::Gate, "Time of the closing ramp over the whole range (linear in dB)."),
      gateHysteresis (p.getValueTreeState(), pid::gateHysteresis, "Hysteresis", Role::Gate, "Close threshold = threshold - hysteresis. Prevents chatter."),
      gatePreserve (p.getValueTreeState(), pid::gatePreserve, "Preserve", Role::Tail,
                    "Vocal Tail Preservation: follows coherent decays down towards the noise floor, bridges the speaker's "
                    "typical inter-word gaps and keeps weak final consonants (high-frequency onsets re-open the gate). 0 % = classic gate."),
      gateBreath (p.getValueTreeState(), pid::gateBreath, "Breath", Role::Tail,
                  "Keeps breath-like content (noise-like spectrum clearly above the floor) at a reduced depth instead of the full range. "
                  "Noise in pauses and soft voiced sounds get no relief."),
      gateOffset (p.getValueTreeState(), pid::gateOffset, "Offset", Role::Floor,
                  "Adaptive threshold: the open threshold sits this far above the tracked noise floor."),
      gateVoice (p.getValueTreeState(), pid::gateVoice, "Voice", Role::Tail,
                 "Voice Focus: the gate listens for voicing (periodic content in the voice band). Voiced syllables below the "
                 "threshold still open it (up to 12 dB lower), while noises away from any voicing (clicks, bumps, rustle) need "
                 "up to 18 dB more. 0 % = level only. Whispers have no voicing: keep it low for whispered speech."),
      gateFunction (p.getValueTreeState(), pid::gateFunction, "Function",
                    "Gate: attenuates below the threshold. Duck: attenuates by the range while the key (usually the external "
                    "sidechain) is above the threshold."),
      gateThreshMode (p.getValueTreeState(), pid::gateThreshMode, "Threshold",
                      "Absolute: the Threshold knob in dBFS. Adaptive: the threshold follows the tracked noise floor plus the Offset."),
      expThreshold (p.getValueTreeState(), pid::expThreshold, "Threshold", Role::Expander, "Below this level the expander attenuates (above it, in upward mode, it boosts)."),
      expRatio (p.getValueTreeState(), pid::expRatio, "Ratio", Role::Expander, "Expansion ratio (Custom character; upward: 1-4:1)."),
      expKnee (p.getValueTreeState(), pid::expKnee, "Knee", Role::Expander, "Width of the soft knee around the threshold (Custom character)."),
      expRange (p.getValueTreeState(), pid::expRange, "Range", Role::Expander, "Maximum attenuation (upward: maximum boost, at most 12 dB)."),
      expAttack (p.getValueTreeState(), pid::expAttack, "Attack", Role::Expander, "Gain recovery time when the level rises (upward: boost rise)."),
      expRelease (p.getValueTreeState(), pid::expRelease, "Release", Role::Expander, "Gain decrease time when the level falls (lengthened on tails by Adaptive Release)."),
      expFloorOffset (p.getValueTreeState(), pid::expFloorOffset, "Floor", Role::Floor,
                      "Dynamic Floor Management (Adaptive character): threshold placed this far above the tracked noise floor."),
      expCharacter (p.getValueTreeState(), pid::expCharacter, "Character",
                    "Custom: ratio/knee as set. Gentle, Moderate, Aggressive: fixed curves. Adaptive: downward threshold and "
                    "ratio follow the tracked noise floor (upward: threshold at the learned program level)."),
      expMode (p.getValueTreeState(), pid::expMode, "Direction",
               "Downward: attenuates below the threshold. Upward: boosts above it (dynamics restoration), up to 12 dB."),
      limCeiling (p.getValueTreeState(), pid::limCeiling, "Ceiling", Role::Limiter, "Maximum output peak (sample peak, or true peak when True Peak is on). Drag the amber line in the history view to move it."),
      limInput (p.getValueTreeState(), pid::limInput, "Input", Role::Limiter, "Drive into the limiter."),
      limLookahead (p.getValueTreeState(), pid::limLookahead, "Lookahead", Role::Limiter, "Attack window of the limiter (adds latency; in Compact and Compact TP shared with the gate lookahead)."),
      limRelease (p.getValueTreeState(), pid::limRelease, "Release", Role::Limiter, "Base release time; Transient awareness speeds it up for short peaks and slows it for sustained limiting."),
      limLink (p.getValueTreeState(), pid::limLink, "Link", Role::Limiter, "Stereo link of the limiter. Partial link never raises a channel above its own safe gain."),
      limThreshold (p.getValueTreeState(), pid::limThreshold, "Threshold", Role::Limiter, "Start of soft limiting below the ceiling (equal to the ceiling = hard limiting)."),
      limSoftClip (p.getValueTreeState(), pid::limSoftClip, "Soft Clip", Role::Limiter, "Pre-limiter soft clipper (oversampled, anti-aliased). The ceiling is always enforced by the limiter after it."),
      limTransient (p.getValueTreeState(), pid::limTransient, "Transient", Role::Limiter,
                    "Transient-Aware Limiting: shorter attack window and faster release for short high-crest peaks, slower release "
                    "for sustained limiting. The ceiling guarantee is unaffected."),
      limTruePeak (p.getValueTreeState(), pid::limTruePeak, "TRUE PEAK", "Limit inter-sample (true) peaks in Standard mode (Compact TP always limits true peaks; Compact and Zero limit sample peaks)."),
      limTpGuard (p.getValueTreeState(), pid::limTpGuard, "GUARD",
                  "True-peak band guard: flat to 20.45 kHz, removes the content near Nyquist that no short filter can interpolate, so "
                  "broadband material stays within a few hundredths of a dB of the ceiling. Off: the true-peak chain covers the "
                  "whole band, as in v0.2 (more latency above 44.1 kHz)."),
      limOversampling (p.getValueTreeState(), pid::limOversampling, "Oversampling", "True-peak detection and soft-clip oversampling factor (changes latency)."),
      limReleaseStyle (p.getValueTreeState(), pid::limReleaseStyle, "Release Style",
                       "Mode: the operating mode's release. Clean: low distortion. Smooth: slow, no pumping. Punchy: fast recovery. Dense: loud."),
      inputGain (p.getValueTreeState(), pid::inputGain, "Input", Role::Neutral, "Gain before all processing (moves the signal relative to every threshold)."),
      outputGain (p.getValueTreeState(), pid::outputGain, "Output", Role::Neutral,
                  "Final gain. With Safe Output on (default) positive gain goes in front of the limiter, so the ceiling holds."),
      stereoLink (p.getValueTreeState(), pid::stereoLink, "Link", Role::Neutral, "Link of the gate and expander detectors between channels (100 % = identical gains, stable image)."),
      scHpf (p.getValueTreeState(), pid::scHpf, "SC HPF", Role::Neutral, "High-pass filter of the detection signal (keeps rumble from opening the gate)."),
      scLpf (p.getValueTreeState(), pid::scLpf, "SC LPF", Role::Neutral, "Low-pass filter of the detection signal."),
      scBellFreq (p.getValueTreeState(), pid::scBellFreq, "Key EQ", Role::Neutral, "Key EQ: centre frequency of the peaking filter on the detection signal."),
      scBellGain (p.getValueTreeState(), pid::scBellGain, "EQ Gain", Role::Neutral, "Key EQ gain (0 dB = off): boost what should open the gate, cut what should not."),
      scBellQ (p.getValueTreeState(), pid::scBellQ, "EQ Q", Role::Neutral, "Key EQ bandwidth (Q)."),
      lookahead (p.getValueTreeState(), pid::lookahead, "Lookahead", Role::Gate, "Gate and expander lookahead (adds latency; opening happens before the onset)."),
      floorValue (p.getValueTreeState(), pid::floorValue, "Manual Floor", Role::Floor, "Noise floor used when Floor Mode is Manual."),
      gateFloor (p.getValueTreeState(), pid::gateFloor, "Gate Floor", Role::Gate,
                 "Residual-noise target: the gate attenuates noise only down to this level (Off = full range)."),
      expAdaptiveRelease (p.getValueTreeState(), pid::expAdaptiveRelease, "Adapt Rel", Role::Expander, "Lengthens the expander release on coherent tails."),
      scSource (p.getValueTreeState(), pid::scSource, "SC Source", "Internal input or external sidechain bus (when the host provides one)."),
      stereoMode (p.getValueTreeState(), pid::stereoMode, "Stereo", "L/R: left and right detection. M/S: mid and side detected and gated separately (stereo only)."),
      coordination (p.getValueTreeState(), pid::coordination, "Coordination",
                    "Coordinated: the deeper of gate and expander attenuation applies and tails relieve both. Serial: attenuations add."),
      floorMode (p.getValueTreeState(), pid::floorMode, "Floor Mode", "Auto: tracked (frozen during signal). Hold: frozen. Manual: the Manual Floor value."),
      gateDetector (p.getValueTreeState(), pid::gateDetector, "Gate Detector", "Peak, RMS, or Hybrid (opens on peak, closes on a slow peak that rides through waveform valleys)."),
      expDetector (p.getValueTreeState(), pid::expDetector, "Exp Detector", "Peak, RMS, or Hybrid (max of RMS and peak - 6 dB)."),
      latencyMode (p.getValueTreeState(), pid::latencyMode, "Latency",
                   "Standard: lookahead + limiter latency. Compact: the sample-peak limiter shares the gate lookahead. "
                   "Compact TP: the true-peak limiter shares the gate lookahead (3 ms at 48 kHz with 1.5 ms lookahead). Zero: no lookahead, sample peak, 0 samples."),
      scListen (p.getValueTreeState(), pid::scListen, "SC LISTEN", "Listen to the filtered detection signal."),
      bypass (p.getValueTreeState(), pid::bypass, "BYPASS", "Click-free bypass (20 ms crossfade, latency kept)."),
      fixedLatency (p.getValueTreeState(), pid::fixedLatency, "FIXED",
                    "Fixed latency: always report the largest possible latency, so changing lookahead, oversampling or latency "
                    "mode never makes the host re-align the session."),
      outputSafe (p.getValueTreeState(), pid::outputSafe, "SAFE OUTPUT",
                  "Ceiling-safe output: positive output gain is applied in front of the limiter, so the ceiling always holds."),
      loudnessMatch (p.getValueTreeState(), pid::loudnessMatch, "MATCH",
                     "Loudness-matched bypass: the bypassed signal plays at the processed loudness (gated, last 10 s), "
                     "so the comparison is not fooled by level.")
{
    processor.setMeteringActive (true);
    gatePanel.setColumns (6);
    for (juce::Component* k : std::initializer_list<juce::Component*> { &gateThreshold, &gateRange, &gateAttack, &gateHold, &gateRelease,
                                                                         &gateHysteresis, &gatePreserve, &gateBreath, &gateOffset, &gateVoice,
                                                                         &gateModes })
        gatePanel.addCell (*k);
    expanderPanel.setColumns (4);
    for (juce::Component* k : std::initializer_list<juce::Component*> { &expThreshold, &expRatio, &expKnee, &expRange,
                                                                         &expAttack, &expRelease, &expFloorOffset, &expModes })
        expanderPanel.addCell (*k);
    limiterPanel.setColumns (5);
    for (juce::Component* k : std::initializer_list<juce::Component*> { &limCeiling, &limInput, &limLookahead, &limRelease, &limLink,
                                                                         &limThreshold, &limSoftClip, &limTransient, &limTp, &limOsStyle })
        limiterPanel.addCell (*k);

    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &modeSelector, &presetBar, &inputMeter, &outputMeter, &grMeter, &loudnessView, &dynamicsView, &transferCurves,
             &measurementPanel, &engineStatus, &neuralStrip, &gatePanel, &expanderPanel, &limiterPanel, &inputGain, &outputGain,
             &scSourceStereo, &stereoLink, &scHpf, &scLpf, &scBellFreq, &scBellGain, &scBellQ, &scListen, &detectors, &lookahead,
             &floorCoord, &floorValue, &gateFloor, &expAdaptiveRelease, &latencyStack, &outputSafe, &autoAmountSlider,
             &autoAmountLabel, &bypass, &loudnessMatch, &deltaBox, &undoButton, &redoButton, &compareButton, &morphSlider, &autoButton,
             &recommendButton, &advancedButton, &paletteButton, &historyTab, &curvesTab, &engineeringTab, &zoomBox, &freezeButton,
             &lufsTargetBox, &lufsResetButton })
        addAndMakeVisible (comp);
    transferCurves.setVisible (false);
    measurementPanel.setVisible (false);

    // Delta listen (monitoring; not stored in presets)
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p.getValueTreeState().getParameter (pid::deltaListen)))
        for (int i = 0; i < choice->choices.size(); ++i)
            deltaBox.addItem ("DELTA: " + choice->choices[i].toUpperCase(), i + 1);
    deltaBox.setTooltip ("Delta listen: hear what the gate and expander remove, what the limiter removes, or everything (time-aligned).");
    deltaBox.setTitle ("Delta listen");
    deltaAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.getValueTreeState(), pid::deltaListen, deltaBox);

    undoButton.setTooltip ("Undo the last parameter change (Ctrl+Z)");
    redoButton.setTooltip ("Redo (Ctrl+Y)");
    undoButton.onClick = [this] { processor.getUndoManager().undo(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); };
    compareButton.setClickingTogglesState (false);
    compareButton.setTooltip ("A/B comparison: switches between two complete settings (slot A and slot B)");
    compareButton.onClick = [this] {
        processor.toggleComparison();
        compareButton.setButtonText (processor.isComparingB() ? "B" : "A");
        compareButton.setToggleState (processor.isComparingB(), juce::dontSendNotification);
        morphSlider.setValue (processor.getMorph() * 100.0, juce::dontSendNotification);
    };
    compareButton.setButtonText ("A");

    morphSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    morphSlider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    morphSlider.setRange (0.0, 100.0, 0.1);
    morphSlider.setValue (processor.getMorph() * 100.0, juce::dontSendNotification);
    morphSlider.setTitle ("A/B morph");
    morphSlider.setTooltip ("Morph between slot A (left) and slot B (right): continuous settings are interpolated, choices "
                            "and switches follow the nearer slot. Both slots stay intact; end at either side to edit that slot.");
    morphSlider.setWantsKeyboardFocus (true);
    morphSlider.onDragStart = [this] { processor.beginMorph(); };
    morphSlider.onDragEnd = [this] {
        processor.endMorph();
        compareButton.setButtonText (processor.isComparingB() ? "B" : "A");
        compareButton.setToggleState (processor.isComparingB(), juce::dontSendNotification);
    };
    morphSlider.onValueChange = [this] {
        const bool dragging = morphSlider.isMouseButtonDown();
        if (! dragging)
            processor.beginMorph(); // keyboard or double-click: one gesture per step
        processor.setMorph ((float) morphSlider.getValue() / 100.0f);
        if (! dragging)
        {
            processor.endMorph();
            compareButton.setButtonText (processor.isComparingB() ? "B" : "A");
            compareButton.setToggleState (processor.isComparingB(), juce::dontSendNotification);
        }
    };

    auto& autoCtl = p.getAutoController();
    autoButton.setClickingTogglesState (true);
    autoButton.setToggleState (autoCtl.isEnabled(), juce::dontSendNotification);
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
    autoAmountSlider.setTooltip ("How far AUTO moves from the mode's suggested values towards its recommendation.");
    autoAmountSlider.setTitle ("Auto amount");
    autoAmountSlider.setWantsKeyboardFocus (true);
    autoAmountSlider.onValueChange = [this] { processor.getAutoController().setAmount ((float) autoAmountSlider.getValue() / 100.0f); };

    // Centre view tabs, history zoom and freeze
    for (auto* tab : { &historyTab, &curvesTab, &engineeringTab })
    {
        tab->setClickingTogglesState (true);
        tab->setRadioGroupId (1001);
    }
    historyTab.setTooltip ("Scrolling history of levels, thresholds and gain reduction (drag the threshold lines)");
    curvesTab.setTooltip ("Static transfer curves of gate, expander and limiter with the current levels");
    engineeringTab.setTooltip ("Engineering view: live measurements of the ZSCA engines");
    historyTab.onClick = [this] { setCentreView (CentreView::History); };
    curvesTab.onClick = [this] { setCentreView (CentreView::Curves); };
    engineeringTab.onClick = [this] { setCentreView (CentreView::Engineering); };
    historyTab.setToggleState (true, juce::dontSendNotification);
    for (int i = 0; i < (int) std::size (kSpans); ++i)
        zoomBox.addItem (juce::String ((int) kSpans[i]) + " s", i + 1);
    zoomBox.setSelectedId (3, juce::dontSendNotification);
    dynamicsView.setSpanSeconds (kSpans[2]);
    zoomBox.setTooltip ("Time span of the history");
    zoomBox.setTitle ("History span");
    zoomBox.onChange = [this] { dynamicsView.setSpanSeconds (kSpans[juce::jlimit (0, (int) std::size (kSpans) - 1, zoomBox.getSelectedId() - 1)]); };
    freezeButton.setClickingTogglesState (true);
    freezeButton.setTooltip ("Freeze the history to inspect it");
    freezeButton.onClick = [this] { dynamicsView.setFrozen (freezeButton.getToggleState()); };
    dynamicsView.onLineDragged = [this] (ui::DynamicsView::Line line, float db, int phase) {
        const float floorDb = processor.getMeters().floorDb.load (std::memory_order_relaxed);
        if (line == ui::DynamicsView::Line::Gate)
        {
            if (param (pid::gateThreshMode) >= 0.5f)
                setParam (pid::gateOffset, db - floorDb, phase);
            else
                setParam (pid::gateThreshold, db, phase);
        }
        else if (line == ui::DynamicsView::Line::Expander)
        {
            if ((dsp::ExpanderCharacter) juce::roundToInt (param (pid::expCharacter)) == dsp::ExpanderCharacter::Adaptive)
                setParam (pid::expFloorOffset, db - floorDb, phase);
            else
                setParam (pid::expThreshold, db, phase);
        }
        else if (line == ui::DynamicsView::Line::Ceiling)
        {
            setParam (pid::limCeiling, db, phase);
        }
    };

    // Loudness target and reset
    for (int i = 0; i < (int) std::size (kTargets); ++i)
        lufsTargetBox.addItem (juce::String ((int) kTargets[i]) + " LUFS", i + 1);
    {
        const float t = p.getLoudnessTarget();
        int best = 2;
        for (int i = 0; i < (int) std::size (kTargets); ++i)
            if (std::abs (kTargets[i] - t) < 0.5f)
                best = i + 1;
        lufsTargetBox.setSelectedId (best, juce::dontSendNotification);
    }
    lufsTargetBox.setTooltip ("Delivery target shown on the loudness meter: -23 LUFS (EBU R128 broadcast), -16 LUFS (podcasts), "
                              "-14 LUFS (streaming platforms)");
    lufsTargetBox.setTitle ("Loudness target");
    lufsTargetBox.onChange = [this] {
        processor.setLoudnessTarget (kTargets[juce::jlimit (0, (int) std::size (kTargets) - 1, lufsTargetBox.getSelectedId() - 1)]);
    };
    lufsResetButton.setTooltip ("Restart the integrated loudness measurement");
    lufsResetButton.onClick = [this] { processor.resetLoudness(); };

    // Palette (a shared user preference)
    paletteButton.setClickingTogglesState (true);
    paletteButton.setTooltip ("Colour-blind-safe palette (Okabe & Ito): module and meter colours that stay distinct for "
                              "protanopia, deuteranopia and tritanopia. Shared by every instance.");
    {
        auto settings = openSettings();
        const bool cb = settings->getBoolValue ("colourBlindPalette", false);
        if (cb != ui::isColourBlindPalette())
            ui::applyPalette (cb);
        paletteButton.setToggleState (cb, juce::dontSendNotification);
        lookAndFeel.refreshColours();
    }
    paletteButton.onClick = [this] { setColourBlindPalette (paletteButton.getToggleState()); };

    // After the children exist, so that every child (e.g. slider text boxes) is rebuilt with it.
    setLookAndFeel (&lookAndFeel);
    refreshAccents (*this);
    autoButton.setColour (juce::TextButton::buttonOnColourId, c::floorTrack);
    autoAmountSlider.setColour (juce::Slider::rotarySliderFillColourId, c::floorTrack);
    morphSlider.setColour (juce::Slider::trackColourId, c::accent);
    morphSlider.setColour (juce::Slider::backgroundColourId, c::panelRaised);
    morphSlider.setColour (juce::Slider::thumbColourId, c::textPrimary);

    advancedButton.setClickingTogglesState (true);
    advancedButton.setToggleState (true, juce::dontSendNotification);
    advancedButton.setTooltip ("Show or hide the advanced controls.");
    advancedButton.onClick = [this] { setAdvancedVisible (advancedButton.getToggleState()); };

    setWantsKeyboardFocus (true);
    setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);
    setResizable (true, true);
    setResizeLimits (1160, 780, 2560, 1860);
    setSize ((int) kBaseW, (int) kBaseH);
    startTimerHz (50);
}

ZygoteGateEditor::~ZygoteGateEditor()
{
    processor.setMeteringActive (false);
    stopTimer();
    setLookAndFeel (nullptr);
}

float ZygoteGateEditor::param (const char* id) const
{
    auto* v = processor.getValueTreeState().getRawParameterValue (id);
    return v != nullptr ? v->load() : 0.0f;
}

void ZygoteGateEditor::setParam (const char* id, float value, int phase)
{
    if (auto* p = processor.getValueTreeState().getParameter (id))
    {
        if (phase == 0)
            p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (value)));
        if (phase == 2)
            p->endChangeGesture();
    }
}

void ZygoteGateEditor::refreshAccents (juce::Component& root)
{
    for (auto* child : root.getChildren())
    {
        if (auto* k = dynamic_cast<ui::Knob*> (child))
            k->refreshAccent();
        else if (auto* n = dynamic_cast<ui::NeuralStrip*> (child))
            n->refreshAccent();
        refreshAccents (*child);
    }
}

void ZygoteGateEditor::setColourBlindPalette (bool on, bool persist)
{
    ui::applyPalette (on);
    paletteButton.setToggleState (on, juce::dontSendNotification);
    if (persist)
    {
        auto settings = openSettings();
        settings->setValue ("colourBlindPalette", on);
        settings->saveIfNeeded();
    }
    lookAndFeel.refreshColours();
    refreshAccents (*this);
    autoButton.setColour (juce::TextButton::buttonOnColourId, c::floorTrack);
    autoAmountSlider.setColour (juce::Slider::rotarySliderFillColourId, c::floorTrack);
    morphSlider.setColour (juce::Slider::trackColourId, c::accent);
    sendLookAndFeelChange();
    repaint();
}

bool ZygoteGateEditor::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && key.getKeyCode() == 'Z' && ! mods.isShiftDown())
    {
        processor.getUndoManager().undo();
        return true;
    }
    if (mods.isCommandDown() && (key.getKeyCode() == 'Y' || (key.getKeyCode() == 'Z' && mods.isShiftDown())))
    {
        processor.getUndoManager().redo();
        return true;
    }
    return false;
}

void ZygoteGateEditor::setAdvancedVisible (bool visible)
{
    advancedVisible = visible;
    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &scSourceStereo, &stereoLink, &scHpf, &scLpf, &scBellFreq, &scBellGain, &scBellQ, &scListen, &detectors, &lookahead,
             &floorCoord, &floorValue, &gateFloor, &expAdaptiveRelease, &latencyStack, &outputSafe, &autoAmountSlider, &autoAmountLabel })
        comp->setVisible (visible);
    resized();
}

void ZygoteGateEditor::setCentreView (CentreView v)
{
    centreView = v;
    historyTab.setToggleState (v == CentreView::History, juce::dontSendNotification);
    curvesTab.setToggleState (v == CentreView::Curves, juce::dontSendNotification);
    engineeringTab.setToggleState (v == CentreView::Engineering, juce::dontSendNotification);
    dynamicsView.setVisible (v == CentreView::History);
    transferCurves.setVisible (v == CentreView::Curves);
    measurementPanel.setVisible (v == CentreView::Engineering);
    zoomBox.setVisible (v == CentreView::History);
    freezeButton.setVisible (v == CentreView::History);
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

void ZygoteGateEditor::layoutAdvancedRow (juce::Rectangle<int> row, std::initializer_list<juce::Component*> cells)
{
    // Stacked choice boxes get more width than knobs so that their texts are not truncated.
    auto weight = [this] (const juce::Component* comp) {
        if (comp == &scSourceStereo || comp == &detectors || comp == &floorCoord || comp == &latencyStack)
            return 1.55f;
        if (comp == &scListen || comp == &outputSafe)
            return 1.35f;
        return 1.0f;
    };
    float total = 0.0f;
    for (auto* comp : cells)
        total += weight (comp);
    float x = (float) row.getX();
    for (auto* comp : cells)
    {
        const float w = (float) row.getWidth() * weight (comp) / total;
        const juce::Rectangle<int> cell (juce::roundToInt (x), row.getY(), juce::roundToInt (x + w) - juce::roundToInt (x), row.getHeight());
        x += w;
        if (comp == &scListen || comp == &outputSafe)
        {
            comp->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 4, juce::jmin (26, cell.getHeight())));
        }
        else if (comp == &autoAmountSlider)
        {
            auto c2 = cell;
            autoAmountLabel.setBounds (c2.removeFromTop (juce::jlimit (14, 20, c2.getHeight() / 6)));
            autoAmountSlider.setBounds (c2);
        }
        else
        {
            comp->setBounds (cell);
        }
    }
}

void ZygoteGateEditor::resized()
{
    auto r = getLocalBounds();
    const float sy = juce::jmin ((float) getHeight() / kBaseH, (float) getWidth() / kBaseW);
    auto px = [sy] (float v) { return juce::roundToInt (v * sy); };

    headerArea = r.removeFromTop (px (56.0f));
    {
        auto h = headerArea.reduced (px (14.0f), px (12.0f));
        bypass.setBounds (h.removeFromRight (px (106.0f)));
        h.removeFromRight (px (8.0f));
        morphSlider.setBounds (h.removeFromRight (px (96.0f)));
        h.removeFromRight (px (4.0f));
        compareButton.setBounds (h.removeFromRight (px (48.0f)));
        h.removeFromRight (px (8.0f));
        redoButton.setBounds (h.removeFromRight (px (58.0f)));
        h.removeFromRight (px (4.0f));
        undoButton.setBounds (h.removeFromRight (px (58.0f)));
        h.removeFromRight (px (10.0f));
        presetBar.setBounds (h.removeFromRight (juce::jmin (px (420.0f), h.getWidth() - px (400.0f))).reduced (0, px (1.0f)));
    }

    r.reduce (px (14.0f), px (10.0f));
    {
        auto row = r.removeFromTop (px (34.0f));
        recommendButton.setBounds (row.removeFromRight (px (170.0f)));
        row.removeFromRight (px (6.0f));
        autoButton.setBounds (row.removeFromRight (px (78.0f)));
        row.removeFromRight (px (14.0f));
        deltaBox.setBounds (row.removeFromRight (px (156.0f)).reduced (0, px (3.0f)));
        row.removeFromRight (px (8.0f));
        loudnessMatch.setBounds (row.removeFromRight (px (92.0f)));
        row.removeFromRight (px (14.0f));
        modeSelector.setBounds (row);
    }
    r.removeFromTop (px (10.0f));

    // Bottom: toggle row, advanced strip (two rows), module panels.
    auto toggles = r.removeFromBottom (px (24.0f));
    advancedButton.setBounds (toggles.withSizeKeepingCentre (px (130.0f), toggles.getHeight()));
    paletteButton.setBounds (toggles.removeFromLeft (px (140.0f)));
    if (advancedVisible)
    {
        auto adv = r.removeFromBottom (px (164.0f));
        r.removeFromBottom (px (6.0f));
        auto row1 = adv.removeFromTop (adv.getHeight() / 2);
        layoutAdvancedRow (row1.reduced (0, px (2.0f)), { &scSourceStereo, &stereoLink, &scHpf, &scLpf, &scBellFreq, &scBellGain, &scBellQ,
                                                          &scListen, &detectors, &lookahead });
        layoutAdvancedRow (adv.reduced (0, px (2.0f)), { &floorCoord, &floorValue, &gateFloor, &expAdaptiveRelease, &latencyStack,
                                                         &outputSafe, &autoAmountSlider });
    }
    r.removeFromBottom (px (6.0f));
    {
        auto modules = r.removeFromBottom (px (232.0f));
        // widths in proportion to the columns (gate 6, expander 4, limiter 5), with a little more for the
        // expander, whose combo boxes hold the longest texts ("Downward", "Adaptive")
        const float w = (float) modules.getWidth();
        gatePanel.setBounds (modules.removeFromLeft ((int) (w * 5.65f / 15.0f)).withTrimmedRight (px (4.0f)));
        expanderPanel.setBounds (modules.removeFromLeft ((int) (w * 4.3f / 15.0f)).withTrimmedRight (px (4.0f)).withTrimmedLeft (px (2.0f)));
        limiterPanel.setBounds (modules.withTrimmedLeft (px (2.0f)));
    }
    r.removeFromBottom (px (8.0f));
    neuralStrip.setBounds (r.removeFromBottom (px (62.0f)));
    r.removeFromBottom (px (8.0f));

    // Meters left and right, centre view in the middle.
    auto left = r.removeFromLeft (px (82.0f));
    inputGain.setBounds (left.removeFromBottom (px (92.0f)));
    inputMeter.setBounds (left.reduced (0, px (2.0f)));
    r.removeFromLeft (px (10.0f));

    auto right = r.removeFromRight (px (236.0f));
    {
        auto bottom = right.removeFromBottom (px (92.0f));
        outputGain.setBounds (bottom.removeFromLeft (px (120.0f)));
        bottom.removeFromLeft (px (6.0f));
        lufsTargetBox.setBounds (bottom.removeFromTop (bottom.getHeight() / 2).reduced (0, px (8.0f)));
        lufsResetButton.setBounds (bottom.reduced (px (10.0f), px (8.0f)));
    }
    grMeter.setBounds (right.removeFromLeft (px (56.0f)).reduced (0, px (2.0f)));
    loudnessView.setBounds (right.removeFromRight (px (92.0f)).reduced (0, px (2.0f)));
    outputMeter.setBounds (right.reduced (0, px (2.0f)));
    r.removeFromRight (px (10.0f));

    engineStatus.setBounds (r.removeFromBottom (px (30.0f)));
    r.removeFromBottom (px (6.0f));
    {
        auto tabs = r.removeFromTop (px (24.0f));
        const int tw = px (108.0f);
        historyTab.setBounds (tabs.removeFromLeft (tw));
        tabs.removeFromLeft (px (4.0f));
        curvesTab.setBounds (tabs.removeFromLeft (tw));
        tabs.removeFromLeft (px (4.0f));
        engineeringTab.setBounds (tabs.removeFromLeft (px (130.0f)));
        freezeButton.setBounds (tabs.removeFromRight (px (80.0f)));
        tabs.removeFromRight (px (6.0f));
        zoomBox.setBounds (tabs.removeFromRight (px (80.0f)));
    }
    r.removeFromTop (px (4.0f));
    dynamicsView.setBounds (r);
    transferCurves.setBounds (r);
    measurementPanel.setBounds (r);
}

void ZygoteGateEditor::refreshFromProcessor()
{
    auto& m = const_cast<MeterState&> (processor.getMeters());
    constexpr float dt = 1.0f / 50.0f;
    constexpr auto relaxed = std::memory_order_relaxed;
    const int chs = m.numChannels.load (relaxed);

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
    const float chatter = MeterState::take (m.chatter);
    MeterState::take (m.expanderBoost);
    grMeter.push (downGr + limGr, 0.0f, 1, dt);

    const float lufsM = m.lufsMomentary.load (relaxed), lufsS = m.lufsShortTerm.load (relaxed), lufsI = m.lufsIntegrated.load (relaxed);
    loudnessView.setTarget (processor.getLoudnessTarget());
    loudnessView.setValues (lufsM, lufsS, lufsI);

    const bool gateOn = param (pid::gateOn) >= 0.5f, expOn = param (pid::expOn) >= 0.5f, limOn = param (pid::limOn) >= 0.5f;
    const bool duck = param (pid::gateFunction) >= 0.5f;
    const bool adaptiveGate = param (pid::gateThreshMode) >= 0.5f;
    const bool upward = param (pid::expMode) >= 0.5f;
    const auto latency = (dsp::LatencyMode) juce::roundToInt (param (pid::latencyMode));
    const float floorDb = m.floorDb.load (relaxed);
    const float programDb = m.programLevelDb.load (relaxed);
    const float gateThresholdDb = adaptiveGate ? m.gateThresholdDb.load (relaxed) : param (pid::gateThreshold);

    ui::DynamicsView::Frame f;
    f.inDb = ui::gainToDb (juce::jmax (inL, inR));
    f.outDb = ui::gainToDb (juce::jmax (outL, outR));
    f.gateGr = gateGr;
    f.expanderGr = expGr;
    f.downwardGr = downGr;
    f.limiterGr = limGr;
    f.floorDb = floorDb;
    f.gateState = m.gateState.load (relaxed);
    dynamicsView.push (f);

    const auto character = (dsp::ExpanderCharacter) juce::roundToInt (param (pid::expCharacter));
    ui::DynamicsView::Lines lines;
    lines.gateOpenDb = gateThresholdDb;
    lines.gateCloseDb = lines.gateOpenDb - param (pid::gateHysteresis);
    lines.expanderDb = character == dsp::ExpanderCharacter::Adaptive ? (upward ? programDb : floorDb + param (pid::expFloorOffset))
                                                                     : param (pid::expThreshold);
    lines.ceilingDb = param (pid::limCeiling);
    lines.gateOn = gateOn;
    lines.expanderOn = expOn;
    lines.limiterOn = limOn;
    dynamicsView.setLines (lines);
    if (dynamicsView.isVisible())
        dynamicsView.repaint();

    if (transferCurves.isVisible())
    {
        ui::TransferCurves::Settings ts;
        ts.gateOn = gateOn;
        ts.expanderOn = expOn;
        ts.limiterOn = limOn;
        ts.duck = duck;
        ts.gateOpenDb = gateThresholdDb;
        ts.gateCloseDb = gateThresholdDb - param (pid::gateHysteresis);
        ts.gateRangeDb = param (pid::gateRange);
        ts.expThresholdDb = param (pid::expThreshold);
        ts.expRatio = param (pid::expRatio);
        ts.expKneeDb = param (pid::expKnee);
        ts.expRangeDb = param (pid::expRange);
        ts.expCharacter = character;
        ts.expUpward = upward;
        ts.expFloorOffsetDb = param (pid::expFloorOffset);
        ts.floorDb = floorDb;
        ts.programDb = programDb;
        ts.limInputDb = param (pid::limInput);
        ts.limThresholdDb = param (pid::limThreshold);
        ts.limCeilingDb = param (pid::limCeiling);
        ts.gateLevelDb = m.gateOpenDb.load (relaxed);
        ts.expanderLevelDb = m.expanderLevelDb.load (relaxed);
        ts.limiterInDb = f.outDb + limGr - ts.limInputDb;
        transferCurves.setSettings (ts);
        transferCurves.repaint();
    }

    ui::NeuralStrip::State ns;
    ns.installed = processor.hasNeuralModel();
    ns.running = m.neuralActive.load (relaxed);
    ns.voice = m.neuralVoice.load (relaxed);
    ns.breath = m.neuralBreath.load (relaxed);
    ns.rangeDb = param (pid::neuralRange);
    for (std::size_t b = 0; b < ns.gainDb.size(); ++b)
        ns.gainDb[b] = m.neuralGainDb[b].load (relaxed);
    neuralStrip.setState (ns);

    ui::EngineStatus::State s;
    s.gateState = f.gateState;
    s.holdProgress = m.holdProgress.load (relaxed);
    s.gateOn = gateOn;
    s.expanderOn = expOn;
    s.limiterOn = limOn;
    s.duck = duck;
    s.expanderGr = expGr;
    s.limiterGr = limGr;
    s.chatter = chatter;
    s.tail = m.tail.load (relaxed);
    s.floorDb = floorDb;
    s.floorConfidence = m.floorConfidence.load (relaxed);
    s.floorLearning = m.floorLearning.load (relaxed);
    s.truePeakDb = truePeakHoldDb;
    if (param (pid::outputGain) > 0.05f && param (pid::outputSafe) < 0.5f && limOn)
        s.warning = "OUTPUT GAIN AFTER THE LIMITER: CEILING NOT GUARANTEED (ENABLE SAFE OUTPUT)";
    else if (expOn && upward && ! limOn)
        s.warning = "UPWARD EXPANSION WITHOUT THE LIMITER: PEAKS CAN RISE ABOVE 0 dBFS";
    auto& autoCtl = processor.getAutoController();
    s.autoText = autoCtl.getStatusText();
    if (autoButton.getToggleState() != autoCtl.isEnabled())
        autoButton.setToggleState (autoCtl.isEnabled(), juce::dontSendNotification);
    engineStatus.setState (s);

    if (centreView == CentreView::Engineering)
    {
        ui::MeasurementPanel::Values v;
        v.floorDb = floorDb;
        v.floorConfidence = s.floorConfidence;
        v.floorLearning = s.floorLearning;
        v.programDb = programDb;
        v.tail = s.tail;
        v.transientness = MeterState::take (m.transientness);
        v.gateState = f.gateState;
        v.latencySamples = processor.getLatencySamples();
        v.latencyMode = dsp::latencyModeName (latency);
        v.sampleRate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
        v.inputRmsDb = m.inputRmsDb.load (relaxed);
        v.outputRmsDb = m.outputRmsDb.load (relaxed);
        v.outputPeakDb = f.outDb;
        v.outputTruePeakDb = tpDb;
        v.gateGr = gateGr;
        v.expanderGr = expGr;
        v.limiterGr = limGr;
        v.chatter = chatter;
        v.gateThresholdDb = gateThresholdDb;
        v.safetyClamps = m.safetyClamps.load (relaxed);
        v.ceilingOvers = m.ceilingOvers.load (relaxed);
        v.gateOpenDb = m.gateOpenDb.load (relaxed);
        v.expanderLevelDb = m.expanderLevelDb.load (relaxed);
        v.lufsIntegrated = lufsI;
        v.lufsShortTerm = lufsS;
        v.matchGainDb = m.matchGainDb.load (relaxed);
        measurementPanel.setValues (v);
    }

    // Controls that do not apply in the current configuration are dimmed.
    const bool adaptive = character == dsp::ExpanderCharacter::Adaptive;
    const bool custom = character == dsp::ExpanderCharacter::Custom;
    expThreshold.setEnabled (! adaptive);
    expRatio.setEnabled (custom);
    expKnee.setEnabled (custom);
    expFloorOffset.setEnabled (adaptive && ! upward);
    gateThreshold.setEnabled (! adaptiveGate);
    gateOffset.setEnabled (adaptiveGate);
    gateVoice.setEnabled (! duck); // Duck: the key, not the voice, decides
    // The true-peak switch applies in Standard; Compact TP is always true peak, Compact and Zero
    // never (the guard applies wherever true peak is active).
    const bool truePeakActive = (latency == dsp::LatencyMode::Standard && param (pid::limTruePeak) >= 0.5f)
                                || latency == dsp::LatencyMode::CompactTp;
    limTruePeak.setEnabled (latency == dsp::LatencyMode::Standard);
    limTpGuard.setEnabled (truePeakActive);
    lookahead.setEnabled (latency != dsp::LatencyMode::Zero);
    limLookahead.setEnabled (latency != dsp::LatencyMode::Zero);
    limOversampling.setEnabled (latency != dsp::LatencyMode::Zero);
    stereoMode.setEnabled (chs == 2);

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
